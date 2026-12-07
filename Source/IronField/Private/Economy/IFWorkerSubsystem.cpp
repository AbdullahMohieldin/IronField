#include "Economy/IFWorkerSubsystem.h"

#include "AIController.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFGatherNodeComponent.h"
#include "Economy/IFWorker.h"
#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace
{
	void FaceWorkerTowardNode(AIFWorker* Worker, const UIFGatherNodeComponent* Node)
	{
		const AActor* const NodeOwner = IsValid(Node) ? Node->GetOwner() : nullptr;
		if (!IsValid(Worker) || !IsValid(NodeOwner))
		{
			return;
		}

		const FVector ToNode2D = (NodeOwner->GetActorLocation() - Worker->GetActorLocation()).GetSafeNormal2D();
		if (!ToNode2D.IsNearlyZero())
		{
			FRotator FacingRotation = Worker->GetActorRotation();
			FacingRotation.Yaw = ToNode2D.Rotation().Yaw;
			Worker->SetActorRotation(FacingRotation);
		}
	}
}

bool UIFWorkerSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

void UIFWorkerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	RegisteredWorkers.Reset();
	RegisteredNodes.Reset();
	WorkerRuntimeMap.Reset();
	TotalDepositsCompleted = 0;
}

void UIFWorkerSubsystem::Deinitialize()
{
	StopWorkerTimer();
	RegisteredWorkers.Reset();
	RegisteredNodes.Reset();
	WorkerRuntimeMap.Reset();

	Super::Deinitialize();
}

void UIFWorkerSubsystem::RegisterWorker(AIFWorker* Worker)
{
	if (!IsValid(Worker))
	{
		return;
	}

	const TWeakObjectPtr<AIFWorker> WeakWorker(Worker);
	if (!RegisteredWorkers.Contains(WeakWorker))
	{
		RegisteredWorkers.Add(WeakWorker);
	}

	WorkerRuntimeMap.FindOrAdd(WeakWorker);
	EnsureWorkerTimerRunning();
}

void UIFWorkerSubsystem::UnregisterWorker(AIFWorker* Worker)
{
	if (!IsValid(Worker))
	{
		return;
	}

	const TWeakObjectPtr<AIFWorker> WeakWorker(Worker);
	if (FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(WeakWorker))
	{
		ReleaseWorkerFromCurrentNode(Worker, *Data);
	}

	WorkerRuntimeMap.Remove(WeakWorker);
	RegisteredWorkers.RemoveAll([Worker](const TWeakObjectPtr<AIFWorker>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Worker;
	});

	if (RegisteredWorkers.IsEmpty())
	{
		StopWorkerTimer();
	}
}

void UIFWorkerSubsystem::HandleWorkerDied(AIFWorker* Worker)
{
	if (!IsValid(Worker))
	{
		return;
	}

	const uint8 TeamId = Worker->GetGenericTeamId().GetId();
	const TWeakObjectPtr<AIFWorker> WeakWorker(Worker);
	if (FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(WeakWorker))
	{
		ReleaseWorkerFromCurrentNode(Worker, *Data);
		Data->State = EIFWorkerState::Idle;
		Data->CarriedAmount = 0;
		Data->GatherTimeRemaining = 0.f;
		Data->bMoveIssued = false;
	}

	WorkerRuntimeMap.Remove(WeakWorker);
	RegisteredWorkers.RemoveAll([Worker](const TWeakObjectPtr<AIFWorker>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Worker;
	});

	OnWorkerDiedEvent.Broadcast(Worker, TeamId);
}

void UIFWorkerSubsystem::RegisterGatherNode(UIFGatherNodeComponent* Node)
{
	if (!IsValid(Node))
	{
		return;
	}

	const TWeakObjectPtr<UIFGatherNodeComponent> WeakNode(Node);
	if (!RegisteredNodes.Contains(WeakNode))
	{
		RegisteredNodes.Add(WeakNode);
	}
}

void UIFWorkerSubsystem::UnregisterGatherNode(UIFGatherNodeComponent* Node)
{
	RegisteredNodes.RemoveAll([Node](const TWeakObjectPtr<UIFGatherNodeComponent>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Node;
	});
}

