#include "AI/IFUnitAIController.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Castle/IFStructure.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"

namespace IFUnitAIInternal
{
	constexpr float MoveAcceptanceRadiusCm = 22.f;
	constexpr float ApproachAcceptanceRadiusCm = 20.f;
	constexpr float SelfDefenseScanRadiusCm = 520.f;
	constexpr float AttackMoveAggroRadiusCm = 750.f;
	constexpr float FollowDefendRadiusCm = 550.f;
	constexpr float FollowLeashRadiusCm = 750.f;
	constexpr float HoldEngageRadiusCm = 175.f;
	constexpr float HoldLeashUnitCm = 95.f;
	constexpr float HoldLeashTargetCm = 220.f;
	constexpr float LocalReacquireRadiusCm = 600.f;
	constexpr float MaxExplicitAttackDriftCm = 1150.f;
	constexpr float AttackMoveLocalClearRadiusCm = 550.f;

	constexpr float FollowSlotRepathDistCm = 70.f;
	constexpr float FollowLagRepathDistCm = 85.f;
	constexpr float FollowHeadingUpdateDistCm = 60.f;
	constexpr float ApproachShiftRepathCm = 55.f;

	constexpr float ScanIntervalSec = 0.25f;
	constexpr float FollowScanIntervalSec = 0.20f;
	constexpr float MoveWatchdogIntervalSec = 0.50f;
	constexpr float CombatLoopIntervalSec = 0.10f;
	constexpr float StallCheckIntervalSec = 2.0f;
	constexpr float StallMinProgressCm = 36.f;
	constexpr float StalledTargetIgnoreSec = 4.0f;
}

AIFUnitAIController::AIFUnitAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

AIFUnitCharacter* AIFUnitAIController::GetUnit() const
{
	return Cast<AIFUnitCharacter>(GetPawn());
}

FVector AIFUnitAIController::GetAssignedSlot() const
{
	if (CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::AttackMoving)
	{
		return AssignedSlot;
	}
	if (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Holding || CurrentState == EIFUnitAIState::Returning)
	{
		return SavedPostLocation;
	}
	const AIFUnitCharacter* const Unit = GetUnit();
	return IsValid(Unit) ? Unit->GetActorLocation() : FVector::ZeroVector;
}

bool AIFUnitAIController::IsSettledAtPost() const
{
	if (CurrentState != EIFUnitAIState::Idle && CurrentState != EIFUnitAIState::Holding)
	{
		return false;
	}

	const AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit))
	{
		return false;
	}

	return FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) <= FMath::Square(45.f);
}

bool AIFUnitAIController::IsInCombatStandoff() const
{
	const AIFUnitCharacter* const Unit = GetUnit();
	return bInMeleeRange && IsValid(Unit) && Unit->IsRangedUnit();
}

float AIFUnitAIController::GetDesiredFacingYaw() const
{
	if (CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::AttackMoving)
	{
		return TargetFacingYaw;
	}
	if (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Holding || CurrentState == EIFUnitAIState::Returning)
	{
		return SavedPostFacingYaw;
	}
	const AIFUnitCharacter* const Unit = GetUnit();
	return IsValid(Unit) ? Unit->GetActorRotation().Yaw : 0.f;
}

void AIFUnitAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(InPawn);
	if (!IsValid(Unit))
	{
		UE_LOG(LogIronField, Warning,
			TEXT("[IF-AI] %s possessed %s, which is not an AIFUnitCharacter."),
			*GetNameSafe(this), *GetNameSafe(InPawn));
		return;
	}

	SetGenericTeamId(Unit->GetGenericTeamId());
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}

	SavedPostLocation = Unit->GetActorLocation();
	SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
	PostReturnState = EIFUnitAIState::Idle;
	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	EnterIdle();
}

void AIFUnitAIController::OnUnPossess()
{
	StopAllTimers();
	CurrentState = EIFUnitAIState::Dead;

	if (AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit) && !Unit->IsDead())
	{
		ResetUnitSpeedToDefault();
		RestoreMovementFacing();
	}

	StopMovement();
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}

	Super::OnUnPossess();
}

void AIFUnitAIController::HandleUnitDied()
{
	StopAllTimers();
	CurrentState = EIFUnitAIState::Dead;
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	StopMovement();
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
}

ETeamAttitude::Type AIFUnitAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

void AIFUnitAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);

	if (bIssuingNewMoveOrder || CurrentState == EIFUnitAIState::Dead || Result.Code == EPathFollowingResult::Aborted)
	{
		return;
	}

	// Ignore stale callbacks from superseded move requests so new orders are never clobbered.
	if (ActiveMoveRequestId.IsValid() && RequestID.IsValid() && RequestID != ActiveMoveRequestId)
	{
		return;
	}

	ActiveMoveRequestId = FAIRequestID::InvalidRequest;

	const AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit))
	{
		return;
	}

	if (CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::AttackMoving)
	{
		const float DistToSlotSq = FVector::DistSquared2D(Unit->GetActorLocation(), AssignedSlot);
		SavedPostLocation = (DistToSlotSq <= FMath::Square(80.f)) ? AssignedSlot : Unit->GetActorLocation();
		SavedPostFacingYaw = TargetFacingYaw;
		PostReturnState = EIFUnitAIState::Idle;
		SetDesiredFacingYaw(SavedPostFacingYaw);
		EnterIdle();
	}
	else if (CurrentState == EIFUnitAIState::Returning)
	{
		SetDesiredFacingYaw(SavedPostFacingYaw);
		if (PostReturnState == EIFUnitAIState::Holding)
		{
			EnterHolding();
		}
		else
		{
			EnterIdle();
		}
	}
}

