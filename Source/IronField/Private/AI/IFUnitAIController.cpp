#include "AI/IFUnitAIController.h"

#include "AI/IFAISettings.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "AI/IFNavAreas.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "Navigation/CrowdManager.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"

AIFUnitAIController::AIFUnitAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
	DefaultNavigationFilterClass = UIFNavFilter_Infantry::StaticClass();

	if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		Follower->SetCrowdPathOffset(false, false);
		Follower->SetCrowdAvoidanceQuality(ECrowdAvoidanceQuality::Medium, false);
		Follower->SetCrowdRotateToVelocity(false);
		Follower->SetBlockDetection(30.f, 0.35f, 7);
	}
}

AIFUnitCharacter* AIFUnitAIController::GetUnit() const
{
	return ControlledUnit.Get();
}

const FIFUnitAITuningConfig& AIFUnitAIController::GetAITuning() const
{
	static const FIFUnitAITuningConfig DefaultTuning;
	const AIFUnitCharacter* const Unit = GetUnit();
	return IsValid(Unit) ? Unit->GetAITuningConfig() : DefaultTuning;
}

float AIFUnitAIController::GetIdleIntervalSeconds() const
{
	if (const UIFAISettings* const Settings = UIFAISettings::Get())
	{
		return FMath::Max(0.05f, Settings->IdleTickInterval);
	}
	return GetAITuning().ScanInterval;
}

float AIFUnitAIController::GetCombatIntervalSeconds() const
{
	if (const UIFAISettings* const Settings = UIFAISettings::Get())
	{
		return FMath::Max(0.05f, Settings->CombatTickInterval);
	}
	return GetAITuning().CombatInterval;
}

FName AIFUnitAIController::GetCurrentAIStateName() const
{
	switch (FSMState)
	{
	case EIFUnitFSMState::IdleGuard:    return TEXT("IdleGuard");
	case EIFUnitFSMState::MoveToSlot:   return bReturningToPost ? TEXT("ReturnToPost") : (bAttackMove ? TEXT("AttackMove") : TEXT("MoveToSlot"));
	case EIFUnitFSMState::FollowLeader: return TEXT("FollowLeader");
	case EIFUnitFSMState::EngageTarget: return TEXT("EngageTarget");
	case EIFUnitFSMState::Dead:         return TEXT("Dead");
	default:                            return NAME_None;
	}
}

EIFUnitAIState AIFUnitAIController::GetUnitAIState() const
{
	switch (FSMState)
	{
	case EIFUnitFSMState::IdleGuard:    return EIFUnitAIState::Idle;
	case EIFUnitFSMState::MoveToSlot:   return bReturningToPost ? EIFUnitAIState::Returning : EIFUnitAIState::Moving;
	case EIFUnitFSMState::FollowLeader: return EIFUnitAIState::Following;
	case EIFUnitFSMState::EngageTarget: return EIFUnitAIState::Engaging;
	case EIFUnitFSMState::Dead:
	default:                            return EIFUnitAIState::Dead;
	}
}

FVector AIFUnitAIController::GetAssignedSlot() const
{
	if (FSMState == EIFUnitFSMState::MoveToSlot && !bReturningToPost)
	{
		return AssignedSlot;
	}
	if (FSMState == EIFUnitFSMState::IdleGuard || (FSMState == EIFUnitFSMState::MoveToSlot && bReturningToPost))
	{
		return SavedPostLocation;
	}
	const AIFUnitCharacter* Unit = GetUnit();
	return Unit ? Unit->GetActorLocation() : FVector::ZeroVector;
}

float AIFUnitAIController::GetDesiredFacingYaw() const
{
	if (FSMState == EIFUnitFSMState::MoveToSlot && !bReturningToPost)
	{
		return TargetFacingYaw;
	}
	if (FSMState == EIFUnitFSMState::IdleGuard || (FSMState == EIFUnitFSMState::MoveToSlot && bReturningToPost))
	{
		return SavedPostFacingYaw;
	}
	const AIFUnitCharacter* Unit = GetUnit();
	return Unit ? Unit->GetActorRotation().Yaw : 0.f;
}

bool AIFUnitAIController::CanAcceptOrder(const FIFTacticalOrder& Order) const
{
	const AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || FSMState == EIFUnitFSMState::Dead)
	{
		return false;
	}

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
	case EIFOrderType::AttackMove:
	case EIFOrderType::GuardAnchor:
	case EIFOrderType::Stop:
		return true;

	case EIFOrderType::AttackTarget:
		return UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Order.TargetActor.Get());

	case EIFOrderType::FollowActor:
		return IsValid(Order.TargetActor.Get());

	case EIFOrderType::CrewSiegeEngine:
	{
		const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Order.TargetActor.Get());
		if (!IsValid(Engine) || !Engine->IsAlive() || !IFTeamUtils::AreFriendly(Unit, Engine))
		{
			return false;
		}
		const UIFSiegeCrewComponent* const Crew = Engine->GetSiegeCrewComponent();
		return IsValid(Crew) && Crew->HasOpenSlot();
	}

	default:
		return false;
	}
}

void AIFUnitAIController::ReceiveOrder(const FIFTacticalOrder& Order)
{
	Super::ReceiveOrder(Order);

	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || FSMState == EIFUnitFSMState::Dead)
	{
		return;
	}

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
		Unit->DetachFromSiegeCrew();
		Unit->SetActiveFormation(Order.Formation);
		EnterMoveToSlot(Order.TargetLocation, Order.FacingYaw, Order.CohesiveMarchSpeed, true, false, false);
		break;

	case EIFOrderType::AttackMove:
		if (Order.Source == EIFTacticalOrderSource::AICommander
			&& FSMState == EIFUnitFSMState::EngageTarget
			&& UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), CurrentTarget.Get())
			&& FVector::Dist2D(CurrentTarget->GetActorLocation(), Order.TargetLocation) <= 900.f)
		{
			break;
		}
		Unit->DetachFromSiegeCrew();
		Unit->SetActiveFormation(Order.Formation);
		EnterMoveToSlot(Order.TargetLocation, Order.FacingYaw, Order.CohesiveMarchSpeed, true, true, false);
		break;

	case EIFOrderType::AttackTarget:
		Unit->DetachFromSiegeCrew();
		ExecuteAttackTargetOrder(Order.TargetActor.Get());
		break;

	case EIFOrderType::FollowActor:
		Unit->DetachFromSiegeCrew();
		Unit->SetActiveFormation(Order.Formation);
		ExecuteFollowOrder(Order.TargetActor.Get(), Order.TargetLocation);
		break;

	case EIFOrderType::GuardAnchor:
		Unit->DetachFromSiegeCrew();
		Unit->SetActiveFormation(Order.Formation);
		SavedPostLocation = Order.TargetLocation.IsNearlyZero() ? Unit->GetCrowdAgentLocation() : Order.TargetLocation;
		SavedPostFacingYaw = FRotator::NormalizeAxis(Order.FacingYaw);
		if (Order.LeashRadiusCm > 0.f)
		{
			GuardLeashRadiusCm = Order.LeashRadiusCm;
			GuardAcquireRadiusCm = FMath::Min(GuardLeashRadiusCm * 0.75f, FMath::Max(GetAITuning().SelfDefenseRadius, GuardLeashRadiusCm * 0.65f));
		}
		else
		{
			GuardLeashRadiusCm = 0.f;
			GuardAcquireRadiusCm = 0.f;
		}
		bAttackMove = false;
		bResumeAttackMoveAfterCombat = false;
		FollowLeader.Reset();
		if (IsAtDestination(SavedPostLocation, 48.f))
		{
			EnterIdleGuard();
		}
		else
		{
			EnterMoveToSlot(SavedPostLocation, SavedPostFacingYaw, 0.f, false, false, true);
		}
		break;

	case EIFOrderType::CrewSiegeEngine:
		if (AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Order.TargetActor.Get()))
		{
			if (UIFSiegeCrewComponent* const Crew = Engine->GetSiegeCrewComponent())
			{
				Crew->AssignCrewUnit(Unit);
			}
		}
		break;

	case EIFOrderType::Stop:
		Unit->DetachFromSiegeCrew();
		bAttackMove = false;
		bResumeAttackMoveAfterCombat = false;
		FollowLeader.Reset();
		FinishAtCurrentPosition();
		break;

	default:
		break;
	}
}

void AIFUnitAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	AIFUnitCharacter* Unit = Cast<AIFUnitCharacter>(InPawn);
	if (!IsValid(Unit))
	{
		return;
	}
	ControlledUnit = Unit;
	FSMState = EIFUnitFSMState::IdleGuard;
	ReturnFSMState = EIFUnitFSMState::IdleGuard;
	SavedPostLocation = Unit->GetCrowdAgentLocation();
	SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
	GuardAcquireRadiusCm = 0.f;
	GuardLeashRadiusCm = 0.f;
	if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		Follower->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
		Follower->SetComponentTickEnabled(false);
	}
	OnEnterState(EIFUnitFSMState::IdleGuard);
}

void AIFUnitAIController::OnUnPossess()
{
	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	HandleUnitDied();
	ControlledUnit.Reset();
	Super::OnUnPossess();
}

void AIFUnitAIController::HandleUnitDied()
{
	TransitionToState(EIFUnitFSMState::Dead);
}

void AIFUnitAIController::TransitionToState(EIFUnitFSMState NextState)
{
	if (FSMState == EIFUnitFSMState::Dead && NextState != EIFUnitFSMState::Dead)
	{
		return;
	}
	if (bIsTransitioning)
	{
		QueuedFSMState = NextState;
		return;
	}

	bIsTransitioning = true;
	EIFUnitFSMState TargetState = NextState;
	while (true)
	{
		const EIFUnitFSMState PrevState = FSMState;
		if (PrevState != TargetState)
		{
			OnExitState(PrevState);
			FSMState = TargetState;
			OnEnterState(TargetState);
		}
		if (!QueuedFSMState.IsSet())
		{
			break;
		}
		TargetState = QueuedFSMState.GetValue();
		QueuedFSMState.Reset();
	}
	bIsTransitioning = false;
}

void AIFUnitAIController::OnExitState(EIFUnitFSMState State)
{
	StopAllTimers();
	StopTravel();

	switch (State)
	{
	case EIFUnitFSMState::EngageTarget:
		LeaveAttackPosition();
		SetCombatTarget(nullptr);
		bExplicitAttackOrder = false;
		break;

	case EIFUnitFSMState::MoveToSlot:
		ResetUnitSpeedToDefault();
		break;

	default:
		break;
	}
}

void AIFUnitAIController::OnEnterState(EIFUnitFSMState State)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* const Unit = GetUnit();

	switch (State)
	{
	case EIFUnitFSMState::IdleGuard:
		bExplicitAttackOrder = false;
		bReturningToPost = false;
		bAttackMove = false;
		bResumeAttackMoveAfterCombat = false;
		ReturnFSMState = EIFUnitFSMState::IdleGuard;
		ResetUnitSpeedToDefault();
		SetDesiredFacingYaw(SavedPostFacingYaw);
		StartScanTimer(GetIdleIntervalSeconds());
		break;

	case EIFUnitFSMState::MoveToSlot:
		ResetUnitSpeedToDefault();
		if (IsValid(Unit) && CohesiveSpeedToApply > 0.f)
		{
			Unit->SetCohesiveMarchSpeedOverride(CohesiveSpeedToApply);
		}
		RestoreMovementFacing();
		SetTravelGoal({ AssignedSlot, bReturningToPost ? Tuning.TravelAcceptance : Tuning.SlotAcceptance, bSlotIsProjected });
		if (bAttackMove && !bReturningToPost)
		{
			StartScanTimer(GetIdleIntervalSeconds());
		}
		break;

	case EIFUnitFSMState::FollowLeader:
		ReturnFSMState = EIFUnitFSMState::FollowLeader;
		bAttackMove = false;
		bResumeAttackMoveAfterCombat = false;
		ResetUnitSpeedToDefault();
		RestoreMovementFacing();
		if (const AActor* const Leader = FollowLeader.Get(); IsValid(Leader))
		{
			LastHeadingSampleLoc = Leader->GetActorLocation();
			SmoothedLeaderHeadingYaw = Leader->GetActorRotation().Yaw;
			LastIssuedFollowSlot = ComputeFollowWorldSlot(*Leader);
			SetTravelGoal({ LastIssuedFollowSlot, Tuning.TravelAcceptance, false });
		}
		StartScanTimer(Tuning.FollowInterval);
		break;

	case EIFUnitFSMState::EngageTarget:
		bExplicitAttackOrder = bPendingExplicitAttack;
		SetCombatTarget(PendingCombatTarget.Get());
		PendingCombatTarget.Reset();
		ResetUnitSpeedToDefault();
		RestoreMovementFacing();
		if (IsValid(Unit))
		{
			SetStaggeredTimer(CombatTimerHandle, this, &AIFUnitAIController::OnCombatTimer, GetCombatIntervalSeconds());
		}
		break;

	case EIFUnitFSMState::Dead:
		StopAllTimers();
		StopTravel();
		LeaveAttackPosition();
		SetCombatTarget(nullptr);
		FollowLeader.Reset();
		PendingCombatTarget.Reset();
		if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
		{
			Follower->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
		}
		break;
	}
}

void AIFUnitAIController::ExecuteMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride, bool bProjectedSlot)
{
	EnterMoveToSlot(Destination, FacingYaw, CohesiveSpeedOverride, bProjectedSlot, false, false);
}

void AIFUnitAIController::ExecuteFollowOrder(AActor* LeaderActor, const FVector& LocalOffset)
{
	EnterFollowLeader(LeaderActor, LocalOffset);
}

void AIFUnitAIController::ExecuteAttackTargetOrder(AActor* TargetActor)
{
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), TargetActor))
	{
		return;
	}
	EngagementAnchor = TargetActor->GetActorLocation();
	if (FSMState == EIFUnitFSMState::EngageTarget && bExplicitAttackOrder && CurrentTarget.Get() == TargetActor)
	{
		return;
	}
	FollowLeader.Reset();
	bResumeAttackMoveAfterCombat = false;
	ReturnFSMState = EIFUnitFSMState::IdleGuard;
	EnterEngageTarget(TargetActor, true);
}

void AIFUnitAIController::NotifyDamagedBy(AActor* InstigatorActor)
{
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), InstigatorActor))
	{
		return;
	}
	const double Dist2D = FVector::Dist2D(Unit->GetActorLocation(), InstigatorActor->GetActorLocation());
	bool bHasOwnCommander = false;
	if (UWorld* const World = GetWorld())
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			if (AIFCommanderAIController* const CommanderController = Registry->FindCommanderControllerForTeam(GetGenericTeamId()))
			{
				bHasOwnCommander = true;
				CommanderController->NotifyFriendlyUnitUnderRangedFire(Unit, InstigatorActor);
			}
		}
	}
	// Artillery only fires opportunistically from its post. Damage never starts its own movement order.
	if (Unit->IsSiegeUnit() || (FSMState == EIFUnitFSMState::MoveToSlot && !bReturningToPost && !bAttackMove))
	{
		return;
	}
	const bool bAtPost = (FSMState == EIFUnitFSMState::IdleGuard) || (FSMState == EIFUnitFSMState::MoveToSlot && bReturningToPost);
	if (bHasOwnCommander && (!bAtPost || Dist2D > 500.0))
	{
		return;
	}
	if (FSMState == EIFUnitFSMState::EngageTarget)
	{
		if (!bExplicitAttackOrder && Cast<AIFStructure>(CurrentTarget.Get()) && Cast<AIFBaseCharacter>(InstigatorActor) && Dist2D <= 550.0)
		{
			EnterEngageTarget(InstigatorActor, false);
		}
		return;
	}
	if ((bAtPost || FSMState == EIFUnitFSMState::FollowLeader || bAttackMove)
		&& (Unit->IsRangedUnit() ? Unit->IsTargetWithinAttackRange(InstigatorActor) : Dist2D <= 750.0))
	{
		bResumeAttackMoveAfterCombat = bAttackMove;
		ReturnFSMState = bAtPost ? EIFUnitFSMState::IdleGuard : (FSMState == EIFUnitFSMState::FollowLeader ? EIFUnitFSMState::FollowLeader : EIFUnitFSMState::MoveToSlot);
		EngagementAnchor = bAtPost ? SavedPostLocation : Unit->GetActorLocation();
		EnterEngageTarget(InstigatorActor, false);
	}
}

