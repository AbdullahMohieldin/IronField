#include "AI/IFWorkerAIController.h"

#include "AI/IFAIDeveloperSettings.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFNavAreas.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr float WorkerActivePollSeconds = 0.25f;
	constexpr float WorkerMoveArrivalToleranceCm = 110.f;
	constexpr float WorkerStandArrivalToleranceCm = 160.f;
	constexpr float WorkerSurfaceArrivalToleranceCm = 200.f;
	constexpr float WorkerStuckMoveThresholdCm = 25.f;
	constexpr int32 WorkerStuckRepathPolls = 3;
	constexpr int32 WorkerStuckReleasePolls = 6;
}

AIFWorkerAIController::AIFWorkerAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultNavigationFilterClass = UIFNavFilter_GroundOnly::StaticClass();
}

FName AIFWorkerAIController::GetCurrentAIStateName() const
{
	switch (WorkerState)
	{
	case EIFWorkerAIState::Idle:             return TEXT("Idle");
	case EIFWorkerAIState::MovingToPoint:    return TEXT("MovingToPoint");
	case EIFWorkerAIState::MovingToWorkSite: return TEXT("MovingToWorkSite");
	case EIFWorkerAIState::Working:          return TEXT("Working");
	default:                                 return NAME_None;
	}
}

bool AIFWorkerAIController::CanAcceptOrder(const FIFTacticalOrder& Order) const
{
	const APawn* const ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn))
	{
		return false;
	}
	if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(ControlledPawn);
		IsValid(BaseChar) && !BaseChar->IsAlive())
	{
		return false;
	}

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
	case EIFOrderType::Stop:
		return true;

	case EIFOrderType::WorkStructure:
	{
		const AIFStructure* const Target = Cast<AIFStructure>(Order.TargetActor.Get());
		return IsValid(Target) && (Target->NeedsAnyWorker() || Target->CanStartRepair());
	}

	default:
		return false;
	}
}

void AIFWorkerAIController::ReceiveOrder(const FIFTacticalOrder& Order)
{
	Super::ReceiveOrder(Order);

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
		OrderMoveToLocation(Order.TargetLocation);
		break;

	case EIFOrderType::WorkStructure:
		if (AIFStructure* const Target = Cast<AIFStructure>(Order.TargetActor.Get()))
		{
			if (!Target->NeedsAnyWorker() && Target->CanStartRepair())
			{
				Target->StartRepair();
			}
			OrderWorkOnStructure(Target);
		}
		break;

	case EIFOrderType::Stop:
		StopMovement();
		ReleaseCurrentStructure();
		SetWorkerState(EIFWorkerAIState::Idle);
		break;

	default:
		break;
	}
}

void AIFWorkerAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	WorkerState = EIFWorkerAIState::Idle;
	ResetWatchdog(InPawn);
	StartStateTimer();
}

void AIFWorkerAIController::OnUnPossess()
{
	StopStateTimer();
	ReleaseCurrentStructure();
	WorkerState = EIFWorkerAIState::Idle;
	Super::OnUnPossess();
}

void AIFWorkerAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStateTimer();
	ReleaseCurrentStructure();
	Super::EndPlay(EndPlayReason);
}

void AIFWorkerAIController::HandleWorkerDied()
{
	StopStateTimer();
	StopMovement();
	ReleaseCurrentStructure();
	WorkerState = EIFWorkerAIState::Idle;
}

void AIFWorkerAIController::OrderMoveToLocation(const FVector& Destination)
{
	APawn* const ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn))
	{
		return;
	}

	ReleaseCurrentStructure();
	PendingMoveDestination = Destination;
	ResetWatchdog(ControlledPawn);
	SyncNavigationRevision();
	SetWorkerState(EIFWorkerAIState::MovingToPoint);
	MoveToLocation(Destination, WorkerMoveArrivalToleranceCm * 0.5f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
}

