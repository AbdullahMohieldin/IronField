#include "AI/IFUnitAIController.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "Castle/IFGateDoor.h"
#include "Character/IFUnitCharacter.h"
#include "Siege/IFSiegeEngine.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "Navigation/CrowdManager.h"
#include "NavigationSystem.h"

namespace
{
	FTimerManagerTimerParameters RecurringTimer(const AIFUnitCharacter& Unit, float Interval)
	{
		FTimerManagerTimerParameters Parameters;
		Parameters.bLoop = true;
		Parameters.bMaxOncePerFrame = true;
		Parameters.FirstDelay = Interval * (1 + Unit.GetUniqueID() % 16) / 16.f;
		return Parameters;
	}
}

AIFUnitAIController::AIFUnitAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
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

FVector AIFUnitAIController::GetAssignedSlot() const
{
	if (CurrentState == EIFUnitAIState::Moving)
	{
		return AssignedSlot;
	}
	if (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Returning)
	{
		return SavedPostLocation;
	}
	const AIFUnitCharacter* Unit = GetUnit();
	return Unit ? Unit->GetActorLocation() : FVector::ZeroVector;
}

float AIFUnitAIController::GetDesiredFacingYaw() const
{
	if (CurrentState == EIFUnitAIState::Moving)
	{
		return TargetFacingYaw;
	}
	if (CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Returning)
	{
		return SavedPostFacingYaw;
	}
	const AIFUnitCharacter* Unit = GetUnit();
	return Unit ? Unit->GetActorRotation().Yaw : 0.f;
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
	Crowd = GetWorld()->GetSubsystem<UIFUnitCrowdSubsystem>();
	SetGenericTeamId(Unit->GetGenericTeamId());
	CurrentState = EIFUnitAIState::Idle;
	SavedPostLocation = Unit->GetCrowdAgentLocation();
	SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
	if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		Follower->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
		Follower->SetComponentTickEnabled(false);
	}
	EnterIdle();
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
	CurrentState = EIFUnitAIState::Dead;
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	FollowLeader.Reset();
	if (UCrowdFollowingComponent* Follower = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		Follower->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
	}
}

ETeamAttitude::Type AIFUnitAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

void AIFUnitAIController::ExecuteMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride, bool bProjectedSlot)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	LeaveAttackPosition();
	FollowLeader.Reset();
	bExplicitAttackOrder = false;
	CurrentState = EIFUnitAIState::Moving;
	ReturnState = EIFUnitAIState::Returning;
	AssignedSlot = Destination;
	TargetFacingYaw = FRotator::NormalizeAxis(FacingYaw);
	ResetUnitSpeedToDefault();
	Unit->SetCohesiveMarchSpeedOverride(CohesiveSpeedOverride);
	RestoreMovementFacing();
	SetTravelGoal({Destination, Tuning.SlotAcceptance, bProjectedSlot});
}

void AIFUnitAIController::ExecuteFollowOrder(AActor* LeaderActor, const FVector& LocalOffset)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || !IsValid(LeaderActor))
	{
		return;
	}
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	LeaveAttackPosition();
	bExplicitAttackOrder = false;
	CurrentState = EIFUnitAIState::Following;
	ReturnState = EIFUnitAIState::Following;
	FollowLeader = LeaderActor;
	FollowLocalOffset = LocalOffset;
	LastHeadingSampleLoc = LeaderActor->GetActorLocation();
	SmoothedLeaderHeadingYaw = LeaderActor->GetActorRotation().Yaw;
	ResetUnitSpeedToDefault();
	LastIssuedFollowSlot = ComputeFollowWorldSlot(*LeaderActor);
	RestoreMovementFacing();
	SetTravelGoal({LastIssuedFollowSlot, Tuning.TravelAcceptance, false});
	StartScanTimer(Tuning.FollowInterval);
}