void AIFUnitAIController::NotifyFriendlyBlocked(AIFBaseCharacter* Traveller)
{
	AIFUnitCharacter* Unit = GetUnit();
	if (FSMState == EIFUnitFSMState::IdleGuard && !bYieldingToAlly && IsValid(Unit) && IsValid(Traveller)
		&& GetWorld()->GetTimeSeconds() >= CanYieldAfter)
	{
		PendingYieldTo = Traveller;
	}
}

void AIFUnitAIController::SuspendForSiegeCrew()
{
	bAttackMove = false;
	bResumeAttackMoveAfterCombat = false;
	FollowLeader.Reset();
	if (FSMState != EIFUnitFSMState::IdleGuard)
	{
		TransitionToState(EIFUnitFSMState::IdleGuard);
	}
	else
	{
		StopAllTimers();
		StopTravel();
		LeaveAttackPosition();
		SetCombatTarget(nullptr);
		bExplicitAttackOrder = false;
	}
}

void AIFUnitAIController::ResumeFromSiegeCrew()
{
	if (const AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit) && Unit->IsAlive())
	{
		EnterIdleGuard();
	}
}

void AIFUnitAIController::EnterIdleGuard()
{
	if (FSMState == EIFUnitFSMState::IdleGuard)
	{
		OnExitState(EIFUnitFSMState::IdleGuard);
		OnEnterState(EIFUnitFSMState::IdleGuard);
	}
	else
	{
		TransitionToState(EIFUnitFSMState::IdleGuard);
	}
}

void AIFUnitAIController::EnterMoveToSlot(
	const FVector& Destination,
	float FacingYaw,
	float CohesiveSpeedOverride,
	bool bProjectedSlot,
	bool bIsAttackMove,
	bool bIsReturning)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}
	if (FSMState == EIFUnitFSMState::MoveToSlot
		&& bAttackMove == bIsAttackMove
		&& bReturningToPost == bIsReturning
		&& FVector::Dist2D(AssignedSlot, Destination) <= 60.f)
	{
		AssignedSlot = Destination;
		TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
		return;
	}
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	CohesiveSpeedToApply = CohesiveSpeedOverride;
	bSlotIsProjected = bProjectedSlot;
	bReturningToPost = bIsReturning;
	bAttackMove = bIsAttackMove;
	bResumeAttackMoveAfterCombat = false;
	ReturnFSMState = EIFUnitFSMState::IdleGuard;

	if (FSMState == EIFUnitFSMState::MoveToSlot)
	{
		OnExitState(EIFUnitFSMState::MoveToSlot);
		OnEnterState(EIFUnitFSMState::MoveToSlot);
	}
	else
	{
		TransitionToState(EIFUnitFSMState::MoveToSlot);
	}
}

void AIFUnitAIController::EnterFollowLeader(AActor* LeaderActor, const FVector& LocalOffset)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || !IsValid(LeaderActor))
	{
		return;
	}
	if (FSMState == EIFUnitFSMState::FollowLeader
		&& FollowLeader.Get() == LeaderActor
		&& FollowLocalOffset.Equals(LocalOffset, 15.f))
	{
		return;
	}
	FollowLeader = LeaderActor;
	FollowLocalOffset = LocalOffset;
	bExplicitAttackOrder = false;

	if (FSMState == EIFUnitFSMState::FollowLeader)
	{
		OnExitState(EIFUnitFSMState::FollowLeader);
		OnEnterState(EIFUnitFSMState::FollowLeader);
	}
	else
	{
		TransitionToState(EIFUnitFSMState::FollowLeader);
	}
}

void AIFUnitAIController::EnterEngageTarget(AActor* Target, bool bIsExplicitAttack)
{
	PendingCombatTarget = Target;
	bPendingExplicitAttack = bIsExplicitAttack;

	if (FSMState == EIFUnitFSMState::EngageTarget)
	{
		LeaveAttackPosition();
		bExplicitAttackOrder = bIsExplicitAttack;
		SetCombatTarget(Target);
		PendingCombatTarget.Reset();
		StopAllTimers();
		StopTravel();
		if (IsValid(GetUnit()))
		{
			SetStaggeredTimer(CombatTimerHandle, this, &AIFUnitAIController::OnCombatTimer, GetCombatIntervalSeconds());
		}
	}
	else
	{
		TransitionToState(EIFUnitFSMState::EngageTarget);
	}
}

void AIFUnitAIController::SetCombatTarget(AActor* Target)
{
	if (CurrentTarget == TWeakObjectPtr<AActor>(Target))
	{
		return;
	}
	if (UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem())
	{
		Navigation->ReleaseMeleeApproach(GetUnit(), CurrentTarget);
	}
	CurrentTarget = Target;
	LastApproachTargetLocation.Reset();
	if (Target)
	{
		LastKnownTargetLocation = Target->GetActorLocation();
	}
}

void AIFUnitAIController::ResumePostCombatState()
{
	if (bResumeAttackMoveAfterCombat)
	{
		EnterMoveToSlot(AssignedSlot, TargetFacingYaw, CohesiveSpeedToApply, bSlotIsProjected, true, false);
		return;
	}
	if (AActor* Leader = FollowLeader.Get(); ReturnFSMState == EIFUnitFSMState::FollowLeader && IsValid(Leader))
	{
		EnterFollowLeader(Leader, FollowLocalOffset);
		return;
	}
	if (!IsAtDestination(SavedPostLocation, 48.f))
	{
		EnterMoveToSlot(SavedPostLocation, SavedPostFacingYaw, 0.f, false, false, true);
		return;
	}
	EnterIdleGuard();
}

void AIFUnitAIController::FinishAtCurrentPosition()
{
	if (const AIFUnitCharacter* Unit = GetUnit())
	{
		SavedPostLocation = Unit->GetCrowdAgentLocation();
		SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
		EnterIdleGuard();
	}
}

void AIFUnitAIController::StartScanTimer(float IntervalSeconds)
{
	if (IsValid(GetUnit()))
	{
		SetStaggeredTimer(ScanTimerHandle, this, &AIFUnitAIController::OnScanTimer, IntervalSeconds);
	}
}

void AIFUnitAIController::StopAllTimers()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScanTimerHandle);
		World->GetTimerManager().ClearTimer(CombatTimerHandle);
		World->GetTimerManager().ClearTimer(TravelTimerHandle);
	}
}

void AIFUnitAIController::SetTravelGoal(const FTravelGoal& Goal)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	TravelGoal = Goal;
	bWaitingForNav = false;
	bRetryBlockedPath = false;
	bRetriedBlockedPath = false;
	if (UWorld* const World = GetWorld(); IsValid(World) && !World->GetTimerManager().IsTimerActive(TravelTimerHandle))
	{
		SetStaggeredTimer(TravelTimerHandle, this, &AIFUnitAIController::OnTravelTimer, Tuning.TravelInterval);
	}
	SubmitPath(Goal);
}

