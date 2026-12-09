#include "AI/IFUnitAIController.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Castle/IFStructure.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFLog.h"
#include "Engine/World.h"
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
	constexpr float CombatLoopIntervalSec = 0.10f;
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

	if (CurrentState == EIFUnitAIState::Dead || Result.Code == EPathFollowingResult::Aborted)
	{
		return;
	}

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

void AIFUnitAIController::ExecuteMoveOrder(const FVector& Destination, float FacingYaw)
{
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(GetUnit()))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;

	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Returning;
	CurrentState = EIFUnitAIState::Moving;

	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	CommandMoveToLocation(AssignedSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
}

void AIFUnitAIController::ExecuteAttackMoveOrder(const FVector& Destination, float FacingYaw)
{
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(GetUnit()))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;

	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::AttackMoving;
	CurrentState = EIFUnitAIState::AttackMoving;

	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	CommandMoveToLocation(AssignedSlot, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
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
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(GetUnit()) || !IsValid(LeaderActor))
	{
		return;
	}

	StopAllTimers();
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;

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
	if (CurrentState == EIFUnitAIState::Dead || !IsValid(GetUnit()))
	{
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), TargetActor))
	{
		EnterIdle();
		return;
	}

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
		|| CurrentState == EIFUnitAIState::Moving
		|| CurrentState == EIFUnitAIState::Engaging
		|| !IsValid(Unit)
		|| !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), InstigatorActor))
	{
		return;
	}

	const float Dist2D = FVector::Dist2D(Unit->GetActorLocation(), InstigatorActor->GetActorLocation());

	if (CurrentState == EIFUnitAIState::Holding)
	{
		if (Dist2D <= IFUnitAIInternal::HoldLeashTargetCm
			&& FVector::Dist2D(InstigatorActor->GetActorLocation(), SavedPostLocation) <= IFUnitAIInternal::HoldLeashTargetCm)
		{
			ReturnState = EIFUnitAIState::Holding;
			PostReturnState = EIFUnitAIState::Holding;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Returning)
	{
		if (Dist2D <= 320.f)
		{
			ReturnState = EIFUnitAIState::Returning;
			EngagementAnchor = SavedPostLocation;
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}

	if (Dist2D <= 750.f)
	{
		if (CurrentState == EIFUnitAIState::Idle)
		{
			ReturnState = EIFUnitAIState::Returning;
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
	}
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	PostReturnState = EIFUnitAIState::Idle;
	ReturnState = EIFUnitAIState::Returning;
	CurrentState = EIFUnitAIState::Idle;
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
	}
	CurrentTarget.Reset();
	bExplicitAttackOrder = false;
	bInMeleeRange = false;
	PostReturnState = EIFUnitAIState::Holding;
	ReturnState = EIFUnitAIState::Holding;
	CurrentState = EIFUnitAIState::Holding;
	ResetUnitSpeedToDefault();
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
	}

	CurrentState = EIFUnitAIState::Engaging;
	CurrentTarget = Target;
	LastKnownTargetLocation = Target->GetActorLocation();
	LastIssuedApproachLocation = FVector(FLT_MAX);
	bExplicitAttackOrder = bIsExplicitAttack;
	bInMeleeRange = false;

	ResetUnitSpeedToDefault();
	RestoreMovementFacing();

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
	}
	CurrentTarget.Reset();
	bInMeleeRange = false;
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
			CommandMoveToLocation(SavedPostLocation, 18.f, true);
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
			CommandMoveToLocation(SavedPostLocation, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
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

void AIFUnitAIController::StopAllTimers()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScanTimerHandle);
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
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

	if (CurrentState == EIFUnitAIState::AttackMoving)
	{
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostile(
			Unit->GetActorLocation(), IFUnitAIInternal::AttackMoveAggroRadiusCm, GetGenericTeamId(), Hostile, true, Unit))
		{
			ReturnState = EIFUnitAIState::AttackMoving;
			PostReturnState = EIFUnitAIState::Idle;
			EngagementAnchor = Unit->GetActorLocation();
			EnterEngaging(Hostile, false);
		}
		return;
	}

	if (CurrentState == EIFUnitAIState::Holding)
	{
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostileBounded(
			Unit->GetActorLocation(),
			IFUnitAIInternal::HoldEngageRadiusCm,
			GetGenericTeamId(),
			Hostile,
			SavedPostLocation,
			IFUnitAIInternal::HoldLeashTargetCm,
			true,
			Unit))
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
			CommandMoveToLocation(SavedPostLocation, 18.f, true);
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
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostile(
			Unit->GetActorLocation(), IFUnitAIInternal::SelfDefenseScanRadiusCm, GetGenericTeamId(), Hostile, true, Unit))
		{
			ReturnState = EIFUnitAIState::Returning;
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
			CommandMoveToLocation(SavedPostLocation, IFUnitAIInternal::MoveAcceptanceRadiusCm, true);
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
			bLeashBroken = (UnitDistSq > FMath::Square(IFUnitAIInternal::HoldLeashUnitCm))
				|| (TargetDist > IFUnitAIInternal::HoldLeashTargetCm);
		}
		else if (ReturnState == EIFUnitAIState::Returning)
		{
			bLeashBroken = FVector::DistSquared2D(Unit->GetActorLocation(), SavedPostLocation) > FMath::Square(IFUnitAIInternal::SelfDefenseScanRadiusCm + 250.f);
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

	// Switch opportunistically to a very close enemy if our current target is still far away.
	if (!bInMeleeRange && IsValid(Registry) && Cast<AIFBaseCharacter>(Target) != nullptr)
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

	if (Unit->IsTargetInMeleeReach(Target, bInMeleeRange))
	{
		if (!bInMeleeRange)
		{
			bInMeleeRange = true;
			CommandStopMovement();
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
			if (DeltaYaw <= 45.f)
			{
				if (UIFCombatComponent* const Combat = Unit->GetCombatComponent(); IsValid(Combat) && Combat->IsCombatReady() && Combat->IsIdle())
				{
					Combat->TryStartAttack();
				}
			}
		}
		return;
	}

	if (bInMeleeRange)
	{
		bInMeleeRange = false;
		RestoreMovementFacing();
		LastIssuedApproachLocation = FVector(FLT_MAX);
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
	if (GetMoveStatus() == EPathFollowingStatus::Idle || bPointShifted)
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
	if (!IsValid(GetPawn()))
	{
		return EPathFollowingRequestResult::Failed;
	}

	FAIMoveRequest MoveReq(Destination);
	MoveReq.SetAcceptanceRadius(FMath::Max(AcceptanceRadius, 5.f));
	MoveReq.SetUsePathfinding(true);
	MoveReq.SetAllowPartialPath(bAllowPartialPath);
	MoveReq.SetProjectGoalLocation(true);
	MoveReq.SetCanStrafe(false);
	MoveReq.SetReachTestIncludesAgentRadius(false);
	MoveReq.SetReachTestIncludesGoalRadius(false);

	return MoveTo(MoveReq).Code;
}

void AIFUnitAIController::CommandStopMovement()
{
	StopMovement();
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
		Unit->SetDesiredMoveSpeed(Unit->GetDefaultMoveSpeed());
	}
}