void AIFUnitAIController::ExecuteMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	Unit->CancelPendingRangedAttack();
	Unit->SetPlantedState(false);

	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Returning;
	CurrentState = EIFUnitAIState::Moving;

	ResetUnitSpeedToDefault();
	if (CohesiveSpeedOverride > 0.f)
	{
		Unit->SetCohesiveMarchSpeedOverride(CohesiveSpeedOverride);
	}
	RestoreMovementFacing();
	ResetMoveProgress(Unit->GetActorLocation());
	const EPathFollowingRequestResult::Type MoveResult = CommandMoveToLocation(
		AssignedSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
	if (MoveResult == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		SavedPostLocation = AssignedSlot;
		SavedPostFacingYaw = TargetFacingYaw;
		SetDesiredFacingYaw(SavedPostFacingYaw);
		EnterIdle();
	}
	else if (MoveResult == EPathFollowingRequestResult::Failed)
	{
		SavedPostLocation = Unit->GetActorLocation();
		SavedPostFacingYaw = TargetFacingYaw;
		SetDesiredFacingYaw(SavedPostFacingYaw);
		EnterIdle();
	}
	else
	{
		StartMoveWatchdog();
	}
}

void AIFUnitAIController::ExecuteAttackMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	Unit->CancelPendingRangedAttack();
	Unit->SetPlantedState(false);

	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::AttackMoving;
	CurrentState = EIFUnitAIState::AttackMoving;

	ResetUnitSpeedToDefault();
	if (CohesiveSpeedOverride > 0.f)
	{
		Unit->SetCohesiveMarchSpeedOverride(CohesiveSpeedOverride);
	}
	RestoreMovementFacing();
	ResetMoveProgress(Unit->GetActorLocation());
	const EPathFollowingRequestResult::Type MoveResult = CommandMoveToLocation(
		AssignedSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
	if (MoveResult == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		SavedPostLocation = AssignedSlot;
		SavedPostFacingYaw = TargetFacingYaw;
		SetDesiredFacingYaw(SavedPostFacingYaw);
		EnterIdle();
		return;
	}
	if (MoveResult == EPathFollowingRequestResult::Failed)
	{
		SavedPostLocation = Unit->GetActorLocation();
		SavedPostFacingYaw = TargetFacingYaw;
		SetDesiredFacingYaw(SavedPostFacingYaw);
		EnterIdle();
		return;
	}
	StartScanTimer(IFUnitAIInternal::ScanIntervalSec);
}

void AIFUnitAIController::ExecuteHoldOrder()
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	Unit->CancelPendingRangedAttack();

	SavedPostLocation = Unit->GetActorLocation();
	SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
	PostReturnState = EIFUnitAIState::Holding;
	ReturnState = EIFUnitAIState::Holding;

	ResetUnitSpeedToDefault();
	CommandStopMovement();
	SetDesiredFacingYaw(SavedPostFacingYaw);
	EnterHolding();
}

void AIFUnitAIController::ExecuteFollowOrder(AActor* LeaderActor, const FVector& LocalOffset)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit) || !IsValid(LeaderActor))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	Unit->CancelPendingRangedAttack();
	Unit->SetPlantedState(false);

	FollowLeader = LeaderActor;
	FollowLocalOffset = LocalOffset;
	LastHeadingSampleLoc = LeaderActor->GetActorLocation();
	SmoothedLeaderHeadingYaw = LeaderActor->GetActorRotation().Yaw;

	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Following;
	CurrentState = EIFUnitAIState::Following;

	const FVector InitialSlot = ComputeFollowWorldSlot(LeaderActor);
	LastIssuedFollowSlot = InitialSlot;

	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	CommandMoveToLocation(InitialSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
	StartScanTimer(IFUnitAIInternal::FollowScanIntervalSec);
}

void AIFUnitAIController::ExecuteAttackTargetOrder(AActor* TargetActor)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit))
	{
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), TargetActor))
	{
		EnterIdle();
		return;
	}
	if (CurrentState == EIFUnitAIState::Engaging && bExplicitAttackOrder && CurrentTarget.Get() == TargetActor)
	{
		EngagementAnchor = TargetActor->GetActorLocation();
		return;
	}

	StopAllTimers();
	CommandStopMovement();
	Unit->CancelPendingRangedAttack();
	Unit->SetPlantedState(false);
	FollowLeader.Reset();
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Returning;
	EngagementAnchor = TargetActor->GetActorLocation();
	EnterEngaging(TargetActor, true);
}

void AIFUnitAIController::NotifyDamagedBy(AActor* InstigatorActor)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead
		|| !IsValid(Unit)
		|| !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), InstigatorActor))
	{
		return;
	}

	const float Dist2D = FVector::Dist2D(Unit->GetActorLocation(), InstigatorActor->GetActorLocation());

	// Enemy Commander (Team B) centralizes tactical responses to harassment/attacks.
	// Individual Team B units only self-retaliate when hit at close range (<= 320 cm) while idle/returning.
	if (GetGenericTeamId().GetId() == IFTeamIds::TeamB)
	{
		if (UWorld* const World = GetWorld())
		{
			for (TActorIterator<AIFCommanderAIController> CmdIt(World); CmdIt; ++CmdIt)
			{
				if (AIFCommanderAIController* const CmdAI = *CmdIt; IsValid(CmdAI))
				{
					CmdAI->NotifyFriendlyUnitUnderRangedFire(Unit, InstigatorActor);
					break;
				}
			}
		}

		if (Dist2D <= 320.f
			&& (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Returning))
		{
			ReturnState = Unit->IsRangedUnit() ? EIFUnitAIState::Holding : EIFUnitAIState::Returning;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Moving)
	{
		return;
	}

	if (CurrentState == EIFUnitAIState::Engaging)
	{
		if (!bExplicitAttackOrder
			&& !Unit->IsSiegeUnit()
			&& Cast<AIFStructure>(CurrentTarget.Get()) != nullptr
			&& Cast<AIFBaseCharacter>(InstigatorActor) != nullptr
			&& Dist2D <= 550.f)
		{
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Holding)
	{
		const float MaxHoldDist = Unit->IsRangedUnit() ? Unit->GetBaseAttackRange() : IFUnitAIInternal::HoldLeashTargetCm;
		if (Dist2D <= MaxHoldDist
			&& (!Unit->IsRangedUnit() || !Unit->IsTargetTooCloseForAttack(InstigatorActor))
			&& FVector::Dist2D(InstigatorActor->GetActorLocation(), SavedPostLocation) <= MaxHoldDist)
		{
			ReturnState = EIFUnitAIState::Holding;
			PostReturnState = EIFUnitAIState::Holding;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}

	const float MaxRetaliateDist = Unit->IsRangedUnit() ? Unit->GetBaseAttackRange() : 750.f;
	if (Dist2D <= MaxRetaliateDist && (!Unit->IsRangedUnit() || !Unit->IsTargetTooCloseForAttack(InstigatorActor)))
	{
		if (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Returning)
		{
			ReturnState = Unit->IsRangedUnit() ? EIFUnitAIState::Holding : EIFUnitAIState::Returning;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = SavedPostLocation;
		}
		else if (CurrentState == EIFUnitAIState::AttackMoving)
		{
			ReturnState = EIFUnitAIState::AttackMoving;
			EngagementAnchor = Unit->GetActorLocation();
		}
		else if (CurrentState == EIFUnitAIState::Following)
		{
			ReturnState = EIFUnitAIState::Following;
			EngagementAnchor = Unit->GetActorLocation();
		}
		EnterEngaging(InstigatorActor, false);
	}
}

void AIFUnitAIController::EnterIdle()
{
	if (CurrentState == EIFUnitAIState::Dead)
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
		World->GetTimerManager().ClearTimer(MoveWatchdogTimerHandle);
	}
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Returning;
	CurrentState = EIFUnitAIState::Idle;
	if (AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit))
	{
		Unit->SetPlantedState(false);
	}
	ResetUnitSpeedToDefault();
	StartScanTimer(IFUnitAIInternal::ScanIntervalSec);
}