void AIFUnitAIController::SubmitPath(const FTravelGoal& Goal, bool bYieldPath)
{
	CancelPendingPath();
	RequestedNavRevision = GetCurrentNavigationRevision();
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FVector Destination = Goal.Location;
	FNavLocation Projected;
	const bool bProjected = Goal.bProjected || (IsValid(Nav) && Nav->ProjectPointToNavigation(
		Destination, Projected, FVector(100.0, 100.0, 115.0), &GetNavAgentPropertiesRef()));
	if (!Goal.bProjected && bProjected)
	{
		Destination = Projected.Location;
	}
	if (IsAtDestination(Destination, Goal.AcceptanceRadius))
	{
		StopPath();
		FinishTravel(true, bYieldPath, false, RequestedNavRevision);
		return;
	}

	FAIMoveRequest Request(Destination);
	if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent());
		Follower && Follower->GetStatus() == EPathFollowingStatus::Idle)
	{
		const UCrowdManager* Manager = UCrowdManager::GetCurrent(GetWorld());
		Follower->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
		if (!Manager || !Manager->IsAgentValid(Follower))
		{
			Follower->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
		}
	}
	Request.SetUsePathfinding(true);
	Request.SetAllowPartialPath(!bYieldPath);
	Request.SetRequireNavigableEndLocation(bProjected);
	Request.SetAcceptanceRadius(Goal.AcceptanceRadius);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetReachTestIncludesGoalRadius(false);
	Request.SetCanStrafe(false);
	Request.SetNavigationFilter(UIFNavFilter_Infantry::StaticClass());
	FPathFindingQuery Query;
	if (IsValid(Nav) && BuildPathfindingQuery(Request, Query))
	{
		PendingMoveRequest = Request;
		bPendingYieldPath = bYieldPath;
		PendingPathQueryId = Nav->FindPathAsync(GetNavAgentPropertiesRef(), Query,
			FNavPathQueryDelegate::CreateUObject(this, &AIFUnitAIController::OnPathReady));
		if (PendingPathQueryId != INVALID_NAVQUERYID)
		{
			return;
		}
	}
	StopPath();
	FinishTravel(false, bYieldPath, false, RequestedNavRevision);
}

void AIFUnitAIController::OnPathReady(uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path)
{
	if (QueryId != PendingPathQueryId)
	{
		return;
	}
	if (UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem())
	{
		Navigation->QueuePathResult(this, QueryId, Result, MoveTemp(Path));
	}
	else
	{
		ApplyPathResult(QueryId, Result, MoveTemp(Path));
	}
}

void AIFUnitAIController::ApplyPathResult(uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path)
{
	if (QueryId != PendingPathQueryId || FSMState == EIFUnitFSMState::Dead)
	{
		return;
	}
	PendingPathQueryId = INVALID_NAVQUERYID;
	if (!Path.IsValid() || !Path->IsValid() || (Result != ENavigationQueryResult::Success && !Path->IsPartial())
		|| (bPendingYieldPath && Path->IsPartial()))
	{
		StopPath();
		FinishTravel(false, bPendingYieldPath, false, RequestedNavRevision);
		return;
	}

	Path->EnableRecalculationOnInvalidation(false);
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	ActivePathStartLocation = IsValid(GetUnit()) ? GetUnit()->GetCrowdAgentLocation() : FVector::ZeroVector;
	ActiveGoalLocation = PendingMoveRequest.GetGoalLocation();
	ActiveAcceptance = PendingMoveRequest.GetAcceptanceRadius();
	bActiveYieldPath = bPendingYieldPath;
	bActivePartialPath = Path->IsPartial();
	ActiveNavRevision = RequestedNavRevision;
	if (!bActiveYieldPath)
	{
		GateCrossings.Reset();
		NextGateIndex = 0;
		if (const UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem())
		{
			Navigation->FindGateCrossings(*Path, GateCrossings);
		}
		if (GateCrossings.IsEmpty() || GateCrossings[0].Gate != ClaimedGate)
		{
			ReleaseGateClaim();
		}
	}
	GetPathFollowingComponent()->SetComponentTickEnabled(true);
	ActiveMoveRequestId = RequestMove(PendingMoveRequest, Path);
	if (!ActiveMoveRequestId.IsValid())
	{
		StopPath();
		FinishTravel(false, bActiveYieldPath, false, ActiveNavRevision);
	}
	else if (!bActiveYieldPath)
	{
		UpdateGateTraffic();
	}
}

void AIFUnitAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	if (!ActiveMoveRequestId.IsValid() || RequestID != ActiveMoveRequestId)
	{
		return;
	}
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	GetPathFollowingComponent()->SetComponentTickEnabled(false);
	if (PendingPathQueryId == INVALID_NAVQUERYID)
	{
		if (Result.IsSuccess() && bActivePartialPath && !bActiveYieldPath && TravelGoal.IsSet())
		{
			if (const AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit))
			{
				const float StartDist = FVector::Dist2D(ActivePathStartLocation, ActiveGoalLocation);
				const float EndDist = FVector::Dist2D(Unit->GetCrowdAgentLocation(), ActiveGoalLocation);
				if ((StartDist - EndDist) > 100.f)
				{
					SubmitPath(TravelGoal.GetValue());
					return;
				}
			}
		}

		const bool bArrived = Result.IsSuccess() && !bActivePartialPath && IsAtDestination(ActiveGoalLocation, ActiveAcceptance + 2.f);
		const bool bInvalidatedOrOffPath =
			(Result.Code == EPathFollowingResult::Aborted && Result.HasFlag(FPathFollowingResultFlags::InvalidPath))
			|| Result.Code == EPathFollowingResult::OffPath;
		if (bInvalidatedOrOffPath && !bActiveYieldPath)
		{
			if (const AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit)
				&& FVector::Dist2D(ActivePathStartLocation, Unit->GetCrowdAgentLocation()) > 100.f)
			{
				bRetriedBlockedPath = false;
			}
		}
		const bool bBlocked = Result.Code == EPathFollowingResult::Blocked
			|| bInvalidatedOrOffPath
			|| (Result.IsSuccess() && !bActivePartialPath && !bArrived);
		FinishTravel(bArrived, bActiveYieldPath, bBlocked, ActiveNavRevision);
	}
}

void AIFUnitAIController::CancelPendingPath()
{
	if (PendingPathQueryId != INVALID_NAVQUERYID)
	{
		if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
		{
			Nav->AbortAsyncFindPathRequest(PendingPathQueryId);
		}
		PendingPathQueryId = INVALID_NAVQUERYID;
	}
}

void AIFUnitAIController::StopPath()
{
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	StopMovement();
	if (UPathFollowingComponent* Follower = GetPathFollowingComponent())
	{
		Follower->SetComponentTickEnabled(false);
	}
}

void AIFUnitAIController::StopTravel()
{
	CancelPendingPath();
	StopPath();
	ReleaseGateClaim();
	GateCrossings.Reset();
	NextGateIndex = 0;
	TravelGoal.Reset();
	bWaitingForNav = false;
	bWaitingForGateTraffic = false;
	bYieldingToAlly = false;
	PendingYieldTo.Reset();
	YieldingTo.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TravelTimerHandle);
	}
}

void AIFUnitAIController::FinishTravel(bool bArrived, bool bYieldPath, bool bBlocked, uint32 PathRevision)
{
	if (bYieldPath)
	{
		return;
	}
	ReleaseGateClaim();
	GateCrossings.Reset();
	NextGateIndex = 0;
	if (bArrived)
	{
		TravelGoal.Reset();
		bWaitingForNav = false;
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(TravelTimerHandle);
		}
		if (FSMState == EIFUnitFSMState::MoveToSlot)
		{
			SavedPostLocation = GetUnit()->GetCrowdAgentLocation();
			SavedPostFacingYaw = bReturningToPost ? SavedPostFacingYaw : TargetFacingYaw;
			EnterIdleGuard();
		}
		else if (FSMState == EIFUnitFSMState::EngageTarget)
		{
			AIFUnitCharacter* const Unit = GetUnit();
			AActor* const Target = CurrentTarget.Get();
			if (IsValid(Unit) && UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target)
				&& Unit->IsTargetWithinAttackRange(Target, bAtAttackPosition)
				&& (!Unit->IsRangedUnit() || Unit->HasLineOfSightToTarget(Target)))
			{
				AttackFromPosition(*Unit, *Target);
			}
		}
		return;
	}
	if (TravelGoal.IsSet())
	{
		const double Now = GetWorld()->GetTimeSeconds();
		FailedNavRevision = PathRevision;
		bRetryBlockedPath = bBlocked && !bRetriedBlockedPath;
		bWaitingForNav = true;
		RetryAfter = Now + 0.27;
		GiveUpAfter = Now + 3.0;
	}
}

