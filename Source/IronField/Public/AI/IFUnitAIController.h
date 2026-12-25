#pragma once

#include "CoreMinimal.h"
#include "AI/IFOrderableAIController.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "IFUnitAIController.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFUnitCharacter;
class UIFCombatantRegistrySubsystem;
struct FIFUnitAITuningConfig;

UENUM(BlueprintType)
enum class EIFUnitAIState : uint8
{
	Idle,
	Moving,
	Following = 4,
	Engaging,
	Returning,
	Dead
};

UENUM(BlueprintType)
enum class EIFUnitFSMState : uint8
{
	IdleGuard,
	MoveToSlot,
	FollowLeader,
	EngageTarget,
	Dead
};

/**
 * Unified zero-tick infantry/combat unit AI controller (covers regular units and Neutral Garrisons).
 * Uses UCrowdFollowingComponent with UIFNavFilter_Infantry and a deterministic 5-state FSM
 * (IdleGuard, MoveToSlot, FollowLeader, EngageTarget, Dead).
 */
UCLASS()
class IRONFIELD_API AIFUnitAIController : public AIFOrderableAIController
{
	GENERATED_BODY()

public:
	AIFUnitAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool CanAcceptOrder(const FIFTacticalOrder& Order) const override;
	virtual void ReceiveOrder(const FIFTacticalOrder& Order) override;
	virtual FName GetCurrentAIStateName() const override;

	AIFUnitCharacter* GetUnit() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	EIFUnitFSMState GetFSMState() const { return FSMState; }

	/** Compatibility state mapping used by RecruitmentSubsystem and soak tests; prefer GetFSMState() for new code. */
	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	EIFUnitAIState GetUnitAIState() const;

	FVector GetAssignedSlot() const;
	AActor* GetCurrentCombatTarget() const { return CurrentTarget.Get(); }
	float GetDesiredFacingYaw() const;