void UIFWorkerSubsystem::RefreshRegisteredNodesFromConfig()
{
	for (const TWeakObjectPtr<UIFGatherNodeComponent>& NodePtr : RegisteredNodes)
	{
		if (UIFGatherNodeComponent* const Node = NodePtr.Get(); IsValid(Node))
		{
			Node->ApplyConfigDefaults();
		}
	}
}

void UIFWorkerSubsystem::HandleNodeRemoved(UIFGatherNodeComponent* Node)
{
	if (!IsValid(Node))
	{
		return;
	}

	const EIFResourceType RemovedType = Node->GetResourceType();
	TArray<AIFWorker*> AffectedWorkers;
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : Node->GetAssignedWorkers())
	{
		if (AIFWorker* const Worker = WorkerPtr.Get(); IsValid(Worker) && Worker->IsAlive())
		{
			AffectedWorkers.Add(Worker);
		}
	}

	Node->ReleaseAllWorkers();

	for (AIFWorker* const Worker : AffectedWorkers)
	{
		if (FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(Worker))
		{
			Data->AssignedNode.Reset();
			Data->LastResourceType = RemovedType;
			Data->bHasPreferredType = true;
			Data->GatherTimeRemaining = 0.f;
			Data->bMoveIssued = false;

			// If already carrying resources, finish depositing at Keep before waiting idle for explicit reassignment.
			if (Data->State != EIFWorkerState::MoveToKeep && Data->State != EIFWorkerState::Depositing)
			{
				StopWorkerMovement(Worker);
				TransitionWorkerToIdle(Worker, *Data, true);
			}
		}
	}
}

void UIFWorkerSubsystem::HandleNodeDepleted(UIFGatherNodeComponent* Node)
{
	if (!IsValid(Node))
	{
		return;
	}

	const EIFResourceType ResourceType = Node->GetResourceType();
	const FVector NodeLoc = IsValid(Node->GetOwner()) ? Node->GetOwner()->GetActorLocation() : FVector::ZeroVector;
	HandleNodeRemoved(Node);
	OnGatherNodeDepleted.Broadcast(Node, ResourceType, NodeLoc);
}

bool UIFWorkerSubsystem::AssignWorkerToNode(AIFWorker* Worker, UIFGatherNodeComponent* Node)
{
	if (!IsValid(Worker) || Worker->IsDead() || !IsValid(Node))
	{
		return false;
	}

	const uint8 TeamId = Worker->GetGenericTeamId().GetId();
	if (!Node->IsAvailableForTeam(TeamId))
	{
		return false;
	}

	RegisterWorker(Worker);
	FIFWorkerRuntimeData& Data = WorkerRuntimeMap.FindOrAdd(Worker);

	if (Data.AssignedNode.Get() == Node && Node->IsWorkerAssigned(Worker))
	{
		if (Data.State == EIFWorkerState::Idle)
		{
			Data.State = EIFWorkerState::MoveToNode;
			Data.bMoveIssued = false;
		}
		return true;
	}

	if (!Node->TryAssignWorker(Worker))
	{
		return false;
	}

	ReleaseWorkerFromCurrentNode(Worker, Data);

	Data.AssignedNode = Node;
	Data.LastResourceType = Node->GetResourceType();
	Data.bHasPreferredType = true;
	Data.GatherTimeRemaining = 0.f;
	Data.bMoveIssued = false;
	Data.State = (Data.CarriedAmount > 0) ? EIFWorkerState::MoveToKeep : EIFWorkerState::MoveToNode;
	return true;
}

int32 UIFWorkerSubsystem::AssignWorkersToNode(const TArray<AIFWorker*>& Workers, UIFGatherNodeComponent* Node)
{
	if (!IsValid(Node))
	{
		return 0;
	}

	int32 AssignedCount = 0;
	for (AIFWorker* const Worker : Workers)
	{
		if (AssignWorkerToNode(Worker, Node))
		{
			++AssignedCount;
		}
	}
	return AssignedCount;
}