void AIFUnitAIController::OnTravelTimer()
{
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		StopTravel();
		return;
	}
	if (bYieldingToAlly)
	{
		const AIFBaseCharacter* Traveller = YieldingTo.Get();
		if (IsValid(Traveller) && Traveller->IsAlive()
			&& FVector::DistSquared2D(Traveller->GetActorLocation(), SavedPostLocation) < FMath::Square(175.0))
		{
			return;
		}
		StopTravel();
		ResumePostCombatState();
		return;
	}
	UpdateGateTraffic();

	// Mid-path repath when Dynamic Recast NavMesh revision advances (e.g. wall breach or siege ramp ready).
	if (TravelGoal.IsSet() && !bWaitingForGateTraffic && PendingPathQueryId == INVALID_NAVQUERYID
		&& ActiveMoveRequestId.IsValid() && HasNavigationRevisionChanged())
	{
		SyncNavigationRevision();
		SubmitPath(TravelGoal.GetValue());
		return;
	}

	if (!bWaitingForNav || !TravelGoal.IsSet() || bWaitingForGateTraffic)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= RetryAfter && (bRetryBlockedPath || FailedNavRevision != GetCurrentNavigationRevision()))
	{
		bWaitingForNav = false;
		bRetriedBlockedPath |= bRetryBlockedPath;
		bRetryBlockedPath = false;
		SubmitPath(TravelGoal.GetValue());
		return;
	}
	const UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem();
	if (Now < GiveUpAfter || (IsValid(Navigation) && Navigation->IsWaitingNearClosedGate(Unit->GetCrowdAgentLocation(), TravelGoal->Location)))
	{
		return;
	}
	StopTravel();
	if (FSMState == EIFUnitFSMState::MoveToSlot)
	{
		SavedPostLocation = Unit->GetCrowdAgentLocation();
		SavedPostFacingYaw = bReturningToPost ? SavedPostFacingYaw : TargetFacingYaw;
		EnterIdleGuard();
	}
	else if (FSMState == EIFUnitFSMState::EngageTarget && !Unit->IsSiegeUnit())
	{
		IgnoredStalledTarget = CurrentTarget;
		IgnoreTargetUntil = Now + 4.0;
		if (bExplicitAttackOrder)
		{
			FinishAtCurrentPosition();
		}
		else
		{
			ResumePostCombatState();
		}
	}
}

void AIFUnitAIController::UpdateGateTraffic()
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Navigation) || !TravelGoal.IsSet() || !GateCrossings.IsValidIndex(NextGateIndex))
	{
		return;
	}
	const FIFGateCrossing& Crossing = GateCrossings[NextGateIndex];
	AIFGateDoor* Gate = Crossing.Gate.Get();
	const UBoxComponent* Box = IsValid(Gate) && Gate->IsStructureAlive() ? Gate->GetDoorwayBox() : nullptr;
	if (!IsValid(Box))
	{
		ReleaseGateClaim();
		++NextGateIndex;
		if (bWaitingForGateTraffic)
		{
			bWaitingForGateTraffic = false;
			SubmitPath(TravelGoal.GetValue());
		}
		return;
	}
	const FVector LocalFeet = Box->GetComponentTransform().InverseTransformPositionNoScale(Unit->GetCrowdAgentLocation());
	const FVector Extent = Box->GetScaledBoxExtent();
	const double Forward = LocalFeet.Y * Crossing.Direction;
	const double ExitDistance = Extent.Y + Unit->GetSimpleCollisionRadius() + 45.0;
	if (Forward > ExitDistance)
	{
		ReleaseGateClaim();
		++NextGateIndex;
		return;
	}
	if (!bWaitingForGateTraffic && (Forward < -Tuning.GateApproachDistance || FMath::Abs(LocalFeet.X) > Extent.X + Tuning.GateApproachDistance
		|| LocalFeet.Z > Extent.Z))
	{
		return;
	}
	ClaimedGate = Gate;
	if (Navigation->RequestGatePassage(Gate, Unit, Crossing.Direction))
	{
		if (bWaitingForGateTraffic)
		{
			bWaitingForGateTraffic = false;
			SubmitPath(TravelGoal.GetValue());
		}
	}
	else if (!bWaitingForGateTraffic && Forward < -Extent.Y)
	{
		bWaitingForGateTraffic = true;
		CancelPendingPath();
		StopPath();
		FVector Pocket;
		if (Navigation->FindGateWaitingPosition(*Unit, Crossing, Pocket))
		{
			SubmitPath({ Pocket, Tuning.TravelAcceptance, true }, true);
		}
	}
}

void AIFUnitAIController::ReleaseGateClaim()
{
	if (UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem(); Navigation && ClaimedGate.IsValid())
	{
		Navigation->ReleaseGatePassage(ClaimedGate.Get(), GetUnit());
	}
	ClaimedGate.Reset();
}

bool AIFUnitAIController::TryYieldTo(AIFBaseCharacter& Traveller)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	const UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem();
	if (!IsValid(Navigation) || !Traveller.IsAlive())
	{
		return false;
	}
	const double ContactDistance = Unit->GetSimpleCollisionRadius() + Traveller.GetSimpleCollisionRadius() + 24.0;
	const FVector Offset = Unit->GetActorLocation() - Traveller.GetActorLocation();
	if (Offset.SizeSquared2D() > FMath::Square(ContactDistance))
	{
		return false;
	}
	const FVector Direction = Offset.GetSafeNormal2D();
	FVector Pocket;
	CanYieldAfter = GetWorld()->GetTimeSeconds() + 0.6;
	if (Direction.IsNearlyZero() || !Navigation->FindYieldPosition(*Unit, Direction, ContactDistance + 26.f, Pocket))
	{
		return false;
	}
	bYieldingToAlly = true;
	YieldingTo = &Traveller;
	RestoreMovementFacing();
	SetStaggeredTimer(TravelTimerHandle, this, &AIFUnitAIController::OnTravelTimer, Tuning.TravelInterval);
	SubmitPath({ Pocket, Tuning.TravelAcceptance, true }, true);
	return true;
}

bool AIFUnitAIController::IsAtDestination(const FVector& Destination, float AcceptanceRadius) const
{
	const AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit))
	{
		return false;
	}
	const FVector Delta = Unit->GetCrowdAgentLocation() - Destination;
	return Delta.SizeSquared2D() <= FMath::Square(AcceptanceRadius) && FMath::Abs(Delta.Z) <= 50.0;
}