void AIFWorkerAIController::OrderWorkOnStructure(AIFStructure* TargetStructure)
{
	APawn* const ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn) || !IsValid(TargetStructure) || !TargetStructure->NeedsAnyWorker())
	{
		ReleaseCurrentStructure();
		SetWorkerState(EIFWorkerAIState::Idle);
		return;
	}

	if (AssignedStructure.Get() != TargetStructure)
	{
		ReleaseCurrentStructure();
		AssignedStructure = TargetStructure;
	}

	if (IsWithinWorkReach(*TargetStructure, *ControlledPawn))
	{
		StopMovement();
		FaceStructure(*TargetStructure, *ControlledPawn);
		if (!bRegisteredAsActiveWorker)
		{
			TargetStructure->RegisterActiveWorker(ControlledPawn);
			bRegisteredAsActiveWorker = true;
		}
		ResetWatchdog(ControlledPawn);
		SetWorkerState(EIFWorkerAIState::Working);
		return;
	}

	if (bRegisteredAsActiveWorker)
	{
		TargetStructure->UnregisterActiveWorker(ControlledPawn);
		bRegisteredAsActiveWorker = false;
	}

	ResetWatchdog(ControlledPawn);
	SyncNavigationRevision();
	SetWorkerState(EIFWorkerAIState::MovingToWorkSite);
	const FVector StandLoc = TargetStructure->GetWorkerStandLocation(ControlledPawn);
	MoveToLocation(StandLoc, 60.f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
}

void AIFWorkerAIController::SetWorkerState(EIFWorkerAIState NewState)
{
	if (WorkerState == NewState)
	{
		return;
	}
	OnExitState(WorkerState);
	WorkerState = NewState;
	StartStateTimer();
}

void AIFWorkerAIController::OnExitState(EIFWorkerAIState OldState)
{
	if (OldState == EIFWorkerAIState::Working)
	{
		ReleaseCurrentStructure();
	}
	else if (OldState == EIFWorkerAIState::MovingToWorkSite && AssignedStructure.IsValid())
	{
		// Keep AssignedStructure only when transitioning into Working; otherwise handled by caller.
	}
	ResetWatchdog(GetPawn());
}

void AIFWorkerAIController::ReleaseCurrentStructure()
{
	if (AIFStructure* const Current = AssignedStructure.Get(); IsValid(Current) && bRegisteredAsActiveWorker)
	{
		if (APawn* const ControlledPawn = GetPawn())
		{
			Current->UnregisterActiveWorker(ControlledPawn);
		}
	}
	bRegisteredAsActiveWorker = false;
	AssignedStructure.Reset();
}

void AIFWorkerAIController::ResetWatchdog(const APawn* ControlledPawn)
{
	StuckPollCount = 0;
	bStuckRepathAttempted = false;
	LastPolledLocation = IsValid(ControlledPawn) ? ControlledPawn->GetActorLocation() : FVector::ZeroVector;
}

void AIFWorkerAIController::StartStateTimer()
{
	const UIFAIDeveloperSettings* const Settings = UIFAIDeveloperSettings::Get();
	const float IdleInterval = Settings ? FMath::Max(0.05f, Settings->IdleTickInterval) : 0.5f;
	const float Interval = (WorkerState == EIFWorkerAIState::Idle)
		? IdleInterval
		: WorkerActivePollSeconds;

	SetStaggeredTimer(StateTimerHandle, this, &AIFWorkerAIController::HandleStateTick, Interval);
}

void AIFWorkerAIController::StopStateTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StateTimerHandle);
	}
}