	void ExecuteMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride = 0.f, bool bProjectedSlot = false);
	void ExecuteFollowOrder(AActor* LeaderActor, const FVector& LocalOffset);
	void ExecuteAttackTargetOrder(AActor* TargetActor);
	void NotifyDamagedBy(AActor* InstigatorActor);
	void NotifyFriendlyBlocked(AIFBaseCharacter* Traveller);
	void SuspendForSiegeCrew();
	void ResumeFromSiegeCrew();
	void HandleUnitDied();

	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	friend class UIFUnitCrowdSubsystem;

	struct FTravelGoal
	{
		FVector Location;
		float AcceptanceRadius;
		bool bProjected;
	};

	void TransitionToState(EIFUnitFSMState NextState);
	void OnExitState(EIFUnitFSMState State);
	void OnEnterState(EIFUnitFSMState State);

	void EnterIdleGuard();
	void EnterMoveToSlot(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride, bool bProjectedSlot, bool bIsAttackMove, bool bIsReturning);
	void EnterFollowLeader(AActor* LeaderActor, const FVector& LocalOffset);
	void EnterEngageTarget(AActor* Target, bool bIsExplicitAttack);
	void SetCombatTarget(AActor* Target);
	void ResumePostCombatState();
	void FinishAtCurrentPosition();

	void StartScanTimer(float IntervalSeconds);
	void StopAllTimers();
	void OnScanTimer();
	void OnCombatTimer();
	void UpdateSiegeEngagement(AIFUnitCharacter& Unit, const UIFCombatantRegistrySubsystem* Registry, AActor* OrderedTarget);
	void AttackFromPosition(AIFUnitCharacter& Unit, AActor& Target);
	bool TryFindLineOfSightReposition(const AActor& Target, const AIFUnitCharacter& Unit, const FVector& TargetApproachPoint, FVector& OutApproach) const;
	void LeaveAttackPosition();

	void SetTravelGoal(const FTravelGoal& Goal);
	void SubmitPath(const FTravelGoal& Goal, bool bYieldPath = false);
	void OnPathReady(uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path);
	void ApplyPathResult(uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path);
	void CancelPendingPath();
	void StopPath();
	void StopTravel();
	void FinishTravel(bool bArrived, bool bYieldPath, bool bBlocked, uint32 PathRevision);
	void OnTravelTimer();
	void UpdateGateTraffic();
	void ReleaseGateClaim();
	bool TryYieldTo(AIFBaseCharacter& Traveller);
	bool IsAtDestination(const FVector& Destination, float AcceptanceRadius) const;

	void UpdateFollowHeading(const AActor* Leader);
	FVector ComputeFollowWorldSlot(const AActor& Leader) const;
	void IssueApproachMove(AActor& Target, AIFUnitCharacter& Unit);
	const FIFUnitAITuningConfig& GetAITuning() const;
	float GetIdleIntervalSeconds() const;
	float GetCombatIntervalSeconds() const;
	void ResetUnitSpeedToDefault();
	void SetDesiredFacingYaw(float YawDegrees);
	void RestoreMovementFacing();

	TWeakObjectPtr<AIFUnitCharacter> ControlledUnit;
	EIFUnitFSMState FSMState = EIFUnitFSMState::IdleGuard;
	EIFUnitFSMState ReturnFSMState = EIFUnitFSMState::IdleGuard;
	TOptional<EIFUnitFSMState> QueuedFSMState;
	bool bIsTransitioning = false;

	FVector AssignedSlot = FVector::ZeroVector;
	float TargetFacingYaw = 0.f;
	float CohesiveSpeedToApply = 0.f;
	bool bSlotIsProjected = false;
	bool bReturningToPost = false;
	bool bAttackMove = false;
	bool bResumeAttackMoveAfterCombat = false;

	FVector SavedPostLocation = FVector::ZeroVector;
	float SavedPostFacingYaw = 0.f;
	FVector EngagementAnchor = FVector::ZeroVector;
	float GuardAcquireRadiusCm = 0.f;
	float GuardLeashRadiusCm = 0.f;

	TWeakObjectPtr<AActor> FollowLeader;
	FVector FollowLocalOffset = FVector::ZeroVector;
	FVector LastIssuedFollowSlot = FVector::ZeroVector;
	FVector LastHeadingSampleLoc = FVector::ZeroVector;
	float SmoothedLeaderHeadingYaw = 0.f;

	TWeakObjectPtr<AActor> PendingCombatTarget;
	TWeakObjectPtr<AActor> CurrentTarget;
	FVector LastKnownTargetLocation = FVector::ZeroVector;
	TOptional<FVector> LastApproachTargetLocation;
	bool bExplicitAttackOrder = false;
	bool bPendingExplicitAttack = false;
	bool bAtAttackPosition = false;

	TOptional<FTravelGoal> TravelGoal;
	FAIMoveRequest PendingMoveRequest;
	FAIRequestID ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	uint32 PendingPathQueryId = INVALID_NAVQUERYID;
	uint32 RequestedNavRevision = 0;
	uint32 FailedNavRevision = 0;
	FVector ActivePathStartLocation = FVector::ZeroVector;
	FVector ActiveGoalLocation = FVector::ZeroVector;
	float ActiveAcceptance = 0.f;
	bool bPendingYieldPath = false;
	bool bActiveYieldPath = false;
	bool bActivePartialPath = false;
	bool bWaitingForNav = false;
	bool bRetryBlockedPath = false;
	bool bRetriedBlockedPath = false;
	double RetryAfter = 0.0;
	double GiveUpAfter = 0.0;

	TArray<FIFGateCrossing> GateCrossings;
	int32 NextGateIndex = 0;
	TWeakObjectPtr<AIFGateDoor> ClaimedGate;
	bool bWaitingForGateTraffic = false;
	TWeakObjectPtr<AIFBaseCharacter> PendingYieldTo;
	TWeakObjectPtr<AIFBaseCharacter> YieldingTo;
	bool bYieldingToAlly = false;
	double CanYieldAfter = 0.0;
	TWeakObjectPtr<AActor> IgnoredStalledTarget;
	double IgnoreTargetUntil = 0.0;

	FTimerHandle ScanTimerHandle;
	FTimerHandle TravelTimerHandle;
	FTimerHandle CombatTimerHandle;
};