void AIFUnitAIController::OnScanTimer()
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		StopAllTimers();
		return;
	}
	const UIFCombatantRegistrySubsystem* Registry = GetWorld()->GetSubsystem<UIFCombatantRegistrySubsystem>();

	if (FSMState == EIFUnitFSMState::FollowLeader)
	{
		const AActor* Leader = FollowLeader.Get();
		if (!IsValid(Leader))
		{
			FinishAtCurrentPosition();
			return;
		}
		AActor* Hostile = nullptr;
		if (IsValid(Registry))
		{
			if (Unit->IsSiegeUnit())
			{
				Registry->FindNearestHostileForRole(Unit->GetActorLocation(), Unit->GetBaseAttackRange(), Unit->GetMinAttackRange(),
					GetGenericTeamId(), Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, false, false, Unit, true);
			}
			else if (Unit->IsRangedUnit())
			{
				if (!Registry->FindNearestHostileForRole(Unit->GetActorLocation(), Unit->GetBaseAttackRange(), Unit->GetMinAttackRange(),
					GetGenericTeamId(), Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, false, true, Unit, true))
				{
					if (!Registry->FindNearestHostileForRole(Leader->GetActorLocation(), Unit->GetBaseAttackRange(), Unit->GetMinAttackRange(),
						GetGenericTeamId(), Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, false, true, Unit, true))
					{
						Registry->FindNearestHostileBounded(Unit->GetActorLocation(), Tuning.FollowDefendRadius, GetGenericTeamId(),
							Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, true, Unit);
					}
				}
			}
			else if (!Registry->FindNearestHostileBounded(Unit->GetActorLocation(), Tuning.FollowDefendRadius, GetGenericTeamId(),
				Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, true, Unit))
			{
				Registry->FindNearestHostileBounded(Leader->GetActorLocation(), Tuning.FollowDefendRadius, GetGenericTeamId(),
					Hostile, Leader->GetActorLocation(), Tuning.FollowLeashRadius, true, Unit);
			}
		}
		if (IsValid(Hostile) && !bWaitingForGateTraffic && !ClaimedGate.IsValid())
		{
			EngagementAnchor = Leader->GetActorLocation();
			ReturnFSMState = EIFUnitFSMState::FollowLeader;
			EnterEngageTarget(Hostile, false);
			return;
		}
		UpdateFollowHeading(Leader);
		const FVector DesiredSlot = ComputeFollowWorldSlot(*Leader);
		const double Lag = FVector::Dist2D(Unit->GetActorLocation(), DesiredSlot);
		const double Catchup = FMath::GetMappedRangeValueClamped(FVector2D(250.0, 600.0), FVector2D(0.0, 1.0), Lag);
		Unit->SetDesiredMoveSpeed(FMath::Lerp(Unit->GetDefaultMoveSpeed(), Unit->GetFollowCatchupMaxSpeed(), Catchup));
		if (!bWaitingForGateTraffic && !ClaimedGate.IsValid()
			&& FVector::DistSquared2D(DesiredSlot, LastIssuedFollowSlot) > FMath::Square(Tuning.FollowRepathDistance))
		{
			LastIssuedFollowSlot = DesiredSlot;
			RestoreMovementFacing();
			SetTravelGoal({ DesiredSlot, Tuning.TravelAcceptance, false });
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle && Lag < 65.0)
		{
			SetDesiredFacingYaw(SmoothedLeaderHeadingYaw);
		}
		DrawUnitDebugText();
		return;
	}

	// AttackMove scan while marching to AssignedSlot.
	if (FSMState == EIFUnitFSMState::MoveToSlot && bAttackMove && !bReturningToPost && !bWaitingForGateTraffic && !ClaimedGate.IsValid())
	{
		const bool bRanged = Unit->IsRangedUnit();
		const float AcquireRadius = bRanged ? Unit->GetBaseAttackRange() : Tuning.SelfDefenseRadius;
		AActor* Hostile = nullptr;
		if (IsValid(Registry) && Registry->FindNearestHostileForRole(Unit->GetActorLocation(),
			AcquireRadius, Unit->GetMinAttackRange(), GetGenericTeamId(),
			Hostile, Unit->GetActorLocation(), AcquireRadius + 150.f, false, !bRanged, Unit, bRanged)
			&& (Hostile != IgnoredStalledTarget.Get() || GetWorld()->GetTimeSeconds() >= IgnoreTargetUntil))
		{
			bResumeAttackMoveAfterCombat = true;
			EngagementAnchor = Unit->GetActorLocation();
			EnterEngageTarget(Hostile, false);
			return;
		}
		DrawUnitDebugText();
		return;
	}

	if (FSMState != EIFUnitFSMState::IdleGuard || bYieldingToAlly)
	{
		return;
	}
	AIFBaseCharacter* Traveller = PendingYieldTo.Get();
	PendingYieldTo.Reset();
	if (IsValid(Traveller) && TryYieldTo(*Traveller))
	{
		return;
	}
	const bool bRanged = Unit->IsRangedUnit();
	const float BaseAcquire = bRanged ? Unit->GetBaseAttackRange() : Tuning.SelfDefenseRadius;
	const float AcquireRadius = (GuardAcquireRadiusCm > 0.f) ? FMath::Max(BaseAcquire, GuardAcquireRadiusCm) : BaseAcquire;
	const float MaxAnchorDist = (GuardLeashRadiusCm > 0.f) ? GuardLeashRadiusCm : TNumericLimits<float>::Max();
	AActor* Hostile = nullptr;
	if (IsValid(Registry) && Registry->FindNearestHostileForRole(Unit->GetActorLocation(),
		AcquireRadius, Unit->GetMinAttackRange(), GetGenericTeamId(),
		Hostile, SavedPostLocation, MaxAnchorDist, false, !bRanged, Unit, bRanged)
		&& (Hostile != IgnoredStalledTarget.Get() || GetWorld()->GetTimeSeconds() >= IgnoreTargetUntil))
	{
		EngagementAnchor = SavedPostLocation;
		EnterEngageTarget(Hostile, false);
	}
	DrawUnitDebugText();
}