void AIFUnitAIController::ExecuteAttackTargetOrder(AActor* TargetActor)
{
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), TargetActor))
	{
		return;
	}
	EngagementAnchor = TargetActor->GetActorLocation();
	if (CurrentState == EIFUnitAIState::Engaging && bExplicitAttackOrder && CurrentTarget.Get() == TargetActor)
	{
		return;
	}
	FollowLeader.Reset();
	ReturnState = EIFUnitAIState::Returning;
	EnterEngaging(TargetActor, true);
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
	if (Unit->IsSiegeUnit() || CurrentState == EIFUnitAIState::Moving)
	{
		return;
	}
	const bool bAtPost = CurrentState == EIFUnitAIState::Idle || CurrentState == EIFUnitAIState::Returning;
	if (bHasOwnCommander && (!bAtPost || Dist2D > 320.0))
	{
		return;
	}
	if (CurrentState == EIFUnitAIState::Engaging)
	{
		if (!bExplicitAttackOrder && Cast<AIFStructure>(CurrentTarget.Get()) && Cast<AIFBaseCharacter>(InstigatorActor) && Dist2D <= 550.0)
		{
			EnterEngaging(InstigatorActor, false);
		}
		return;
	}
	if ((bAtPost || CurrentState == EIFUnitAIState::Following)
		&& (Unit->IsRangedUnit() ? Unit->IsTargetWithinAttackRange(InstigatorActor) : Dist2D <= 750.0))
	{
		ReturnState = bAtPost ? EIFUnitAIState::Returning : EIFUnitAIState::Following;
		EngagementAnchor = bAtPost ? SavedPostLocation : Unit->GetActorLocation();
		EnterEngaging(InstigatorActor, false);
	}
}

void AIFUnitAIController::NotifyFriendlyBlocked(AIFBaseCharacter* Traveller)
{
	AIFUnitCharacter* Unit = GetUnit();
	if (CurrentState == EIFUnitAIState::Idle && !bYieldingToAlly && IsValid(Unit) && IsValid(Traveller)
		&& GetWorld()->GetTimeSeconds() >= CanYieldAfter)
	{
		PendingYieldTo = Traveller;
	}
}

void AIFUnitAIController::SuspendForSiegeCrew()
{
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	LeaveAttackPosition();
	bExplicitAttackOrder = false;
	CurrentState = EIFUnitAIState::Idle;
}

void AIFUnitAIController::ResumeFromSiegeCrew()
{
	if (const AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit) && Unit->IsAlive())
	{
		EnterIdle();
	}
}

void AIFUnitAIController::EnterIdle()
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	LeaveAttackPosition();
	bExplicitAttackOrder = false;
	ReturnState = EIFUnitAIState::Returning;
	CurrentState = EIFUnitAIState::Idle;
	ResetUnitSpeedToDefault();
	SetDesiredFacingYaw(SavedPostFacingYaw);
	StartScanTimer(Tuning.ScanInterval);
}

void AIFUnitAIController::EnterEngaging(AActor* Target, bool bIsExplicitAttack)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	StopAllTimers();
	StopTravel();
	LeaveAttackPosition();
	SetCombatTarget(Target);
	CurrentState = EIFUnitAIState::Engaging;
	bExplicitAttackOrder = bIsExplicitAttack;
	ResetUnitSpeedToDefault();
	RestoreMovementFacing();
	GetWorld()->GetTimerManager().SetTimer(CombatTimerHandle, this, &AIFUnitAIController::OnCombatTimer,
		Tuning.CombatInterval, RecurringTimer(*GetUnit(), Tuning.CombatInterval));
}

void AIFUnitAIController::SetCombatTarget(AActor* Target)
{
	if (CurrentTarget == TWeakObjectPtr<AActor>(Target))
	{
		return;
	}
	if (UIFUnitCrowdSubsystem* Navigation = Crowd.Get())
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
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	StopAllTimers();
	StopTravel();
	SetCombatTarget(nullptr);
	LeaveAttackPosition();
	if (AActor* Leader = FollowLeader.Get(); ReturnState == EIFUnitAIState::Following && IsValid(Leader))
	{
		ExecuteFollowOrder(Leader, FollowLocalOffset);
	}
	else if (!IsAtDestination(SavedPostLocation, 48.f))
	{
		CurrentState = EIFUnitAIState::Returning;
		bExplicitAttackOrder = false;
		RestoreMovementFacing();
		SetTravelGoal({SavedPostLocation, Tuning.TravelAcceptance, false});
	}
	else
	{
		EnterIdle();
	}
}

void AIFUnitAIController::FinishAtCurrentPosition()
{
	if (const AIFUnitCharacter* Unit = GetUnit())
	{
		SavedPostLocation = Unit->GetCrowdAgentLocation();
		SavedPostFacingYaw = Unit->GetActorRotation().Yaw;
		EnterIdle();
	}
}