void AIFUnitAIController::EnterHolding()
{
	if (CurrentState == EIFUnitAIState::Dead)
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
		World->GetTimerManager().ClearTimer(MoveWatchdogTimerHandle);
	}
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	PostReturnState = EIFUnitAIState::Holding;
	ReturnState = EIFUnitAIState::Holding;
	CurrentState = EIFUnitAIState::Holding;
	ResetUnitSpeedToDefault();
	if (AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit) && Unit->IsSiegeUnit())
	{
		Unit->SetPlantedState(true);
	}
	StartScanTimer(IFUnitAIInternal::ScanIntervalSec);
}

void AIFUnitAIController::EnterEngaging(AActor* Target, bool bIsExplicitAttack)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(Unit) || !IsValid(Target))
	{
		EnterIdle();
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScanTimerHandle);
		World->GetTimerManager().ClearTimer(MoveWatchdogTimerHandle);
	}

	CurrentState = EIFUnitAIState::Engaging;
	CurrentTarget = Target;
	LastKnownTargetLocation = Target->GetActorLocation();
	LastIssuedApproachLocation = FVector(FLT_MAX);
	bExplicitAttackOrder = bIsExplicitAttack;
	bInMeleeRange = false;

	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	ResetMoveProgress(Unit->GetActorLocation());

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			CombatTimerHandle,
			this,
			&AIFUnitAIController::OnCombatTimer,
			IFUnitAIInternal::CombatLoopIntervalSec,
			true,
			0.02f);
	}
}

void AIFUnitAIController::ResumePostCombatState()
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || CurrentState == EIFUnitAIState::Dead)
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
		World->GetTimerManager().ClearTimer(MoveWatchdogTimerHandle);
	}
	CurrentTarget.Reset();
	bInMeleeRange = false;
	Unit->SetPlantedState(false);
	ResetUnitSpeedToDefault();
	RestoreMovementFacing();

	switch (ReturnState)
	{
	case EIFUnitAIState::AttackMoving:
		ExecuteAttackMoveOrder(AssignedSlot, TargetFacingYaw);
		break;

	case EIFUnitAIState::Holding:
		if (FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(35.f))
		{
			PostReturnState = EIFUnitAIState::Holding;
			CurrentState = EIFUnitAIState::Returning;
			ResetMoveProgress(Unit->GetActorLocation());
			if (CommandMoveToLocation(SavedPostLocation, 18.f, true) == EPathFollowingRequestResult::Failed)
			{
				SavedPostLocation = Unit->GetActorLocation();
				SetDesiredFacingYaw(SavedPostFacingYaw);
				EnterHolding();
			}
			else
			{
				StartMoveWatchdog();
			}
		}
		else
		{
			CommandStopMovement();
			SetDesiredFacingYaw(SavedPostFacingYaw);
			EnterHolding();
		}
		break;

	case EIFUnitAIState::Following:
		if (AActor* const Leader = FollowLeader.Get(); IsValid(Leader))
		{
			ExecuteFollowOrder(Leader, FollowLocalOffset);
		}
		else
		{
			EnterIdle();
		}
		break;

	case EIFUnitAIState::Returning:
	default:
		if (FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(48.f))
		{
			PostReturnState = EIFUnitAIState::Idle;
			CurrentState = EIFUnitAIState::Returning;
			ResetMoveProgress(Unit->GetActorLocation());
			if (CommandMoveToLocation(SavedPostLocation, IFUnitAIInternal::MoveAcceptanceRadiusCm, true) == EPathFollowingRequestResult::Failed)
			{
				SavedPostLocation = Unit->GetActorLocation();
				SetDesiredFacingYaw(SavedPostFacingYaw);
				EnterIdle();
			}
			else
			{
				StartMoveWatchdog();
			}
		}
		else
		{
			CommandStopMovement();
			SetDesiredFacingYaw(SavedPostFacingYaw);
			EnterIdle();
		}
		break;
	}
}

void AIFUnitAIController::StartScanTimer(float IntervalSeconds)
{
	if (UWorld* const World = GetWorld())
	{
		const float Phase = FMath::FRandRange(0.02f, IntervalSeconds);
		World->GetTimerManager().SetTimer(
			ScanTimerHandle,
			this,
			&AIFUnitAIController::OnScanTimer,
			IntervalSeconds,
			true,
			Phase);
	}
}

void AIFUnitAIController::StartMoveWatchdog()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			MoveWatchdogTimerHandle,
			this,
			&AIFUnitAIController::OnMoveWatchdogTimer,
			IFUnitAIInternal::MoveWatchdogIntervalSec,
			true,
			IFUnitAIInternal::MoveWatchdogIntervalSec);
	}
}

void AIFUnitAIController::StopAllTimers()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScanTimerHandle);
		World->GetTimerManager().ClearTimer(MoveWatchdogTimerHandle);
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
	}
}

