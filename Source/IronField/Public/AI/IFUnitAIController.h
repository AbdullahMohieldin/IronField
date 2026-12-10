#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"
#include "IFUnitAIController.generated.h"

class AActor;
class AIFUnitCharacter;

UENUM(BlueprintType)
enum class EIFUnitAIState : uint8
{
	Idle,
	Moving,
	AttackMoving,
	Holding,
	Following,
	Engaging,
	Returning,
	Dead
};

/**
 * Zero-tick, event- and timer-driven unit AI controller built on standard AAIController.
 * Paired with UIFUnitCrowdSubsystem for fluid Hero parting, soft separation, and melee surround slots.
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
	bool IsInMeleeRange() const { return bInMeleeRange; }
	bool IsInCombatStandoff() const;
	bool IsActivelyMarching() const { return CurrentState == EIFUnitAIState::Moving || CurrentState == EIFUnitAIState::AttackMoving; }
	float GetDesiredFacingYaw() const;
	bool IsSettledAtPost() const;

	void ExecuteMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride = 0.f);
	void ExecuteAttackMoveOrder(const FVector& Destination, float FacingYaw, float CohesiveSpeedOverride = 0.f);
	void ExecuteHoldOrder();
	void ExecuteFollowOrder(AActor* LeaderActor, const FVector& LocalOffset);
	void ExecuteAttackTargetOrder(AActor* TargetActor);
	void NotifyDamagedBy(AActor* InstigatorActor);
	void HandleUnitDied();

	EPathFollowingRequestResult::Type CommandMoveToLocation(
		const FVector& Destination,
		float AcceptanceRadius = 22.f,
		bool bAllowPartialPath = true);

	void CommandStopMovement();

	void SetDesiredFacingYaw(float YawDegrees);
	void RestoreMovementFacing();

	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

private:
	void EnterIdle();
	void EnterHolding();
	void EnterEngaging(AActor* Target, bool bIsExplicitAttack);
	void ResumePostCombatState();

	void StartScanTimer(float IntervalSeconds);
	void StartMoveWatchdog();
	void StopAllTimers();
	void OnScanTimer();
	void OnMoveWatchdogTimer();
	void OnCombatTimer();

	void ResetMoveProgress(const FVector& CurrentLocation);
	bool RecoverUnitOntoNavMesh(AIFUnitCharacter* Unit) const;
	bool IsTemporarilyIgnoredTarget(const AActor* Candidate, double NowSeconds) const;

	void UpdateFollowHeading(const AActor* Leader);
	FVector ComputeFollowWorldSlot(const AActor* Leader) const;
	void IssueApproachMove(AActor* Target, AIFUnitCharacter* Unit);
	void ResetUnitSpeedToDefault();

	EIFUnitAIState CurrentState = EIFUnitAIState::Idle;
	EIFUnitAIState ReturnState = EIFUnitAIState::Returning;
	EIFUnitAIState PostReturnState = EIFUnitAIState::Idle;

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
	FVector LastIssuedApproachLocation = FVector::ZeroVector;
	bool bExplicitAttackOrder = false;
	bool bInMeleeRange = false;
	bool bIssuingNewMoveOrder = false;
	FAIRequestID ActiveMoveRequestId = FAIRequestID::InvalidRequest;

	FVector ProgressSampleLocation = FVector::ZeroVector;
	double LastProgressTimeSeconds = 0.0;
	int32 StallRecoveryAttempts = 0;
	TWeakObjectPtr<AActor> StalledIgnoreTarget;
	double StalledIgnoreUntilSeconds = -1.0;

	FTimerHandle ScanTimerHandle;
	FTimerHandle MoveWatchdogTimerHandle;
	FTimerHandle CombatTimerHandle;
};