void UIFWorkerSubsystem::CancelWorkerAssignment(AIFWorker* Worker)
{
	if (!IsValid(Worker))
	{
		return;
	}

	if (FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(Worker))
	{
		ReleaseWorkerFromCurrentNode(Worker, *Data);
		StopWorkerMovement(Worker);
		TransitionWorkerToIdle(Worker, *Data, false);
	}
}

void UIFWorkerSubsystem::GetTeamWorkers(uint8 TeamId, TArray<AIFWorker*>& OutWorkers) const
{
	OutWorkers.Reset();
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : RegisteredWorkers)
	{
		if (AIFWorker* const Worker = WorkerPtr.Get();
			IsValid(Worker) && Worker->IsAlive() && Worker->GetGenericTeamId().GetId() == TeamId)
		{
			OutWorkers.Add(Worker);
		}
	}
}

void UIFWorkerSubsystem::GetRegisteredGatherNodes(TArray<UIFGatherNodeComponent*>& OutNodes) const
{
	OutNodes.Reset();
	for (const TWeakObjectPtr<UIFGatherNodeComponent>& NodePtr : RegisteredNodes)
	{
		if (UIFGatherNodeComponent* const Node = NodePtr.Get(); IsValid(Node) && !Node->IsDepleted())
		{
			OutNodes.Add(Node);
		}
	}
}

int32 UIFWorkerSubsystem::IssueWorkersMoveOrder(const TArray<AIFWorker*>& Workers, const FVector& TargetLocation)
{
	int32 MovedCount = 0;
	const int32 Total = Workers.Num();
	for (int32 Index = 0; Index < Total; ++Index)
	{
		AIFWorker* const Worker = Workers[Index];
		if (!IsValid(Worker) || Worker->IsDead())
		{
			continue;
		}

		RegisterWorker(Worker);
		FIFWorkerRuntimeData& Data = WorkerRuntimeMap.FindOrAdd(Worker);
		ReleaseWorkerFromCurrentNode(Worker, Data);

		// Spread multiple workers slightly around the clicked ground point so they do not stack.
		FVector Dest = TargetLocation;
		if (Total > 1)
		{
			const float Angle = (2.f * PI * static_cast<float>(Index)) / static_cast<float>(Total);
			Dest.X += FMath::Cos(Angle) * 75.f;
			Dest.Y += FMath::Sin(Angle) * 75.f;
		}

		Data.State = EIFWorkerState::ManualMove;
		Data.ManualMoveTarget = Dest;
		Data.GatherTimeRemaining = 0.f;
		Data.GatherHitTimer = 0.f;
		Data.bMoveIssued = IssueMoveToLocation(Worker, Dest, 65.f);
		++MovedCount;
	}
	return MovedCount;
}

EIFWorkerState UIFWorkerSubsystem::GetWorkerState(const AIFWorker* Worker) const
{
	if (!IsValid(Worker))
	{
		return EIFWorkerState::Idle;
	}

	if (const FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(const_cast<AIFWorker*>(Worker)))
	{
		return Data->State;
	}
	return EIFWorkerState::Idle;
}

UIFGatherNodeComponent* UIFWorkerSubsystem::GetWorkerAssignedNode(const AIFWorker* Worker) const
{
	if (!IsValid(Worker))
	{
		return nullptr;
	}

	if (const FIFWorkerRuntimeData* const Data = WorkerRuntimeMap.Find(const_cast<AIFWorker*>(Worker)))
	{
		return Data->AssignedNode.Get();
	}
	return nullptr;
}

int32 UIFWorkerSubsystem::GetRegisteredWorkerCount(uint8 TeamId) const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : RegisteredWorkers)
	{
		const AIFWorker* const Worker = WorkerPtr.Get();
		if (IsValid(Worker) && Worker->IsAlive() && Worker->GetGenericTeamId().GetId() == TeamId)
		{
			++Count;
		}
	}
	return Count;
}