void AIFUnitAIController::ResetMoveProgress(const FVector& CurrentLocation)
{
	ProgressSampleLocation = CurrentLocation;
	LastProgressTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	StallRecoveryAttempts = 0;
}

bool AIFUnitAIController::RecoverUnitOntoNavMesh(AIFUnitCharacter* Unit) const
{
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return false;
	}

	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!IsValid(NavSys))
	{
		return false;
	}

	const FVector CurrentLoc = Unit->GetActorLocation();
	FNavLocation StartProjected;
	if (NavSys->ProjectPointToNavigation(CurrentLoc, StartProjected, FVector(220.f, 220.f, 350.f)))
	{
		const float DistSq = FVector::DistSquared2D(CurrentLoc, StartProjected.Location);
		if (DistSq > FMath::Square(6.f) && DistSq <= FMath::Square(200.f))
		{
			const float CapsuleHalfHeight = Unit->GetSimpleCollisionHalfHeight();
			const float SafeFeetZ = FMath::Max(StartProjected.Location.Z, CurrentLoc.Z - CapsuleHalfHeight);
			const FVector RecoveredLoc(
				StartProjected.Location.X,
				StartProjected.Location.Y,
				SafeFeetZ + CapsuleHalfHeight + 4.f);
			Unit->SetActorLocation(RecoveredLoc, true);
			return true;
		}
	}
	return false;
}

bool AIFUnitAIController::IsTemporarilyIgnoredTarget(const AActor* Candidate, double NowSeconds) const
{
	return IsValid(Candidate)
		&& StalledIgnoreTarget.Get() == Candidate
		&& NowSeconds < StalledIgnoreUntilSeconds;
}

void AIFUnitAIController::OnMoveWatchdogTimer()
{
	AIFUnitCharacter* const Unit = GetUnit();
	const UWorld* const World = GetWorld();
	if (!IsValid(Unit) || Unit->IsDead() || !IsValid(World))
	{
		return;
	}

	if (CurrentState != EIFUnitAIState::Moving
		&& CurrentState != EIFUnitAIState::AttackMoving
		&& CurrentState != EIFUnitAIState::Returning)
	{
		return;
	}

	const FVector CurrentLoc = Unit->GetActorLocation();
	const double Now = World->GetTimeSeconds();
	if (FVector::DistSquared2D(CurrentLoc, ProgressSampleLocation) >= FMath::Square(IFUnitAIInternal::StallMinProgressCm))
	{
		ProgressSampleLocation = CurrentLoc;
		LastProgressTimeSeconds = Now;
		StallRecoveryAttempts = 0;
		return;
	}

	if (Now - LastProgressTimeSeconds < IFUnitAIInternal::StallCheckIntervalSec)
	{
		return;
	}

	++StallRecoveryAttempts;
	LastProgressTimeSeconds = Now;
	RecoverUnitOntoNavMesh(Unit);

	const FVector GoalLocation = (CurrentState == EIFUnitAIState::Returning) ? SavedPostLocation : AssignedSlot;
	const float GoalAcceptance = (CurrentState == EIFUnitAIState::Returning && PostReturnState == EIFUnitAIState::Holding)
		? 18.f
		: IFUnitAIInternal::MoveAcceptanceRadiusCm;

	if (StallRecoveryAttempts == 1)
	{
		const EPathFollowingRequestResult::Type RetryRes = CommandMoveToLocation(GoalLocation, GoalAcceptance, true);
		if (RetryRes == EPathFollowingRequestResult::RequestSuccessful)
		{
			return;
		}
	}

	// Persistent stall or unreachable goal: settle cleanly so the unit never stays frozen in a move state.
	CommandStopMovement();
	SavedPostLocation = Unit->GetActorLocation();
	SavedPostFacingYaw = (CurrentState == EIFUnitAIState::Returning) ? SavedPostFacingYaw : TargetFacingYaw;
	SetDesiredFacingYaw(SavedPostFacingYaw);
	if (CurrentState == EIFUnitAIState::Returning && PostReturnState == EIFUnitAIState::Holding)
	{
		EnterHolding();
	}
	else
	{
		EnterIdle();
	}
}

