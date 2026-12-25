#pragma once

#include "CoreMinimal.h"
#include "AI/IFOrderableAIController.h"
#include "IFWorkerAIController.generated.h"

class AIFStructure;

UENUM(BlueprintType)
enum class EIFWorkerAIState : uint8
{
	Idle,
	MovingToPoint,
	MovingToWorkSite,
	Working
};

/**
 * Non-combatant builder AI controller inheriting AIFOrderableAIController.
 * Uses UIFNavFilter_GroundOnly, staggered timers, a stuck-worker watchdog (repath then release),
 * and deterministic ReleaseCurrentStructure() cleanup on exit/death/unpossess.
 */
UCLASS()
class IRONFIELD_API AIFWorkerAIController : public AIFOrderableAIController
{
	GENERATED_BODY()

public:
	AIFWorkerAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool CanAcceptOrder(const FIFTacticalOrder& Order) const override;
	virtual void ReceiveOrder(const FIFTacticalOrder& Order) override;
	virtual FName GetCurrentAIStateName() const override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Worker|AI")
	void OrderMoveToLocation(const FVector& Destination);

	UFUNCTION(BlueprintCallable, Category = "IronField|Worker|AI")
	void OrderWorkOnStructure(AIFStructure* TargetStructure);

	UFUNCTION(BlueprintPure, Category = "IronField|Worker|AI")
	AIFStructure* GetAssignedStructure() const { return AssignedStructure.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Worker|AI")
	EIFWorkerAIState GetWorkerState() const { return WorkerState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Worker|AI")
	bool IsBusy() const { return WorkerState != EIFWorkerAIState::Idle; }

	void HandleWorkerDied();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetWorkerState(EIFWorkerAIState NewState);
	void OnExitState(EIFWorkerAIState OldState);
	void SyncWorkerAnimState(bool bWorking);
	void ReturnToIdle();
	void ReleaseCurrentStructure();
	void StartStateTimer();
	void StopStateTimer();
	void HandleStateTick();
	void ResetWatchdog(const APawn* ControlledPawn);
	void TryAutoDispatchToWorkSite();
	bool IsWithinWorkReach(const AIFStructure& Target, const APawn& ControlledPawn) const;
	void FaceStructure(const AIFStructure& Target, APawn& ControlledPawn) const;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Worker|AI", meta = (AllowPrivateAccess = "true"))
	EIFWorkerAIState WorkerState = EIFWorkerAIState::Idle;

	TWeakObjectPtr<AIFStructure> AssignedStructure;
	TMap<TWeakObjectPtr<AIFStructure>, double> StructureStuckBackoffUntil;
	FVector PendingMoveDestination = FVector::ZeroVector;
	FVector LastPolledLocation = FVector::ZeroVector;
	double AutoDispatchSuppressUntil = -1.0;
	int32 StuckPollCount = 0;
	bool bStuckRepathAttempted = false;
	FTimerHandle StateTimerHandle;
	bool bRegisteredAsActiveWorker = false;
};