UIFGatherNodeComponent* UIFWorkerSubsystem::FindNearestFreeNode(
	uint8 TeamId,
	const FVector& FromLocation,
	bool bFilterResourceType,
	EIFResourceType PreferredType) const
{
	UIFGatherNodeComponent* BestNode = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();

	for (const TWeakObjectPtr<UIFGatherNodeComponent>& NodePtr : RegisteredNodes)
	{
		UIFGatherNodeComponent* const Node = NodePtr.Get();
		if (!IsValid(Node) || !Node->IsAvailableForTeam(TeamId) || !Node->HasFreeSlot())
		{
			continue;
		}
		if (bFilterResourceType && Node->GetResourceType() != PreferredType)
		{
			continue;
		}

		const AActor* const Owner = Node->GetOwner();
		if (!IsValid(Owner))
		{
			continue;
		}

		const float DistSq = FVector::DistSquared2D(FromLocation, Owner->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestNode = Node;
		}
	}

	return BestNode;
}

void UIFWorkerSubsystem::EnsureWorkerTimerRunning()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(WorkerTickTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		WorkerTickTimerHandle,
		this,
		&UIFWorkerSubsystem::TickWorkers,
		WorkerTickIntervalSeconds,
		true);
}

void UIFWorkerSubsystem::StopWorkerTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WorkerTickTimerHandle);
	}
}

void UIFWorkerSubsystem::TickWorkers()
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		StopWorkerTimer();
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (IsValid(GS) && GS->GetMatchResult() != EIFGameResult::None)
	{
		for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : RegisteredWorkers)
		{
			if (AIFWorker* const Worker = WorkerPtr.Get(); IsValid(Worker))
			{
				StopWorkerMovement(Worker);
			}
		}
		StopWorkerTimer();
		return;
	}

	RegisteredNodes.RemoveAll([](const TWeakObjectPtr<UIFGatherNodeComponent>& Ptr) { return !Ptr.IsValid(); });

	for (int32 Index = RegisteredWorkers.Num() - 1; Index >= 0; --Index)
	{
		AIFWorker* const Worker = RegisteredWorkers[Index].Get();
		if (!IsValid(Worker) || Worker->IsDead())
		{
			if (IsValid(Worker))
			{
				HandleWorkerDied(Worker);
			}
			else
			{
				RegisteredWorkers.RemoveAtSwap(Index);
			}
			continue;
		}

		FIFWorkerRuntimeData& Data = WorkerRuntimeMap.FindOrAdd(Worker);
		UpdateSingleWorker(Worker, Data, WorkerTickIntervalSeconds);
	}

	if (RegisteredWorkers.IsEmpty())
	{
		StopWorkerTimer();
	}
}

