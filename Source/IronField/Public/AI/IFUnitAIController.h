#pragma once

#include "CoreMinimal.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "AIController.h"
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

/**
 * Owns the unit's order, async path request, and combat state. Detour and Character Movement
 * handle steering and swept capsule movement for both teams.
 */
UCLASS()
class IRONFIELD_API AIFUnitAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFUnitAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	AIFUnitCharacter* GetUnit() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Unit|AI")
	EIFUnitAIState GetUnitAIState() const { return CurrentState; }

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

	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;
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

	void EnterIdle();
	void EnterEngaging(AActor* Target, bool bIsExplicitAttack);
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
	void ResetUnitSpeedToDefault();
	void SetDesiredFacingYaw(float YawDegrees);
	void RestoreMovementFacing();
	uint32 GetNavigationRevision() const;

	TWeakObjectPtr<AIFUnitCharacter> ControlledUnit;
	TWeakObjectPtr<UIFUnitCrowdSubsystem> Crowd;
	EIFUnitAIState CurrentState = EIFUnitAIState::Idle;
	EIFUnitAIState ReturnState = EIFUnitAIState::Returning;

	FVector AssignedSlot = FVector::ZeroVector;
	float TargetFacingYaw = 0.f;
	FVector SavedPostLocation = FVector::ZeroVector;
	float SavedPostFacingYaw = 0.f;
	FVector EngagementAnchor = FVector::ZeroVector;

	TWeakObjectPtr<AActor> FollowLeader;
	FVector FollowLocalOffset = FVector::ZeroVector;
	FVector LastIssuedFollowSlot = FVector::ZeroVector;
	FVector LastHeadingSampleLoc = FVector::ZeroVector;
	float SmoothedLeaderHeadingYaw = 0.f;

	TWeakObjectPtr<AActor> CurrentTarget;
	FVector LastKnownTargetLocation = FVector::ZeroVector;
	TOptional<FVector> LastApproachTargetLocation;
	bool bExplicitAttackOrder = false;
	bool bAtAttackPosition = false;

	TOptional<FTravelGoal> TravelGoal;
	FAIMoveRequest PendingMoveRequest;
	FAIRequestID ActiveMoveRequestId = FAIRequestID::InvalidRequest;
	uint32 PendingPathQueryId = INVALID_NAVQUERYID;
	uint32 RequestedNavRevision = 0;
	uint32 ActiveNavRevision = 0;
	uint32 FailedNavRevision = 0;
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
