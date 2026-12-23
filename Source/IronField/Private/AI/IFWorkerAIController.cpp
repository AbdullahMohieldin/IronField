#include "AI/IFWorkerAIController.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr float WorkerIdlePollSeconds = 0.5f;
	constexpr float WorkerActivePollSeconds = 0.25f;
	constexpr float WorkerMoveArrivalToleranceCm = 110.f;
	constexpr float WorkerStandArrivalToleranceCm = 160.f;
	constexpr float WorkerSurfaceArrivalToleranceCm = 200.f;
}

AIFWorkerAIController::AIFWorkerAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AIFWorkerAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const IGenericTeamAgentInterface* const TeamAgent = Cast<IGenericTeamAgentInterface>(InPawn))
	{
		SetGenericTeamId(TeamAgent->GetGenericTeamId());
	}

	SetWorkerState(EIFWorkerAIState::Idle);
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
	SetWorkerState(EIFWorkerAIState::MovingToPoint);
	MoveToLocation(Destination, WorkerMoveArrivalToleranceCm * 0.5f, true, true, false, true);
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
		SetWorkerState(EIFWorkerAIState::Working);
		return;
	}

	if (bRegisteredAsActiveWorker)
	{
		TargetStructure->UnregisterActiveWorker(ControlledPawn);
		bRegisteredAsActiveWorker = false;
	}

	SetWorkerState(EIFWorkerAIState::MovingToWorkSite);
	const FVector StandLoc = TargetStructure->GetWorkerStandLocation(ControlledPawn);
	MoveToLocation(StandLoc, 60.f, true, true, false, true);
}

void AIFWorkerAIController::SetWorkerState(EIFWorkerAIState NewState)
{
	if (WorkerState == NewState)
	{
		return;
	}
	WorkerState = NewState;
	StartStateTimer();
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

void AIFWorkerAIController::StartStateTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const float Interval = (WorkerState == EIFWorkerAIState::Idle)
		? WorkerIdlePollSeconds
		: WorkerActivePollSeconds;

	World->GetTimerManager().SetTimer(
		StateTimerHandle,
		this,
		&AIFWorkerAIController::HandleStateTick,
		Interval,
		true,
		Interval);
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

	switch (WorkerState)
	{
	case EIFWorkerAIState::Idle:
		TryAutoDispatchToWorkSite();
		break;

	case EIFWorkerAIState::MovingToPoint:
		if (FVector::Dist2D(ControlledPawn->GetActorLocation(), PendingMoveDestination) <= WorkerMoveArrivalToleranceCm
			|| GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			SetWorkerState(EIFWorkerAIState::Idle);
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
		else if (GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			const FVector StandLoc = Target->GetWorkerStandLocation(ControlledPawn);
			MoveToLocation(StandLoc, 60.f, true, true, false, true);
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