void AIFUnitAIController::StartScanTimer(float IntervalSeconds)
{
	if (const AIFUnitCharacter* Unit = GetUnit())
	{
		GetWorld()->GetTimerManager().SetTimer(ScanTimerHandle, this, &AIFUnitAIController::OnScanTimer,
			IntervalSeconds, RecurringTimer(*Unit, IntervalSeconds));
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
	if (!GetWorld()->GetTimerManager().IsTimerActive(TravelTimerHandle))
	{
		GetWorld()->GetTimerManager().SetTimer(TravelTimerHandle, this, &AIFUnitAIController::OnTravelTimer,
			Tuning.TravelInterval, RecurringTimer(*GetUnit(), Tuning.TravelInterval));
	}
	SubmitPath(Goal);
}

void AIFUnitAIController::SubmitPath(const FTravelGoal& Goal, bool bYieldPath)
{
	CancelPendingPath();
	RequestedNavRevision = GetNavigationRevision();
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
			// A missing/capacity-limited crowd must request a regular, string-pulled path instead.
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
	if (UIFUnitCrowdSubsystem* Navigation = Crowd.Get())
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
	if (QueryId != PendingPathQueryId || CurrentState == EIFUnitAIState::Dead)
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

	// Invalidation is retried through the same async pipeline when tiles change.
	Path->EnableRecalculationOnInvalidation(false);
	ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	ActiveGoalLocation = PendingMoveRequest.GetGoalLocation();
	ActiveAcceptance = PendingMoveRequest.GetAcceptanceRadius();
	bActiveYieldPath = bPendingYieldPath;
	bActivePartialPath = Path->IsPartial();
	ActiveNavRevision = RequestedNavRevision;
	if (!bActiveYieldPath)
	{
		GateCrossings.Reset();
		NextGateIndex = 0;
		if (const UIFUnitCrowdSubsystem* Navigation = Crowd.Get())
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
		const bool bArrived = Result.IsSuccess() && !bActivePartialPath && IsAtDestination(ActiveGoalLocation, ActiveAcceptance + 2.f);
		const bool bBlocked = Result.Code == EPathFollowingResult::Blocked || (Result.IsSuccess() && !bActivePartialPath && !bArrived);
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
	if (bArrived && CurrentState != EIFUnitAIState::Engaging)
	{
		TravelGoal.Reset();
		GetWorld()->GetTimerManager().ClearTimer(TravelTimerHandle);
		if (CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::Returning)
		{
			SavedPostLocation = GetUnit()->GetCrowdAgentLocation();
			SavedPostFacingYaw = CurrentState == EIFUnitAIState::Moving ? TargetFacingYaw : SavedPostFacingYaw;
			EnterIdle();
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
	if (!bWaitingForNav || !TravelGoal.IsSet() || bWaitingForGateTraffic)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= RetryAfter && (bRetryBlockedPath || FailedNavRevision != GetNavigationRevision()))
	{
		bWaitingForNav = false;
		bRetriedBlockedPath |= bRetryBlockedPath;
		bRetryBlockedPath = false;
		SubmitPath(TravelGoal.GetValue());
		return;
	}
	const UIFUnitCrowdSubsystem* Navigation = Crowd.Get();
	if (Now < GiveUpAfter || (IsValid(Navigation) && Navigation->IsWaitingNearClosedGate(Unit->GetCrowdAgentLocation(), TravelGoal->Location)))
	{
		return;
	}
	StopTravel();
	if (CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::Returning)
	{
		SavedPostLocation = Unit->GetCrowdAgentLocation();
		SavedPostFacingYaw = CurrentState == EIFUnitAIState::Moving ? TargetFacingYaw : SavedPostFacingYaw;
		EnterIdle();
	}
	else if (CurrentState == EIFUnitAIState::Engaging && !Unit->IsSiegeUnit())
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
	UIFUnitCrowdSubsystem* Navigation = Crowd.Get();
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
			// The waiting pocket can be outside the original corridor. Start from the actual feet.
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
			SubmitPath({Pocket, Tuning.TravelAcceptance, true}, true);
		}
	}
}

void AIFUnitAIController::ReleaseGateClaim()
{
	if (UIFUnitCrowdSubsystem* Navigation = Crowd.Get(); Navigation && ClaimedGate.IsValid())
	{
		Navigation->ReleaseGatePassage(ClaimedGate.Get(), GetUnit());
	}
	ClaimedGate.Reset();
}

bool AIFUnitAIController::TryYieldTo(AIFBaseCharacter& Traveller)
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	const UIFUnitCrowdSubsystem* Navigation = Crowd.Get();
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
	GetWorld()->GetTimerManager().SetTimer(TravelTimerHandle, this, &AIFUnitAIController::OnTravelTimer, Tuning.TravelInterval, true);
	SubmitPath({Pocket, Tuning.TravelAcceptance, true}, true);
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

uint32 AIFUnitAIController::GetNavigationRevision() const
{
	const UIFUnitCrowdSubsystem* Navigation = Crowd.Get();
	return IsValid(Navigation) ? Navigation->GetNavigationRevision() : 0;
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
	if (CurrentState == EIFUnitAIState::Following)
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
			else if (Unit->IsRangedUnit() && !Unit->IsSiegeUnit())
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
			EnterEngaging(Hostile, false);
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
			SetTravelGoal({DesiredSlot, Tuning.TravelAcceptance, false});
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle && Lag < 65.0)
		{
			SetDesiredFacingYaw(SmoothedLeaderHeadingYaw);
		}
		return;
	}
	if (CurrentState != EIFUnitAIState::Idle || bYieldingToAlly)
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
	AActor* Hostile = nullptr;
	if (IsValid(Registry) && Registry->FindNearestHostileForRole(Unit->GetActorLocation(),
		bRanged ? Unit->GetBaseAttackRange() : Tuning.SelfDefenseRadius, Unit->GetMinAttackRange(), GetGenericTeamId(),
		Hostile, SavedPostLocation, TNumericLimits<float>::Max(), false, !bRanged, Unit, bRanged)
		&& (Hostile != IgnoredStalledTarget.Get() || GetWorld()->GetTimeSeconds() >= IgnoreTargetUntil))
	{
		EngagementAnchor = SavedPostLocation;
		EnterEngaging(Hostile, false);
	}
}

