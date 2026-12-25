#include "AI/IFWorkerAIController.h"

#include "AI/IFAISettings.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFNavAreas.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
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

	double GetWorkerStuckBackoffSeconds()
	{
		const UIFAISettings* const Settings = UIFAISettings::Get();
		return Settings ? static_cast<double>(FMath::Max(1.0f, Settings->WorkerStuckBackoffSeconds)) : 8.0;
	}

	double GetWorkerPlayerOrderSuppressSeconds()
	{
		const UIFAISettings* const Settings = UIFAISettings::Get();
		return Settings ? static_cast<double>(FMath::Max(0.0f, Settings->WorkerPlayerOrderSuppressSeconds)) : 4.0;
	}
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
		if (const UWorld* const World = GetWorld())
		{
			AutoDispatchSuppressUntil = World->GetTimeSeconds() + GetWorkerPlayerOrderSuppressSeconds();
		}
		ReturnToIdle();
		break;

	default:
		break;
	}
}

void AIFWorkerAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	WorkerState = EIFWorkerAIState::Idle;
	StructureStuckBackoffUntil.Reset();
	AutoDispatchSuppressUntil = -1.0;
	ResetWatchdog(InPawn);
	StartStateTimer();
}

void AIFWorkerAIController::OnUnPossess()
{
	StopStateTimer();
	SyncWorkerAnimState(false);
	ReleaseCurrentStructure();
	WorkerState = EIFWorkerAIState::Idle;
	Super::OnUnPossess();
}

void AIFWorkerAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStateTimer();
	SyncWorkerAnimState(false);
	ReleaseCurrentStructure();
	Super::EndPlay(EndPlayReason);
}

void AIFWorkerAIController::HandleWorkerDied()
{
	StopStateTimer();
	SyncWorkerAnimState(false);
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
	if (const UWorld* const World = GetWorld())
	{
		AutoDispatchSuppressUntil = World->GetTimeSeconds() + GetWorkerPlayerOrderSuppressSeconds();
	}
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
		ReturnToIdle();
		return;
	}

	if (AssignedStructure.Get() != TargetStructure)
	{
		ReleaseCurrentStructure();
		AssignedStructure = TargetStructure;
	}
	AutoDispatchSuppressUntil = -1.0;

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
	MoveToLocation(StandLoc, 60.f, true, true, true, true, UIFNavFilter_GroundOnly::StaticClass());
}

void AIFWorkerAIController::SetWorkerState(EIFWorkerAIState NewState)
{
	if (WorkerState == NewState)
	{
		return;
	}
	OnExitState(WorkerState);
	WorkerState = NewState;
	if (NewState == EIFWorkerAIState::Working)
	{
		SyncWorkerAnimState(true);
	}
	StartStateTimer();
}

void AIFWorkerAIController::OnExitState(EIFWorkerAIState OldState)
{
	if (OldState == EIFWorkerAIState::Working)
	{
		SyncWorkerAnimState(false);
		// Unregister from the active structure without clearing AssignedStructure so switching
		// a Working Worker directly to a new site preserves the newly assigned target.
		if (AIFStructure* const Current = AssignedStructure.Get(); IsValid(Current) && bRegisteredAsActiveWorker)
		{
			if (APawn* const ControlledPawn = GetPawn())
			{
				Current->UnregisterActiveWorker(ControlledPawn);
			}
		}
		bRegisteredAsActiveWorker = false;
	}
	ResetWatchdog(GetPawn());
}

void AIFWorkerAIController::SyncWorkerAnimState(bool bWorking)
{
	if (AIFUnitCharacter* const WorkerChar = Cast<AIFUnitCharacter>(GetPawn()); IsValid(WorkerChar))
	{
		WorkerChar->SetWorkingStructure(bWorking);
	}
}