void AIFUnitAIController::OnScanTimer()
{
	AIFUnitCharacter* const Unit = GetUnit();
	UWorld* const World = GetWorld();
	if (!IsValid(Unit) || Unit->IsDead() || !IsValid(World) || CurrentState == EIFUnitAIState::Dead)
	{
		StopAllTimers();
		return;
	}

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	const UIFUnitCrowdSubsystem* const Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>();

	const double NowSeconds = World->GetTimeSeconds();

	if (CurrentState == EIFUnitAIState::AttackMoving)
	{
		const float ScanRadius = Unit->IsRangedUnit()
			? FMath::Max(IFUnitAIInternal::AttackMoveAggroRadiusCm, Unit->GetBaseAttackRange())
			: IFUnitAIInternal::AttackMoveAggroRadiusCm;
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostileForRole(
			Unit->GetActorLocation(),
			ScanRadius,
			Unit->GetMinAttackRange(),
			GetGenericTeamId(),
			Hostile,
			Unit->GetActorLocation(),
			TNumericLimits<float>::Max(),
			Unit->IsSiegeUnit(),
			true,
			Unit)
			&& !IsTemporarilyIgnoredTarget(Hostile, NowSeconds))
		{
			ReturnState = EIFUnitAIState::AttackMoving;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = Unit->GetActorLocation();
			EnterEngaging(Hostile, false);
			return;
		}
		OnMoveWatchdogTimer();
		return;
	}

	if (CurrentState == EIFUnitAIState::Holding)
	{
		const float HoldScanRadius = Unit->IsRangedUnit()
			? Unit->GetBaseAttackRange()
			: IFUnitAIInternal::HoldEngageRadiusCm;
		const float HoldTargetLeash = Unit->IsRangedUnit()
			? (Unit->GetBaseAttackRange() + 80.f)
			: IFUnitAIInternal::HoldLeashTargetCm;
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostileForRole(
			Unit->GetActorLocation(),
			HoldScanRadius,
			Unit->GetMinAttackRange(),
			GetGenericTeamId(),
			Hostile,
			SavedPostLocation,
			HoldTargetLeash,
			Unit->IsSiegeUnit(),
			true,
			Unit)
			&& !IsTemporarilyIgnoredTarget(Hostile, NowSeconds))
		{
			ReturnState = EIFUnitAIState::Holding;
			PostReturnState = EIFUnitAIState::Holding;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(Hostile, false);
			return;
		}

		// Gently recover post if displaced by Hero parting and Hero has moved away.
		if (GetMoveStatus() == EPathFollowingStatus::Idle
			&& FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(48.f)
			&& (!IsValid(Crowd) || !Crowd->IsNearFriendlyHero(Unit, 145.f)))
		{
			PostReturnState = EIFUnitAIState::Holding;
			CurrentState = EIFUnitAIState::Returning;
			RestoreMovementFacing();
			ResetMoveProgress(Unit->GetActorLocation());
			if (CommandMoveToLocation(SavedPostLocation, 18.f, true) == EPathFollowingRequestResult::Failed)
			{
				SavedPostLocation = Unit->GetActorLocation();
				EnterHolding();
			}
			else
			{
				StartMoveWatchdog();
			}
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Following)
	{
		AActor* const Leader = FollowLeader.Get();
		if (!IsValid(Leader))
		{
			SavedPostLocation = Unit->GetActorLocation();
			SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
			EnterIdle();
			return;
		}

		UpdateFollowHeading(Leader);

		AActor* Hostile = nullptr;
		const bool bFoundNearUnit = IsValid(Registry) && Registry->FindNearestHostileBounded(
			Unit->GetActorLocation(),
			IFUnitAIInternal::FollowDefendRadiusCm,
			GetGenericTeamId(),
			Hostile,
			Leader->GetActorLocation(),
			IFUnitAIInternal::FollowLeashRadiusCm,
			true,
			Unit);

		if (!bFoundNearUnit && IsValid(Registry))
		{
			Registry->FindNearestHostileBounded(
				Leader->GetActorLocation(),
				IFUnitAIInternal::FollowDefendRadiusCm,
				GetGenericTeamId(),
				Hostile,
				Leader->GetActorLocation(),
				IFUnitAIInternal::FollowLeashRadiusCm,
				true,
				Unit);
		}

		if (IsValid(Hostile))
		{
			ReturnState = EIFUnitAIState::Following;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = Leader->GetActorLocation();
			EnterEngaging(Hostile, false);
			return;
		}

		const FVector DesiredSlot = ComputeFollowWorldSlot(Leader);
		const float SlotLagCm = FVector::Dist2D(Unit->GetActorLocation(), DesiredSlot);
		const float CatchupAlpha = FMath::GetMappedRangeValueClamped(FVector2D(250.f, 600.f), FVector2D(0.f, 1.f), SlotLagCm);
		Unit->SetDesiredMoveSpeed(FMath::Lerp(Unit->GetDefaultMoveSpeed(), Unit->GetFollowCatchupMaxSpeed(), CatchupAlpha));

		const bool bSlotShifted = FVector::DistSquared2D(DesiredSlot, LastIssuedFollowSlot) > FMath::Square(IFUnitAIInternal::FollowSlotRepathDistCm);
		const bool bIdleLagging = (GetMoveStatus() == EPathFollowingStatus::Idle) && (SlotLagCm > IFUnitAIInternal::FollowLagRepathDistCm);
		if (bSlotShifted || bIdleLagging)
		{
			LastIssuedFollowSlot = DesiredSlot;
			RestoreMovementFacing();
			CommandMoveToLocation(DesiredSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle && SlotLagCm < 65.f)
		{
			SetDesiredFacingYaw(SmoothedLeaderHeadingYaw);
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Idle)
	{
		const float IdleScanRadius = Unit->IsRangedUnit()
			? Unit->GetBaseAttackRange()
			: IFUnitAIInternal::SelfDefenseScanRadiusCm;
		AActor* Hostile = nullptr;
		// Without an order, Ranged & Siege fire in place at the closest valid hostile in range (like towers).
		if (IsValid(Registry) && Registry->FindNearestHostileForRole(
			Unit->GetActorLocation(),
			IdleScanRadius,
			Unit->GetMinAttackRange(),
			GetGenericTeamId(),
			Hostile,
			SavedPostLocation,
			TNumericLimits<float>::Max(),
			false,
			true,
			Unit)
			&& !IsTemporarilyIgnoredTarget(Hostile, NowSeconds))
		{
			ReturnState = Unit->IsRangedUnit() ? EIFUnitAIState::Holding : EIFUnitAIState::Returning;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(Hostile, false);
			return;
		}

		// Gently recover formation post if displaced by Hero parting and Hero has moved away.
		if (GetMoveStatus() == EPathFollowingStatus::Idle
			&& FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(48.f)
			&& (!IsValid(Crowd) || !Crowd->IsNearFriendlyHero(Unit, 145.f)))
		{
			PostReturnState = EIFUnitAIState::Idle;
			CurrentState = EIFUnitAIState::Returning;
			RestoreMovementFacing();
			ResetMoveProgress(Unit->GetActorLocation());
			if (CommandMoveToLocation(SavedPostLocation, IFUnitAIInternal::MoveAcceptanceRadiusCm, true) == EPathFollowingRequestResult::Failed)
			{
				SavedPostLocation = Unit->GetActorLocation();
				EnterIdle();
			}
			else
			{
				StartMoveWatchdog();
			}
		}
	}
}

void AIFUnitAIController::OnCombatTimer()
{
	AIFUnitCharacter* const Unit = GetUnit();
	UWorld* const World = GetWorld();
	if (!IsValid(Unit) || Unit->IsDead() || !IsValid(World) || CurrentState != EIFUnitAIState::Engaging)
	{
		StopAllTimers();
		return;
	}

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	AActor* Target = CurrentTarget.Get();

	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target))
	{
		if (bExplicitAttackOrder)
		{
			// Strict bounded re-acquisition: never chase across the map once the local fight is over.
			AActor* NextTarget = nullptr;
			const bool bFoundLocal = IsValid(Registry) && (
				Registry->FindNearestHostileBounded(
					LastKnownTargetLocation,
					IFUnitAIInternal::LocalReacquireRadiusCm,
					GetGenericTeamId(),
					NextTarget,
					EngagementAnchor,
					IFUnitAIInternal::MaxExplicitAttackDriftCm,
					true,
					Unit)
				|| Registry->FindNearestHostileBounded(
					Unit->GetActorLocation(),
					IFUnitAIInternal::LocalReacquireRadiusCm,
					GetGenericTeamId(),
					NextTarget,
					EngagementAnchor,
					IFUnitAIInternal::MaxExplicitAttackDriftCm,
					true,
					Unit));

			if (bFoundLocal && IsValid(NextTarget))
			{
				CurrentTarget = NextTarget;
				LastKnownTargetLocation = NextTarget->GetActorLocation();
				LastIssuedApproachLocation = FVector(FLT_MAX);
				bInMeleeRange = false;
				RestoreMovementFacing();
				IssueApproachMove(NextTarget, Unit);
				return;
			}

			bExplicitAttackOrder = false;
			CurrentTarget.Reset();
			World->GetTimerManager().ClearTimer(CombatTimerHandle);
			CommandStopMovement();
			SavedPostLocation = Unit->GetActorLocation();
			SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
			EnterIdle();
			return;
		}

		if (ReturnState == EIFUnitAIState::AttackMoving && IsValid(Registry))
		{
			AActor* NextTarget = nullptr;
			if (Registry->FindNearestHostile(
				Unit->GetActorLocation(), IFUnitAIInternal::AttackMoveLocalClearRadiusCm, GetGenericTeamId(), NextTarget, true, Unit))
			{
				CurrentTarget = NextTarget;
				LastKnownTargetLocation = NextTarget->GetActorLocation();
				LastIssuedApproachLocation = FVector(FLT_MAX);
				bInMeleeRange = false;
				RestoreMovementFacing();
				IssueApproachMove(NextTarget, Unit);
				return;
			}
		}

		ResumePostCombatState();
		return;
	}

	LastKnownTargetLocation = Target->GetActorLocation();

	if (!bExplicitAttackOrder)
	{
		bool bLeashBroken = false;
		if (ReturnState == EIFUnitAIState::Holding)
		{
			const float UnitDistSq = FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation);
			const float TargetDist = Cast<AIFStructure>(Target)
				? Cast<AIFStructure>(Target)->GetHorizontalSurfaceDistance(SavedPostLocation)
				: FVector::Dist2D(Target->GetActorLocation(), SavedPostLocation);
			const float MaxHoldTargetDist = Unit->IsRangedUnit()
				? (Unit->GetBaseAttackRange() + 80.f)
				: IFUnitAIInternal::HoldLeashTargetCm;
			bLeashBroken = (UnitDistSq > FMath::Square(IFUnitAIInternal::HoldLeashUnitCm))
				|| (TargetDist > MaxHoldTargetDist);
		}
		else if (ReturnState == EIFUnitAIState::Returning)
		{
			const float MaxReturnLeash = Unit->IsRangedUnit()
				? FMath::Max(IFUnitAIInternal::SelfDefenseScanRadiusCm + 250.f, Unit->GetBaseAttackRange() + 180.f)
				: (IFUnitAIInternal::SelfDefenseScanRadiusCm + 250.f);
			bLeashBroken = FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(MaxReturnLeash);
		}
		else if (ReturnState == EIFUnitAIState::Following)
		{
			const AActor* const Leader = FollowLeader.Get();
			bLeashBroken = !IsValid(Leader) || FVector::DistSquared2D(Unit->GetActorLocation(), Leader->GetActorLocation()) > FMath::Square(IFUnitAIInternal::FollowLeashRadiusCm + 150.f);
		}

		if (bLeashBroken)
		{
			ResumePostCombatState();
			return;
		}
	}

	// Siege MinRange guard: if a hostile enters inside MinRange, re-target any valid hostile outside MinRange instead of freezing.
	if (Unit->IsRangedUnit() && Unit->IsTargetTooCloseForAttack(Target))
	{
		AActor* AltTarget = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostileForRole(
			Unit->GetActorLocation(),
			Unit->GetBaseAttackRange(),
			Unit->GetMinAttackRange(),
			GetGenericTeamId(),
			AltTarget,
			EngagementAnchor,
			TNumericLimits<float>::Max(),
			Unit->IsSiegeUnit(),
			true,
			Unit)
			&& IsValid(AltTarget) && AltTarget != Target)
		{
			Target = AltTarget;
			CurrentTarget = AltTarget;
			LastKnownTargetLocation = AltTarget->GetActorLocation();
			LastIssuedApproachLocation = FVector(FLT_MAX);
		}
		else if (ReturnState == EIFUnitAIState::Holding)
		{
			ResumePostCombatState();
			return;
		}
		else
		{
			CommandStopMovement();
			return;
		}
	}

	// Prioritize live Hero/Soldier threats and active Towers over beating on passive structures/walls.
	// Siege units and explicit player AttackTarget orders are exempt so units never disobey a player command.
	if (IsValid(Registry) && !Unit->IsSiegeUnit() && !bExplicitAttackOrder)
	{
		if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
		{
			const EIFStructureType TargetType = StructTarget->GetStructureType();
			const bool bIsPassiveBarrier = (TargetType == EIFStructureType::WallSegment
				|| TargetType == EIFStructureType::WallCorner
				|| TargetType == EIFStructureType::Gate);
			const float ThreatScanRadius = bIsPassiveBarrier ? 520.f : 360.f;
			AActor* CloseThreat = nullptr;
			if (Registry->FindNearestHostile(Unit->GetActorLocation(), ThreatScanRadius, GetGenericTeamId(), CloseThreat, true, Unit)
				&& IsValid(CloseThreat)
				&& CloseThreat != Target)
			{
				const bool bThreatIsCharacter = (Cast<AIFBaseCharacter>(CloseThreat) != nullptr);
				const AIFStructure* const ThreatStruct = Cast<AIFStructure>(CloseThreat);
				const bool bThreatIsHighValue = IsValid(ThreatStruct)
					&& (ThreatStruct->GetStructureType() == EIFStructureType::GuardTower
						|| (bIsPassiveBarrier && (ThreatStruct->IsKeep() || ThreatStruct->IsBarracks() || ThreatStruct->GetStructureType() == EIFStructureType::Farm || ThreatStruct->GetStructureType() == EIFStructureType::GoldMine)));
				if (bThreatIsCharacter || bThreatIsHighValue)
				{
					Target = CloseThreat;
					CurrentTarget = CloseThreat;
					LastKnownTargetLocation = CloseThreat->GetActorLocation();
					LastIssuedApproachLocation = FVector(FLT_MAX);
					bInMeleeRange = false;
					bExplicitAttackOrder = false;
				}
			}
		}
		else if (!bInMeleeRange && Cast<AIFBaseCharacter>(Target) != nullptr)
		{
			const float DistToCurrentSq = FVector::DistSquared2D(Unit->GetActorLocation(), LastKnownTargetLocation);
			if (DistToCurrentSq > FMath::Square(240.f))
			{
				AActor* CloseThreat = nullptr;
				if (Registry->FindNearestHostile(Unit->GetActorLocation(), 135.f, GetGenericTeamId(), CloseThreat, false, Unit)
					&& IsValid(CloseThreat)
					&& CloseThreat != Target
					&& Cast<AIFBaseCharacter>(CloseThreat) != nullptr)
				{
					Target = CloseThreat;
					CurrentTarget = CloseThreat;
					LastKnownTargetLocation = CloseThreat->GetActorLocation();
					LastIssuedApproachLocation = FVector(FLT_MAX);
				}
			}
		}
	}

	const bool bInAttackReach = Unit->IsTargetInMeleeReach(Target, bInMeleeRange)
		&& (!Unit->IsRangedUnit() || (!Unit->IsTargetTooCloseForAttack(Target) && Unit->HasLineOfSightToTarget(Target)));

	if (bInAttackReach)
	{
		ResetMoveProgress(Unit->GetActorLocation());
		if (!bInMeleeRange)
		{
			bInMeleeRange = true;
			CommandStopMovement();
		}
		if (Unit->IsSiegeUnit())
		{
			Unit->SetPlantedState(true);
		}

		FVector LookPoint = Target->GetActorLocation();
		if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
		{
			LookPoint = StructTarget->GetClosestSurfacePoint(Unit->GetActorLocation());
		}
		const FVector ToTarget = (LookPoint - Unit->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			const float DesiredYaw = ToTarget.Rotation().Yaw;
			SetDesiredFacingYaw(DesiredYaw);

			const float DeltaYaw = FMath::Abs(FRotator::NormalizeAxis(DesiredYaw - Unit->GetActorRotation().Yaw));
			if (Unit->IsRangedUnit())
			{
				if (DeltaYaw <= Unit->GetFireArcHalfAngleDeg() && Unit->CanStartRangedAttack())
				{
					Unit->TryStartRangedAttack(Target);
				}
			}
			else if (DeltaYaw <= 45.f)
			{
				if (UIFCombatComponent* const Combat = Unit->GetCombatComponent(); IsValid(Combat) && Combat->IsCombatReady() && Combat->IsIdle())
				{
					Combat->TryStartAttack();
				}
			}
		}
		return;
	}

	if (Unit->IsRangedUnit()
		&& !bExplicitAttackOrder
		&& (ReturnState == EIFUnitAIState::Holding || ReturnState == EIFUnitAIState::Returning))
	{
		// Idle/Holding ranged and siege units act like stationary turrets and never walk off-post to chase.
		CommandStopMovement();
		ResumePostCombatState();
		return;
	}

	if (bInMeleeRange)
	{
		bInMeleeRange = false;
		if (Unit->IsSiegeUnit())
		{
			Unit->SetPlantedState(false);
		}
		RestoreMovementFacing();
		LastIssuedApproachLocation = FVector(FLT_MAX);
		ResetMoveProgress(Unit->GetActorLocation());
	}

	// Watchdog for stalled approach (e.g. partial path blocked by wall/crowd/closed gate).
	const FVector CurrentLoc = Unit->GetActorLocation();
	const double NowSeconds = World->GetTimeSeconds();
	if (FVector::DistSquared2D(CurrentLoc, ProgressSampleLocation) >= FMath::Square(IFUnitAIInternal::StallMinProgressCm))
	{
		ProgressSampleLocation = CurrentLoc;
		LastProgressTimeSeconds = NowSeconds;
		StallRecoveryAttempts = 0;
	}
	else if (NowSeconds - LastProgressTimeSeconds >= IFUnitAIInternal::StallCheckIntervalSec)
	{
		++StallRecoveryAttempts;
		LastProgressTimeSeconds = NowSeconds;
		RecoverUnitOntoNavMesh(Unit);

		if (StallRecoveryAttempts == 1)
		{
			FVector DirectPt = Target->GetActorLocation();
			if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
			{
				DirectPt = StructTarget->GetClosestSurfacePoint(Unit->GetActorLocation());
			}
			LastIssuedApproachLocation = DirectPt;
			CommandMoveToLocation(DirectPt, IFUnitAIInternal::ApproachAcceptanceRadiusCm, true);
			return;
		}

		StalledIgnoreTarget = Target;
		StalledIgnoreUntilSeconds = NowSeconds + IFUnitAIInternal::StalledTargetIgnoreSec;

		AActor* AltTarget = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostile(
			CurrentLoc, IFUnitAIInternal::LocalReacquireRadiusCm, GetGenericTeamId(), AltTarget, true, Unit)
			&& IsValid(AltTarget) && AltTarget != Target)
		{
			CurrentTarget = AltTarget;
			LastKnownTargetLocation = AltTarget->GetActorLocation();
			LastIssuedApproachLocation = FVector(FLT_MAX);
			ResetMoveProgress(CurrentLoc);
			IssueApproachMove(AltTarget, Unit);
			return;
		}

		if (bExplicitAttackOrder)
		{
			bExplicitAttackOrder = false;
			CurrentTarget.Reset();
			World->GetTimerManager().ClearTimer(CombatTimerHandle);
			CommandStopMovement();
			SavedPostLocation = CurrentLoc;
			SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
			EnterIdle();
			return;
		}

		ResumePostCombatState();
		return;
	}

	IssueApproachMove(Target, Unit);
}

