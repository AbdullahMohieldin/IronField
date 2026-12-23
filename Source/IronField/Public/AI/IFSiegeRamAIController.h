#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "GenericTeamAgentInterface.h"
#include "IFSiegeRamAIController.generated.h"

class AIFBatteringRam;
class AIFStructure;

UENUM(BlueprintType)
enum class EIFSiegeRamAIState : uint8
{
	Idle,
	MovingToPoint,
	ApproachingStructure,
	RammingStructure
};

/**
 * Isolated Battering Ram AI controller. Zero actor tick; strictly timer-driven.
 * Accepts ground Move orders and hostile structure Siege orders; ignores infantry attack orders.
 */
UCLASS()
class IRONFIELD_API AIFSiegeRamAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFSiegeRamAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderMoveToLocation(const FVector& Destination);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderSiegeStructure(AIFStructure* TargetStructure);

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	AIFStructure* GetAssignedTarget() const { return AssignedTarget.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	EIFSiegeRamAIState GetRamState() const { return RamState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	bool IsBusy() const { return RamState != EIFSiegeRamAIState::Idle; }

	void HandleRamDied();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetRamState(EIFSiegeRamAIState NewState);
	void StartStateTimer();
	void StopStateTimer();
	void HandleStateTick();
	FVector ComputeStructureApproachPoint(const AIFStructure& Target, const AIFBatteringRam& Ram) const;
	bool IsWithinRamReach(const AIFStructure& Target, const AIFBatteringRam& Ram) const;
	void FaceStructure(const AIFStructure& Target, AIFBatteringRam& Ram) const;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Siege|AI", meta = (AllowPrivateAccess = "true"))
	EIFSiegeRamAIState RamState = EIFSiegeRamAIState::Idle;

	TWeakObjectPtr<AIFStructure> AssignedTarget;
	FVector PendingMoveDestination = FVector::ZeroVector;
	FTimerHandle StateTimerHandle;
	double NextStrikeAllowedTime = 0.0;
	int32 StuckPollCount = 0;
	bool bPausedForNoCrew = false;
};