void UIFWorkerSubsystem::UpdateSingleWorker(AIFWorker* Worker, FIFWorkerRuntimeData& Data, float DeltaSeconds)
{
	const uint8 TeamId = Worker->GetGenericTeamId().GetId();
	const FVector WorkerLoc = Worker->GetActorLocation();

	switch (Data.State)
	{
	case EIFWorkerState::Idle:
		{
			// Workers do not autonomously choose gather nodes; only finish depositing carried cargo if a standing Keep exists.
			if (Data.CarriedAmount > 0 && IsValid(FindNearestStandingKeep(TeamId, WorkerLoc)))
			{
				Data.State = EIFWorkerState::MoveToKeep;
				Data.bMoveIssued = false;
			}
			break;
		}

	case EIFWorkerState::ManualMove:
		{
			const float Dist2D = FVector::Dist2D(WorkerLoc, Data.ManualMoveTarget);
			const AAIController* const AIController = Cast<AAIController>(Worker->GetController());
			const bool bIsMoving = IsValid(AIController) && AIController->GetMoveStatus() == EPathFollowingStatus::Moving;
			if (Dist2D <= 100.f || (Data.bMoveIssued && !bIsMoving))
			{
				StopWorkerMovement(Worker);
				Data.State = EIFWorkerState::HoldIdle;
				Data.bMoveIssued = false;
			}
			else if (!Data.bMoveIssued)
			{
				Data.bMoveIssued = IssueMoveToLocation(Worker, Data.ManualMoveTarget, 65.f);
			}
			break;
		}

	case EIFWorkerState::HoldIdle:
		// Player-issued ground hold: do not auto-assign until the player assigns a gather target.
		break;

	case EIFWorkerState::MoveToNode:
		{
			UIFGatherNodeComponent* const Node = Data.AssignedNode.Get();
			if (!IsValid(Node) || !Node->IsAvailableForTeam(TeamId))
			{
				UIFGatherNodeComponent* const FailedNode = Node;
				ReleaseWorkerFromCurrentNode(Worker, Data);
				StopWorkerMovement(Worker);
				TransitionWorkerToIdle(Worker, Data, true);
				OnWorkerAssignmentFailed.Broadcast(Worker, TeamId, FailedNode);
				return;
			}

			const FVector ApproachPoint = Node->GetGatherApproachLocation(WorkerLoc);
			const float Dist2D = FVector::Dist2D(WorkerLoc, ApproachPoint);
			if (Dist2D <= Node->GetGatherInteractRadius())
			{
				StopWorkerMovement(Worker);
				FaceWorkerTowardNode(Worker, Node);
				Data.State = EIFWorkerState::Gathering;
				Data.GatherTimeRemaining = Node->GetGatherDurationSeconds();
				Data.GatherHitTimer = 0.f;
				Data.bMoveIssued = false;
				return;
			}

			const AAIController* const AIController = Cast<AAIController>(Worker->GetController());
			const bool bIsMoving = IsValid(AIController) && AIController->GetMoveStatus() == EPathFollowingStatus::Moving;
			if (!Data.bMoveIssued || !bIsMoving)
			{
				const float AcceptanceRadius = FMath::Max(25.f, Node->GetGatherInteractRadius() * 0.45f);
				Data.bMoveIssued = IssueMoveToLocation(Worker, ApproachPoint, AcceptanceRadius);
			}
			break;
		}

	case EIFWorkerState::Gathering:
		{
			UIFGatherNodeComponent* const Node = Data.AssignedNode.Get();
			if (!IsValid(Node) || !Node->IsAvailableForTeam(TeamId))
			{
				UIFGatherNodeComponent* const FailedNode = Node;
				ReleaseWorkerFromCurrentNode(Worker, Data);
				TransitionWorkerToIdle(Worker, Data, true);
				OnWorkerAssignmentFailed.Broadcast(Worker, TeamId, FailedNode);
				return;
			}

			FaceWorkerTowardNode(Worker, Node);

			Data.GatherHitTimer -= DeltaSeconds;
			if (Data.GatherHitTimer <= 0.f)
			{
				Data.GatherHitTimer = 1.2f;
				Worker->PlayGatherSwingMontage();
				Node->TriggerGatherHitFeedback(WorkerLoc);
			}

			Data.GatherTimeRemaining -= DeltaSeconds;
			if (Data.GatherTimeRemaining <= 0.f)
			{
				const EIFResourceType HarvestedType = Node->GetResourceType();
				const int32 Harvested = Node->ConsumeResource(Node->GetEffectiveYieldPerTrip());
				Data.GatherTimeRemaining = 0.f;
				Data.GatherHitTimer = 0.f;

				if (Harvested > 0)
				{
					Data.CarriedResource = HarvestedType;
					Data.CarriedAmount = Harvested;
					Data.State = EIFWorkerState::MoveToKeep;
					Data.bMoveIssued = false;
				}
				else
				{
					ReleaseWorkerFromCurrentNode(Worker, Data);
					TransitionWorkerToIdle(Worker, Data, true);
				}
			}
			break;
		}

	case EIFWorkerState::MoveToKeep:
		{
			AIFStructure* Keep = Data.TargetKeep.Get();
			if (!IsValid(Keep) || !Keep->IsStructureAlive() || Keep->GetGenericTeamId().GetId() != TeamId)
			{
				Keep = FindNearestStandingKeep(TeamId, WorkerLoc);
				Data.TargetKeep = Keep;
				Data.bMoveIssued = false;
			}

			if (!IsValid(Keep))
			{
				StopWorkerMovement(Worker);
				Data.State = EIFWorkerState::Idle;
				Data.bMoveIssued = false;
				return;
			}

			const FVector KeepSurfacePoint = Keep->GetClosestSurfacePoint2D(WorkerLoc);
			const float Dist2D = FVector::Dist2D(WorkerLoc, KeepSurfacePoint);
			if (Dist2D <= KeepDepositInteractRadius)
			{
				StopWorkerMovement(Worker);
				Data.State = EIFWorkerState::Depositing;
				Data.bMoveIssued = false;
				return;
			}

			const AAIController* const AIController = Cast<AAIController>(Worker->GetController());
			const bool bIsMoving = IsValid(AIController) && AIController->GetMoveStatus() == EPathFollowingStatus::Moving;
			if (!Data.bMoveIssued || !bIsMoving)
			{
				Data.bMoveIssued = IssueMoveToLocation(Worker, KeepSurfacePoint, KeepDepositInteractRadius * 0.6f);
			}
			break;
		}

	case EIFWorkerState::Depositing:
		{
			if (Data.CarriedAmount > 0)
			{
				if (UWorld* const World = GetWorld())
				{
					if (UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
					{
						EconomySubsystem->Add(TeamId, Data.CarriedResource, Data.CarriedAmount);
						EconomySubsystem->RecordGatherDeposit(TeamId, Data.CarriedResource, Data.CarriedAmount);
						++TotalDepositsCompleted;
					}
				}
				Data.CarriedAmount = 0;
			}

			UIFGatherNodeComponent* const Node = Data.AssignedNode.Get();
			if (IsValid(Node) && Node->IsAvailableForTeam(TeamId))
			{
				Data.State = EIFWorkerState::MoveToNode;
				Data.bMoveIssued = false;
			}
			else
			{
				ReleaseWorkerFromCurrentNode(Worker, Data);
				TransitionWorkerToIdle(Worker, Data, true);
			}
			break;
		}

	default:
		Data.State = EIFWorkerState::Idle;
		break;
	}
}

void UIFWorkerSubsystem::ReleaseWorkerFromCurrentNode(AIFWorker* Worker, FIFWorkerRuntimeData& Data)
{
	if (UIFGatherNodeComponent* const Node = Data.AssignedNode.Get(); IsValid(Node))
	{
		Node->ReleaseWorker(Worker);
	}
	Data.AssignedNode.Reset();
}

void UIFWorkerSubsystem::TransitionWorkerToIdle(AIFWorker* Worker, FIFWorkerRuntimeData& Data, bool bNotifyIdle)
{
	const bool bWasIdle = (Data.State == EIFWorkerState::Idle);
	Data.AssignedNode.Reset();
	Data.GatherTimeRemaining = 0.f;
	Data.GatherHitTimer = 0.f;
	Data.State = EIFWorkerState::Idle;
	Data.bMoveIssued = false;

	if (bNotifyIdle && !bWasIdle && IsValid(Worker) && Worker->IsAlive())
	{
		OnWorkerBecameIdle.Broadcast(Worker, Worker->GetGenericTeamId().GetId());
	}
}

bool UIFWorkerSubsystem::IssueMoveToLocation(AIFWorker* Worker, const FVector& Destination, float AcceptanceRadius)
{
	AAIController* const AIController = IsValid(Worker) ? Cast<AAIController>(Worker->GetController()) : nullptr;
	if (!IsValid(AIController))
	{
		return false;
	}

	FAIMoveRequest MoveRequest(Destination);
	MoveRequest.SetAcceptanceRadius(AcceptanceRadius);
	MoveRequest.SetUsePathfinding(true);
	MoveRequest.SetAllowPartialPath(true);

	const FPathFollowingRequestResult Result = AIController->MoveTo(MoveRequest);
	return Result.Code != EPathFollowingRequestResult::Failed;
}

void UIFWorkerSubsystem::StopWorkerMovement(AIFWorker* Worker)
{
	if (AAIController* const AIController = IsValid(Worker) ? Cast<AAIController>(Worker->GetController()) : nullptr)
	{
		AIController->StopMovement();
	}
}

AIFStructure* UIFWorkerSubsystem::FindNearestStandingKeep(uint8 TeamId, const FVector& FromLocation) const
{
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS))
	{
		return nullptr;
	}

	if (const AIFTerritory* const Territory = GS->FindNearestOwnedTerritoryWithKeep(FGenericTeamId(TeamId), FromLocation))
	{
		return Territory->GetActiveKeep();
	}

	return nullptr;
}