void AIFUnitAIController::IssueApproachMove(AActor* Target, AIFUnitCharacter* Unit)
{
	if (!IsValid(Target) || !IsValid(Unit))
	{
		return;
	}

	FVector ApproachPoint = Target->GetActorLocation();
	if (const UIFUnitCrowdSubsystem* const Crowd = GetWorld() ? GetWorld()->GetSubsystem<UIFUnitCrowdSubsystem>() : nullptr)
	{
		ApproachPoint = Crowd->ComputeMeleeApproachPoint(Unit, Target);
	}

	const bool bPointShifted = FVector::DistSquared2D(ApproachPoint, LastIssuedApproachLocation) > FMath::Square(IFUnitAIInternal::ApproachShiftRepathCm);
	const bool bNotAlreadyAtApproach = FVector::DistSquared2D(Unit->GetActorLocation(), ApproachPoint) > FMath::Square(IFUnitAIInternal::ApproachAcceptanceRadiusCm + 10.f);
	if ((GetMoveStatus() == EPathFollowingStatus::Idle && bNotAlreadyAtApproach) || bPointShifted)
	{
		LastIssuedApproachLocation = ApproachPoint;
		CommandMoveToLocation(ApproachPoint, IFUnitAIInternal::ApproachAcceptanceRadiusCm, true);
	}
}