void AIFWorkerAIController::ReturnToIdle()
{
	StopMovement();
	ReleaseCurrentStructure();
	SetWorkerState(EIFWorkerAIState::Idle);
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
	const UIFAISettings* const Settings = UIFAISettings::Get();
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
			if (const UWorld* const World = GetWorld())
			{
				AutoDispatchSuppressUntil = FMath::Max(AutoDispatchSuppressUntil, World->GetTimeSeconds() + GetWorkerPlayerOrderSuppressSeconds());
			}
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
			ReturnToIdle();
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
			MoveToLocation(StandLoc, 60.f, true, true, true, true, UIFNavFilter_GroundOnly::StaticClass());
		}
		else if (!bMadeProgress || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			++StuckPollCount;
			if (!bStuckRepathAttempted && StuckPollCount >= WorkerStuckRepathPolls)
			{
				bStuckRepathAttempted = true;
				const FVector StandLoc = Target->GetWorkerStandLocation(ControlledPawn);
				MoveToLocation(StandLoc, 60.f, true, true, true, true, UIFNavFilter_GroundOnly::StaticClass());
			}
			else if (StuckPollCount >= WorkerStuckReleasePolls)
			{
				if (const UWorld* const World = GetWorld(); IsValid(World) && IsValid(Target))
				{
					StructureStuckBackoffUntil.Add(Target, World->GetTimeSeconds() + GetWorkerStuckBackoffSeconds());
				}
				ReturnToIdle();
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
			ReturnToIdle();
			TryAutoDispatchToWorkSite();
			return;
		}
		FaceStructure(*Target, *ControlledPawn);
		if (!bRegisteredAsActiveWorker)
		{
			Target->RegisterActiveWorker(ControlledPawn);
			bRegisteredAsActiveWorker = true;
		}
		if (AIFUnitCharacter* const WorkerChar = Cast<AIFUnitCharacter>(ControlledPawn); IsValid(WorkerChar))
		{
			WorkerChar->EnsureWorkBuildMontagePlaying();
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

	const double NowSeconds = World->GetTimeSeconds();
	if (NowSeconds < AutoDispatchSuppressUntil)
	{
		return;
	}

	// Prune expired or invalid stuck-site backoff entries.
	for (auto It = StructureStuckBackoffUntil.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || NowSeconds >= It.Value())
		{
			It.RemoveCurrent();
		}
	}

	TArray<AIFBaseCharacter*> FriendlyChars;
	Registry->GetCharactersForTeam(GetGenericTeamId(), FriendlyChars);
	TMap<const AIFStructure*, int32> AssignedWorkersByStructure;
	for (const AIFBaseCharacter* const Char : FriendlyChars)
	{
		if (!IsValid(Char) || !Char->IsAlive())
		{
			continue;
		}
		const AIFWorkerAIController* const OtherWorkerCtrl = Cast<AIFWorkerAIController>(Char->GetController());
		if (!IsValid(OtherWorkerCtrl) || OtherWorkerCtrl == this)
		{
			continue;
		}
		if (const AIFStructure* const Assigned = OtherWorkerCtrl->GetAssignedStructure(); IsValid(Assigned))
		{
			AssignedWorkersByStructure.FindOrAdd(Assigned) += 1;
		}
	}

	TArray<AIFStructure*> FriendlyStructures;
	Registry->GetStructuresForTeam(GetGenericTeamId(), FriendlyStructures);

	AIFStructure* BestTarget = nullptr;
	int32 BestPriority = -1;
	float BestAgeSeconds = -1.f;
	double BestDistSq = TNumericLimits<double>::Max();
	const FVector WorkerLoc = ControlledPawn->GetActorLocation();

	for (AIFStructure* const Structure : FriendlyStructures)
	{
		if (!IsValid(Structure) || !Structure->NeedsAnyWorker())
		{
			continue;
		}
		if (const double* const BackoffUntil = StructureStuckBackoffUntil.Find(Structure);
			BackoffUntil != nullptr && NowSeconds < *BackoffUntil)
		{
			continue;
		}
		const int32 TotalAssigned = FMath::Max(Structure->GetActiveWorkerCount(), AssignedWorkersByStructure.FindRef(Structure));
		const double DistSq = FVector::DistSquared2D(WorkerLoc, Structure->GetActorLocation());
		const float AgeSeconds = Structure->GetGameTimeSinceCreation();
		// Priority:
		//  4 = unattended unfinished Keep (one worker claims cross-map Keep)
		//  3 = unattended construction site (prevents 0% build waiting behind a repair or piling onto 1 site)
		//  2 = unattended repair site
		//  1 = site below the 3-worker speed cap (GetEffectiveWorkerSpeedMultiplier caps at 3)
		//  0 = fallback
		int32 Priority = 0;
		if (Structure->IsKeep() && Structure->IsUnderConstruction() && TotalAssigned == 0)
		{
			Priority = 4;
		}
		else if (Structure->NeedsWorkerConstruction() && TotalAssigned == 0)
		{
			Priority = 3;
		}
		else if (TotalAssigned == 0)
		{
			Priority = 2;
		}
		else if (TotalAssigned < 3)
		{
			Priority = 1;
		}

		bool bBetter = (Priority > BestPriority);
		if (!bBetter && Priority == BestPriority)
		{
			if (Priority == 3)
			{
				// FIFO tie-break for unattended 0% construction sites so older outer walls aren't starved by newer closer builds.
				bBetter = (AgeSeconds > BestAgeSeconds + 1.0f)
					|| (FMath::Abs(AgeSeconds - BestAgeSeconds) <= 1.0f && DistSq < BestDistSq);
			}
			else
			{
				bBetter = (DistSq < BestDistSq);
			}
		}

		if (bBetter)
		{
			BestPriority = Priority;
			BestAgeSeconds = AgeSeconds;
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