void AIFUnitAIController::OnCombatTimer()
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || FSMState != EIFUnitFSMState::EngageTarget)
	{
		StopAllTimers();
		return;
	}
	const UIFCombatantRegistrySubsystem* Registry = GetWorld()->GetSubsystem<UIFCombatantRegistrySubsystem>();
	AActor* Target = CurrentTarget.Get();
	if (Unit->IsSiegeUnit())
	{
		UpdateSiegeEngagement(*Unit, Registry, Target);
		DrawUnitDebugText();
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target))
	{
		LeaveAttackPosition();
		AActor* Next = nullptr;
		bool bFound = false;
		if (bExplicitAttackOrder && IsValid(Registry))
		{
			if (Unit->IsRangedUnit())
			{
				bFound = Registry->FindNearestHostileForRole(LastKnownTargetLocation, Tuning.LocalReacquireRadius, Unit->GetMinAttackRange(), GetGenericTeamId(), Next,
					EngagementAnchor, Tuning.ExplicitAttackLeash, false, true, Unit, true)
					|| Registry->FindNearestHostileForRole(Unit->GetActorLocation(), Tuning.LocalReacquireRadius, Unit->GetMinAttackRange(), GetGenericTeamId(), Next,
						EngagementAnchor, Tuning.ExplicitAttackLeash, false, true, Unit, true);
			}
			else
			{
				bFound = Registry->FindNearestHostileBounded(LastKnownTargetLocation, Tuning.LocalReacquireRadius, GetGenericTeamId(), Next,
					EngagementAnchor, Tuning.ExplicitAttackLeash, true, Unit)
					|| Registry->FindNearestHostileBounded(Unit->GetActorLocation(), Tuning.LocalReacquireRadius, GetGenericTeamId(), Next,
						EngagementAnchor, Tuning.ExplicitAttackLeash, true, Unit);
			}
		}
		if (!bFound)
		{
			if (bExplicitAttackOrder)
			{
				FinishAtCurrentPosition();
			}
			else
			{
				ResumePostCombatState();
			}
			return;
		}
		LeaveAttackPosition();
		SetCombatTarget(Next);
		Target = Next;
	}
	if (!bExplicitAttackOrder)
	{
		const AActor* Leader = FollowLeader.Get();
		const bool bFollowing = ReturnFSMState == EIFUnitFSMState::FollowLeader;
		const float GuardLeash = (GuardLeashRadiusCm > 0.f) ? GuardLeashRadiusCm
			: FMath::Max(Tuning.SelfDefenseRadius + 250.f, Unit->IsRangedUnit() ? Unit->GetBaseAttackRange() + 180.f : 0.f);
		const double Leash = bFollowing ? Tuning.FollowLeashRadius + 150.f
			: (bResumeAttackMoveAfterCombat ? FMath::Max(GuardLeash, Tuning.ExplicitAttackLeash) : GuardLeash);
		const FVector DefenseAnchor = bFollowing && IsValid(Leader) ? Leader->GetActorLocation()
			: (bResumeAttackMoveAfterCombat ? EngagementAnchor : SavedPostLocation);
		if ((bFollowing && !IsValid(Leader)) || FVector::DistSquared2D(Unit->GetActorLocation(), DefenseAnchor) > FMath::Square(Leash))
		{
			ResumePostCombatState();
			return;
		}
		AActor* Threat = nullptr;
		const AIFStructure* Structure = Cast<AIFStructure>(Target);
		if (IsValid(Registry) && Structure)
		{
			const EIFStructureType Type = Structure->GetStructureType();
			const bool bBarrier = Type == EIFStructureType::WallSegment || Type == EIFStructureType::WallCorner || Type == EIFStructureType::Gate;
			if (Registry->FindNearestHostile(Unit->GetActorLocation(), bBarrier ? 520.f : 360.f, GetGenericTeamId(), Threat, true, Unit))
			{
				const AIFStructure* ThreatStructure = Cast<AIFStructure>(Threat);
				if (!Cast<AIFBaseCharacter>(Threat) && !(ThreatStructure && (ThreatStructure->GetStructureType() == EIFStructureType::GuardTower
					|| (bBarrier && (ThreatStructure->IsKeep() || ThreatStructure->IsBarracks()
						|| ThreatStructure->GetStructureType() == EIFStructureType::GoldMine || ThreatStructure->GetStructureType() == EIFStructureType::PowerExtractor)))))
				{
					Threat = nullptr;
				}
			}
		}
		else if (IsValid(Registry) && !bAtAttackPosition && Cast<AIFBaseCharacter>(Target)
			&& FVector::DistSquared2D(Unit->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(240.0))
		{
			Registry->FindNearestHostile(Unit->GetActorLocation(), 135.f, GetGenericTeamId(), Threat, false, Unit);
			if (!Cast<AIFBaseCharacter>(Threat))
			{
				Threat = nullptr;
			}
		}
		if (IsValid(Threat) && Threat != Target)
		{
			LeaveAttackPosition();
			SetCombatTarget(Threat);
			Target = Threat;
		}
	}
	LastKnownTargetLocation = Target->GetActorLocation();
	const bool bInAttackRange = Unit->IsTargetWithinAttackRange(Target, bAtAttackPosition);
	const bool bHasLineOfSight = !Unit->IsRangedUnit() || Unit->HasLineOfSightToTarget(Target);
	if (bInAttackRange && bHasLineOfSight)
	{
		AttackFromPosition(*Unit, *Target);
	}
	else if (Unit->IsRangedUnit() && bInAttackRange && !bHasLineOfSight)
	{
		LeaveAttackPosition();
		IssueApproachMove(*Target, *Unit);
	}
	else if (Unit->IsRangedUnit() && !bExplicitAttackOrder && ReturnFSMState == EIFUnitFSMState::IdleGuard && !bResumeAttackMoveAfterCombat)
	{
		ResumePostCombatState();
	}
	else
	{
		LeaveAttackPosition();
		IssueApproachMove(*Target, *Unit);
	}
	DrawUnitDebugText(GetNameSafe(Target));
}

void AIFUnitAIController::UpdateSiegeEngagement(AIFUnitCharacter& Unit, const UIFCombatantRegistrySubsystem* Registry, AActor* OrderedTarget)
{
	const FIFUnitAITuningConfig& Tuning = Unit.GetAITuningConfig();
	const bool bHasTarget = UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), OrderedTarget);
	if (bHasTarget && Unit.IsTargetWithinAttackRange(OrderedTarget))
	{
		AttackFromPosition(Unit, *OrderedTarget);
		return;
	}
	if (bHasTarget && bExplicitAttackOrder && Unit.GetHorizontalDistanceToTarget(OrderedTarget) > Unit.GetBaseAttackRange())
	{
		LeaveAttackPosition();
		IssueApproachMove(*OrderedTarget, Unit);
		return;
	}

	if (TravelGoal.IsSet())
	{
		StopTravel();
		LastApproachTargetLocation.Reset();
	}
	AActor* Other = nullptr;
	const AActor* Leader = ReturnFSMState == EIFUnitFSMState::FollowLeader ? FollowLeader.Get() : nullptr;
	if (IsValid(Registry) && Registry->FindNearestHostileForRole(Unit.GetActorLocation(), Unit.GetBaseAttackRange(),
		Unit.GetMinAttackRange(), GetGenericTeamId(), Other, Leader ? Leader->GetActorLocation() : Unit.GetActorLocation(),
		Leader ? Tuning.FollowLeashRadius : TNumericLimits<float>::Max(), false, false, &Unit, true))
	{
		if (!bExplicitAttackOrder)
		{
			SetCombatTarget(Other);
		}
		AttackFromPosition(Unit, *Other);
		return;
	}
	LeaveAttackPosition();
	if (IsValid(Leader))
	{
		ResumePostCombatState();
	}
	else if (!bExplicitAttackOrder || !bHasTarget)
	{
		FinishAtCurrentPosition();
	}
}

void AIFUnitAIController::AttackFromPosition(AIFUnitCharacter& Unit, AActor& Target)
{
	if (!bAtAttackPosition)
	{
		StopTravel();
		LastApproachTargetLocation.Reset();
		bAtAttackPosition = true;
		Unit.SetPlantedState(Unit.IsSiegeUnit());
	}
	const AIFStructure* Structure = Cast<AIFStructure>(&Target);
	const AIFSiegeEngine* SiegeTarget = Cast<AIFSiegeEngine>(&Target);
	const FVector Point = Structure
		? (Unit.IsRangedUnit() ? Structure->GetProjectileAimPoint(Unit.GetRangedMuzzleLocation()) : Structure->GetClosestSurfacePoint(Unit.GetActorLocation()))
		: (SiegeTarget ? SiegeTarget->GetClosestSurfacePoint2D(Unit.GetActorLocation()) : Target.GetActorLocation());
	const FVector Direction = (Point - Unit.GetActorLocation()).GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		return;
	}
	const float DesiredYaw = Direction.Rotation().Yaw;
	SetDesiredFacingYaw(DesiredYaw);
	const double DeltaYaw = FMath::Abs(FRotator::NormalizeAxis(DesiredYaw - Unit.GetActorRotation().Yaw));
	if (Unit.IsRangedUnit())
	{
		if (DeltaYaw <= Unit.GetFireArcHalfAngleDeg() && Unit.HasLineOfSightToTarget(&Target))
		{
			Unit.TryStartRangedAttack(&Target);
		}
	}
	else if (DeltaYaw <= 45.0)
	{
		if (UIFCombatComponent* Combat = Unit.GetCombatComponent(); IsValid(Combat) && Combat->IsCombatReady() && Combat->IsIdle())
		{
			Combat->TryStartAttack();
		}
	}
}

void AIFUnitAIController::LeaveAttackPosition()
{
	if (AIFUnitCharacter* Unit = GetUnit())
	{
		if (bAtAttackPosition || Unit->IsFiringRangedAttack())
		{
			Unit->CancelPendingRangedAttack();
		}
		Unit->SetPlantedState(false);
	}
	bAtAttackPosition = false;
}

