#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "GenericTeamAgentInterface.h"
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
 * Isolated non-combatant builder AI controller. Zero actor tick; driven strictly by timers.
 * Automatically dispatches idle workers to nearby friendly structures needing construction or repair,
 * registers/unregisters with AIFStructure::ActiveWorkers on arrival/departure, and ignores Attack orders.
 */
UCLASS()
class IRONFIELD_API AIFWorkerAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFWorkerAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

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
	void ReleaseCurrentStructure();
	void StartStateTimer();
	void StopStateTimer();
	void HandleStateTick();
	void TryAutoDispatchToWorkSite();
	bool IsWithinWorkReach(const AIFStructure& Target, const APawn& ControlledPawn) const;
	void FaceStructure(const AIFStructure& Target, APawn& ControlledPawn) const;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Worker|AI", meta = (AllowPrivateAccess = "true"))
	EIFWorkerAIState WorkerState = EIFWorkerAIState::Idle;

	TWeakObjectPtr<AIFStructure> AssignedStructure;
	FVector PendingMoveDestination = FVector::ZeroVector;
	FTimerHandle StateTimerHandle;
	bool bRegisteredAsActiveWorker = false;
};