void AIFUnitAIController::OnCombatTimer()
{
	const FIFUnitAITuningConfig& Tuning = GetAITuning();
	AIFUnitCharacter* Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead() || CurrentState != EIFUnitAIState::Engaging)
	{
		StopAllTimers();
		return;
	}
	const UIFCombatantRegistrySubsystem* Registry = GetWorld()->GetSubsystem<UIFCombatantRegistrySubsystem>();
	AActor* Target = CurrentTarget.Get();
	if (Unit->IsSiegeUnit())
	{
		UpdateSiegeEngagement(*Unit, Registry, Target);
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target))
	{
		AActor* Next = nullptr;
		bool bFound = false;
		if (bExplicitAttackOrder && IsValid(Registry))
		{
			if (Unit->IsRangedUnit() && !Unit->IsSiegeUnit())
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
		const bool bFollowing = ReturnState == EIFUnitAIState::Following;
		const double Leash = bFollowing ? Tuning.FollowLeashRadius + 150.f
			: FMath::Max(Tuning.SelfDefenseRadius + 250.f, Unit->IsRangedUnit() ? Unit->GetBaseAttackRange() + 180.f : 0.f);
		const FVector DefenseAnchor = bFollowing && IsValid(Leader) ? Leader->GetActorLocation() : SavedPostLocation;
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
		// In range but wall-occluded: reposition around the obstacle instead of firing into it.
		LeaveAttackPosition();
		IssueApproachMove(*Target, *Unit);
	}
	else if (Unit->IsRangedUnit() && !bExplicitAttackOrder && ReturnState == EIFUnitAIState::Returning)
	{
		ResumePostCombatState();
	}
	else
	{
		LeaveAttackPosition();
		IssueApproachMove(*Target, *Unit);
	}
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

	// Keep the commanded target, but never back up to make a shot legal.
	if (TravelGoal.IsSet())
	{
		StopTravel();
		LastApproachTargetLocation.Reset();
	}
	AActor* Other = nullptr;
	const AActor* Leader = ReturnState == EIFUnitAIState::Following ? FollowLeader.Get() : nullptr;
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
		? Structure->GetClosestSurfacePoint(Unit.GetActorLocation())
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
	if (bWaitingForGateTraffic || ClaimedGate.IsValid()
		|| (LastApproachTargetLocation.IsSet() && TargetLocation.Equals(LastApproachTargetLocation.GetValue(), Tuning.ApproachRepathDistance)))
	{
		return;
	}
	const AIFStructure* Structure = Cast<AIFStructure>(&Target);
	const AIFSiegeEngine* SiegeTarget = Cast<AIFSiegeEngine>(&Target);
	FVector Approach = Structure
		? Structure->GetClosestSurfacePoint(Unit.GetActorLocation())
		: (SiegeTarget ? SiegeTarget->GetClosestSurfacePoint2D(Unit.GetActorLocation()) : TargetLocation);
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
	else if (UIFUnitCrowdSubsystem* Navigation = Crowd.Get())
	{
		Approach = Navigation->ReserveMeleeApproach(Unit, Target);
	}
	LastApproachTargetLocation = TargetLocation;
	RestoreMovementFacing();
	SetTravelGoal({Approach, Tuning.TravelAcceptance, false});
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