bool AIFUnitAIController::TryFindLineOfSightReposition(
	const AActor& Target,
	const AIFUnitCharacter& Unit,
	const FVector& TargetApproachPoint,
	FVector& OutApproach) const
{
	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = IsValid(World) ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!IsValid(World) || !IsValid(NavSys) || Unit.IsSiegeUnit())
	{
		return false;
	}

	const float MaxRange = Unit.GetBaseAttackRange();
	const float MinRange = Unit.GetMinAttackRange();
	const float RangeMargin = FMath::Clamp(0.25f * (MaxRange - MinRange), 0.f, 55.f);
	const float PreferredRange = FMath::Clamp(
		0.72f * MaxRange,
		MinRange + RangeMargin,
		FMath::Max(MinRange + RangeMargin, MaxRange - RangeMargin));

	const FVector BaseDir = (Unit.GetActorLocation() - TargetApproachPoint).GetSafeNormal2D();
	if (BaseDir.IsNearlyZero())
	{
		return false;
	}

	const float HalfHeight = Unit.GetSimpleCollisionHalfHeight();
	const FVector MuzzleOffset = Unit.GetRangedAttackConfig().MuzzleFallbackOffset;
	constexpr float CandidateAngles[] = { 35.f, -35.f, 70.f, -70.f, 105.f, -105.f, 150.f, -150.f, 180.f };

	for (const float AngleDeg : CandidateAngles)
	{
		const FVector Dir = BaseDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
		const FVector Candidate = TargetApproachPoint + Dir * PreferredRange;
		FNavLocation Projected;
		if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(250.f, 250.f, 300.f)))
		{
			continue;
		}

		const FVector ToTargetDir = (TargetApproachPoint - Projected.Location).GetSafeNormal2D();
		if (ToTargetDir.IsNearlyZero())
		{
			continue;
		}
		const FVector MuzzleSim = Projected.Location + FVector(0.f, 0.f, HalfHeight)
			+ FRotator(0.f, ToTargetDir.Rotation().Yaw, 0.f).RotateVector(MuzzleOffset);

		FVector AimPoint = Target.GetActorLocation();
		if (const AIFStructure* const StructTarget = Cast<AIFStructure>(&Target))
		{
			AimPoint = StructTarget->GetClosestSurfacePoint(MuzzleSim);
		}

		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFUnitLOSReposition), false);
		TraceParams.AddIgnoredActor(&Unit);
		TraceParams.AddIgnoredActor(&Target);
		FHitResult Hit;
		if (World->SweepSingleByChannel(
			Hit,
			MuzzleSim,
			AimPoint,
			FQuat::Identity,
			ECC_Visibility,
			FCollisionShape::MakeSphere(10.f),
			TraceParams))
		{
			continue;
		}

		OutApproach = Projected.Location + FVector(0.f, 0.f, HalfHeight);
		return true;
	}
	return false;
}

void AIFUnitAIController::IssueApproachMove(AActor& Target, AIFUnitCharacter& Unit)
{
	const FIFUnitAITuningConfig& Tuning = Unit.GetAITuningConfig();
	const FVector TargetLocation = Target.GetActorLocation();
	const bool bHasActiveApproach = ActiveMoveRequestId.IsValid() || PendingPathQueryId != INVALID_NAVQUERYID || bWaitingForNav;
	if (bWaitingForGateTraffic || ClaimedGate.IsValid()
		|| (bHasActiveApproach && LastApproachTargetLocation.IsSet() && TargetLocation.Equals(LastApproachTargetLocation.GetValue(), Tuning.ApproachRepathDistance)))
	{
		return;
	}
	const bool bStoppedAtSameTarget = !bHasActiveApproach && LastApproachTargetLocation.IsSet()
		&& TargetLocation.Equals(LastApproachTargetLocation.GetValue(), Tuning.ApproachRepathDistance);
	const AIFStructure* Structure = Cast<AIFStructure>(&Target);
	const AIFSiegeEngine* SiegeTarget = Cast<AIFSiegeEngine>(&Target);
	FVector Approach = Structure
		? Structure->GetClosestSurfacePoint(Unit.GetActorLocation())
		: (SiegeTarget ? SiegeTarget->GetClosestSurfacePoint2D(Unit.GetActorLocation()) : TargetLocation);
	float AcceptanceRadius = Tuning.TravelAcceptance;
	if (Unit.IsRangedUnit())
	{
		const bool bTooClose = Unit.IsTargetTooCloseForAttack(&Target);
		const double Distance = Unit.GetHorizontalDistanceToTarget(&Target);
		const float MinRange = Unit.GetMinAttackRange();
		const float MaxRange = Unit.GetBaseAttackRange();
		const float RangeMargin = FMath::Clamp(0.25f * (MaxRange - MinRange), 0.f, 55.f);
		if (bTooClose || Distance > MaxRange)
		{
			FVector Outward = (Unit.GetActorLocation() - Approach).GetSafeNormal2D();
			if (Outward.IsNearlyZero())
			{
				Outward = -Unit.GetActorForwardVector().GetSafeNormal2D();
			}
			Approach += Outward * (bTooClose ? MinRange + RangeMargin : MaxRange - RangeMargin);
		}
		if (!bTooClose && Distance <= MaxRange && !Unit.IsSiegeUnit() && !Unit.HasLineOfSightToTarget(&Target))
		{
			FVector RepositionPoint = FVector::ZeroVector;
			if (TryFindLineOfSightReposition(Target, Unit, Approach, RepositionPoint))
			{
				Approach = RepositionPoint;
			}
		}
		Approach.Z = Unit.GetCrowdAgentLocation().Z;
	}
	else
	{
		UIFUnitCrowdSubsystem* Navigation = GetCrowdSubsystem();
		if (bStoppedAtSameTarget)
		{
			if (IsValid(Navigation))
			{
				Navigation->ReleaseMeleeApproach(&Unit, &Target);
			}
			FVector Outward = (Unit.GetCrowdAgentLocation() - Approach).GetSafeNormal2D();
			if (Outward.IsNearlyZero())
			{
				Outward = -Unit.GetActorForwardVector().GetSafeNormal2D();
			}
			const float CloseStandoff = Unit.GetSimpleCollisionRadius()
				+ ((Structure != nullptr || SiegeTarget != nullptr) ? 0.f : Target.GetSimpleCollisionRadius())
				+ 6.f;
			Approach = FVector(Approach.X + Outward.X * CloseStandoff, Approach.Y + Outward.Y * CloseStandoff, Unit.GetCrowdAgentLocation().Z);
			AcceptanceRadius = 12.f;
		}
		else if (IsValid(Navigation))
		{
			Approach = Navigation->ReserveMeleeApproach(Unit, Target);
			AcceptanceRadius = FMath::Min(Tuning.TravelAcceptance, 16.f);
		}
	}
	LastApproachTargetLocation = TargetLocation;
	RestoreMovementFacing();
	SetTravelGoal({ Approach, AcceptanceRadius, false });
}

void AIFUnitAIController::UpdateFollowHeading(const AActor* Leader)
{
	const FVector Location = Leader->GetActorLocation();
	const FVector Delta = Location - LastHeadingSampleLoc;
	if (Delta.SizeSquared2D() >= FMath::Square(60.0))
	{
		SmoothedLeaderHeadingYaw = Delta.Rotation().Yaw;
		LastHeadingSampleLoc = Location;
	}
}

FVector AIFUnitAIController::ComputeFollowWorldSlot(const AActor& Leader) const
{
	const AIFBaseCharacter* Hero = Cast<AIFBaseCharacter>(&Leader);
	const FVector Feet = Hero ? Hero->GetCrowdAgentLocation() : Leader.GetActorLocation();
	return Feet + FRotator(0.0, SmoothedLeaderHeadingYaw, 0.0).RotateVector(FollowLocalOffset);
}

void AIFUnitAIController::SetDesiredFacingYaw(float YawDegrees)
{
	if (AIFUnitCharacter* Unit = GetUnit(); IsValid(Unit) && Unit->IsAlive())
	{
		UCharacterMovementComponent* Movement = Unit->GetCharacterMovement();
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
		SetControlRotation(FRotator(0.f, FRotator::NormalizeAxis(YawDegrees), 0.f));
	}
}

void AIFUnitAIController::RestoreMovementFacing()
{
	if (AIFUnitCharacter* Unit = GetUnit(); IsValid(Unit) && Unit->IsAlive())
	{
		UCharacterMovementComponent* Movement = Unit->GetCharacterMovement();
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
	}
}

void AIFUnitAIController::ResetUnitSpeedToDefault()
{
	if (AIFUnitCharacter* Unit = GetUnit())
	{
		Unit->ClearCohesiveMarchSpeedOverride();
		Unit->SetDesiredMoveSpeed(Unit->GetDefaultMoveSpeed());
	}
}