void AIFUnitAIController::UpdateFollowHeading(const AActor* Leader)
{
	if (!IsValid(Leader))
	{
		return;
	}

	const FVector LeaderLoc = Leader->GetActorLocation();
	const FVector Delta = LeaderLoc - LastHeadingSampleLoc;
	if (Delta.SizeSquared2D() >= FMath::Square(IFUnitAIInternal::FollowHeadingUpdateDistCm))
	{
		SmoothedLeaderHeadingYaw = Delta.GetSafeNormal2D().Rotation().Yaw;
		LastHeadingSampleLoc = LeaderLoc;
	}
}

FVector AIFUnitAIController::ComputeFollowWorldSlot(const AActor* Leader) const
{
	if (!IsValid(Leader))
	{
		return SavedPostLocation;
	}

	const FRotator HeadingRot(0.f, SmoothedLeaderHeadingYaw, 0.f);
	const FVector Desired = Leader->GetActorLocation() + HeadingRot.RotateVector(FollowLocalOffset);

	if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(Desired, Projected, FVector(150.f, 150.f, 220.f)))
		{
			return Projected.Location;
		}
	}
	return Desired;
}

EPathFollowingRequestResult::Type AIFUnitAIController::CommandMoveToLocation(
	const FVector& Destination,
	float AcceptanceRadius,
	bool bAllowPartialPath)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return EPathFollowingRequestResult::Failed;
	}

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}

	FVector ResolvedGoal = Destination;
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (IsValid(NavSys))
	{
		FNavLocation ProjectedGoal;
		if (NavSys->ProjectPointToNavigation(Destination, ProjectedGoal, FVector(250.f, 250.f, 400.f))
			&& FVector::DistSquared2D(Destination, ProjectedGoal.Location) <= FMath::Square(300.f))
		{
			ResolvedGoal = ProjectedGoal.Location;
		}
	}

	const float EffectiveAcceptance = FMath::Max(AcceptanceRadius, Unit->GetSimpleCollisionRadius() * 0.65f);
	if (FVector::DistSquared2D(Unit->GetActorLocation(), ResolvedGoal) <= FMath::Square(EffectiveAcceptance + 8.f))
	{
		return EPathFollowingRequestResult::AlreadyAtGoal;
	}

	FAIMoveRequest MoveReq(ResolvedGoal);
	MoveReq.SetAcceptanceRadius(FMath::Max(EffectiveAcceptance, 5.f));
	MoveReq.SetUsePathfinding(true);
	MoveReq.SetAllowPartialPath(bAllowPartialPath);
	MoveReq.SetProjectGoalLocation(true);
	MoveReq.SetCanStrafe(false);
	MoveReq.SetReachTestIncludesAgentRadius(false);
	MoveReq.SetReachTestIncludesGoalRadius(false);

	// Guard against synchronous OnMoveCompleted(Aborted/Failed) callbacks clobbering the new order.
	bIssuingNewMoveOrder = true;
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	FPathFollowingRequestResult ReqResult = MoveTo(MoveReq);

	// If the unit stood slightly off-NavMesh (e.g. slope seam or crowd edge), project back onto NavMesh and retry once.
	if (ReqResult.Code == EPathFollowingRequestResult::Failed && IsValid(NavSys))
	{
		const FVector CurrentLoc = Unit->GetActorLocation();
		FNavLocation StartProjected;
		if (NavSys->ProjectPointToNavigation(CurrentLoc, StartProjected, FVector(220.f, 220.f, 350.f)))
		{
			const float DistSq = FVector::DistSquared2D(CurrentLoc, StartProjected.Location);
			if (DistSq > FMath::Square(6.f) && DistSq <= FMath::Square(200.f))
			{
				const float CapsuleHalfHeight = Unit->GetSimpleCollisionHalfHeight();
				const FVector RecoveredLoc(
					StartProjected.Location.X,
					StartProjected.Location.Y,
					StartProjected.Location.Z + CapsuleHalfHeight);
				Unit->SetActorLocation(RecoveredLoc, true);
				ReqResult = MoveTo(MoveReq);
			}
		}
	}

	ActiveMoveRequestId = (ReqResult.Code == EPathFollowingRequestResult::RequestSuccessful)
		? ReqResult.MoveId
		: FAIRequestID::InvalidRequest;
	bIssuingNewMoveOrder = false;

	return ReqResult.Code;
}

void AIFUnitAIController::CommandStopMovement()
{
	bIssuingNewMoveOrder = true;
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	StopMovement();
	bIssuingNewMoveOrder = false;
}

void AIFUnitAIController::SetDesiredFacingYaw(float YawDegrees)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
	}

	SetControlRotation(FRotator(0.f, FRotator::NormalizeAxis(YawDegrees), 0.f));
}

void AIFUnitAIController::RestoreMovementFacing()
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
	{
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
	}
}

void AIFUnitAIController::ResetUnitSpeedToDefault()
{
	if (AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit))
	{
		Unit->ClearCohesiveMarchSpeedOverride();
		Unit->SetDesiredMoveSpeed(Unit->GetDefaultMoveSpeed());
	}
}