void AIFWorkerAIController::HandleStateTick()
{
	APawn* const ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn))
	{
		ReleaseCurrentStructure();
		StopStateTimer();
		return;
	}

	if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(ControlledPawn);
		IsValid(BaseChar) && !BaseChar->IsAlive())
	{
		HandleWorkerDied();
		return;
	}

	const bool bNavChanged = HasNavigationRevisionChanged();
	if (bNavChanged)
	{
		SyncNavigationRevision();
	}

	const FVector CurrentLoc = ControlledPawn->GetActorLocation();
	const bool bMadeProgress = FVector::DistSquared2D(CurrentLoc, LastPolledLocation) >= FMath::Square(WorkerStuckMoveThresholdCm);
	LastPolledLocation = CurrentLoc;

	switch (WorkerState)
	{
	case EIFWorkerAIState::Idle:
		TryAutoDispatchToWorkSite();
		break;

	case EIFWorkerAIState::MovingToPoint:
		if (FVector::Dist2D(CurrentLoc, PendingMoveDestination) <= WorkerMoveArrivalToleranceCm)
		{
			SetWorkerState(EIFWorkerAIState::Idle);
			break;
		}
		if (bNavChanged)
		{
			StuckPollCount = 0;
			MoveToLocation(PendingMoveDestination, WorkerMoveArrivalToleranceCm * 0.5f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
			break;
		}
		if (!bMadeProgress || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			++StuckPollCount;
			if (!bStuckRepathAttempted && StuckPollCount >= WorkerStuckRepathPolls)
			{
				bStuckRepathAttempted = true;
				MoveToLocation(PendingMoveDestination, WorkerMoveArrivalToleranceCm * 0.5f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
			}
			else if (StuckPollCount >= WorkerStuckReleasePolls)
			{
				StopMovement();
				SetWorkerState(EIFWorkerAIState::Idle);
			}
		}
		else
		{
			StuckPollCount = 0;
			bStuckRepathAttempted = false;
		}
		break;

	case EIFWorkerAIState::MovingToWorkSite:
	{
		AIFStructure* const Target = AssignedStructure.Get();
		if (!IsValid(Target) || !Target->NeedsAnyWorker())
		{
			StopMovement();
			ReleaseCurrentStructure();
			SetWorkerState(EIFWorkerAIState::Idle);
			TryAutoDispatchToWorkSite();
			return;
		}
		if (IsWithinWorkReach(*Target, *ControlledPawn))
		{
			StopMovement();
			FaceStructure(*Target, *ControlledPawn);
			Target->RegisterActiveWorker(ControlledPawn);
			bRegisteredAsActiveWorker = true;
			SetWorkerState(EIFWorkerAIState::Working);
		}
		else if (bNavChanged)
		{
			StuckPollCount = 0;
			const FVector StandLoc = Target->GetWorkerStandLocation(ControlledPawn);
			MoveToLocation(StandLoc, 60.f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
		}
		else if (!bMadeProgress || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			++StuckPollCount;
			if (!bStuckRepathAttempted && StuckPollCount >= WorkerStuckRepathPolls)
			{
				bStuckRepathAttempted = true;
				const FVector StandLoc = Target->GetWorkerStandLocation(ControlledPawn);
				MoveToLocation(StandLoc, 60.f, true, true, false, true, UIFNavFilter_GroundOnly::StaticClass());
			}
			else if (StuckPollCount >= WorkerStuckReleasePolls)
			{
				StopMovement();
				ReleaseCurrentStructure();
				SetWorkerState(EIFWorkerAIState::Idle);
			}
		}
		else
		{
			StuckPollCount = 0;
			bStuckRepathAttempted = false;
		}
		break;
	}

	case EIFWorkerAIState::Working:
	{
		AIFStructure* const Target = AssignedStructure.Get();
		if (!IsValid(Target) || !Target->NeedsAnyWorker())
		{
			ReleaseCurrentStructure();
			SetWorkerState(EIFWorkerAIState::Idle);
			TryAutoDispatchToWorkSite();
			return;
		}
		FaceStructure(*Target, *ControlledPawn);
		if (!bRegisteredAsActiveWorker)
		{
			Target->RegisterActiveWorker(ControlledPawn);
			bRegisteredAsActiveWorker = true;
		}
		break;
	}
	}

	DrawUnitDebugText();
}

void AIFWorkerAIController::TryAutoDispatchToWorkSite()
{
	APawn* const ControlledPawn = GetPawn();
	UWorld* const World = GetWorld();
	const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
		? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
		: nullptr;
	if (!IsValid(ControlledPawn) || !IsValid(Registry))
	{
		return;
	}

	TArray<AIFStructure*> FriendlyStructures;
	Registry->GetStructuresForTeam(GetGenericTeamId(), FriendlyStructures);

	AIFStructure* BestTarget = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();
	const FVector WorkerLoc = ControlledPawn->GetActorLocation();

	for (AIFStructure* const Structure : FriendlyStructures)
	{
		if (!IsValid(Structure) || !Structure->NeedsAnyWorker())
		{
			continue;
		}
		const double DistSq = FVector::DistSquared2D(WorkerLoc, Structure->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestTarget = Structure;
		}
	}

	if (IsValid(BestTarget))
	{
		OrderWorkOnStructure(BestTarget);
	}
}

bool AIFWorkerAIController::IsWithinWorkReach(const AIFStructure& Target, const APawn& ControlledPawn) const
{
	const FVector WorkerLoc = ControlledPawn.GetActorLocation();
	const FVector StandLoc = Target.GetWorkerStandLocation(&ControlledPawn);
	return FVector::Dist2D(WorkerLoc, StandLoc) <= WorkerStandArrivalToleranceCm
		|| Target.GetHorizontalSurfaceDistance(WorkerLoc) <= WorkerSurfaceArrivalToleranceCm;
}

void AIFWorkerAIController::FaceStructure(const AIFStructure& Target, APawn& ControlledPawn) const
{
	const FVector ToTarget = (Target.GetActorLocation() - ControlledPawn.GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		ControlledPawn.SetActorRotation(ToTarget.Rotation());
	}
}
