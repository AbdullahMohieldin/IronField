#pragma once

#include "CoreMinimal.h"
#include "AI/IFOrderableAIController.h"
#include "Navigation/CrowdAgentInterface.h"
#include "IFSiegeEngineAIController.generated.h"

class AIFBatteringRam;
class AIFSiegeEngine;
class AIFSiegeTower;
class AIFStructure;

UENUM(BlueprintType)
enum class EIFSiegeEngineAIState : uint8
{
	Idle,
	Moving,
	ApproachingTarget,
	Operating
};

/**
 * Unified zero-tick AI controller for mobile siege engines (Battering Ram and Siege Tower).
 * Uses standard UPathFollowingComponent (no Detour Crowd steering) and registers as a crowd
 * obstacle via ICrowdAgentInterface so infantry steer cleanly around siege hulls.
 */
UCLASS()
class IRONFIELD_API AIFSiegeEngineAIController : public AIFOrderableAIController, public ICrowdAgentInterface
{
	GENERATED_BODY()

public:
	AIFSiegeEngineAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual bool CanAcceptOrder(const FIFTacticalOrder& Order) const override;
	virtual void ReceiveOrder(const FIFTacticalOrder& Order) override;
	virtual FName GetCurrentAIStateName() const override;

	virtual FVector GetCrowdAgentLocation() const override;
	virtual FVector GetCrowdAgentVelocity() const override;
	virtual void GetCrowdAgentCollisions(float& CylinderRadius, float& CylinderHalfHeight) const override;
	virtual float GetCrowdAgentMaxSpeed() const override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderMoveToLocation(const FVector& Destination);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderSiegeStructure(AIFStructure* TargetStructure);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderDockWall(AIFStructure* TargetWall);

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	AIFStructure* GetAssignedTarget() const { return AssignedTarget.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	EIFSiegeEngineAIState GetSiegeState() const { return EngineState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	bool IsBusy() const { return EngineState != EIFSiegeEngineAIState::Idle; }

	void HandleEngineDied();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetEngineState(EIFSiegeEngineAIState NewState);
	void StartStateTimer();
	void StopStateTimer();
	void HandleStateTick();

	void RegisterCrowdObstacle();
	void UnregisterCrowdObstacle();

	bool IssueApproachMove(AIFStructure& Target, AIFSiegeEngine& Engine);
	FVector ComputeApproachPoint(const AIFStructure& Target, const AIFSiegeEngine& Engine, FVector& OutFacingDir) const;
	bool IsWithinOperatingReach(const AIFStructure& Target, const AIFSiegeEngine& Engine) const;
	void FaceStructure(const AIFStructure& Target, AIFSiegeEngine& Engine) const;
	void OperateOnTarget(AIFStructure& Target, AIFSiegeEngine& Engine);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Siege|AI", meta = (AllowPrivateAccess = "true"))
	EIFSiegeEngineAIState EngineState = EIFSiegeEngineAIState::Idle;

	TWeakObjectPtr<AIFStructure> AssignedTarget;
	FVector PendingMoveDestination = FVector::ZeroVector;
	FTimerHandle StateTimerHandle;
	double NextStrikeAllowedTime = 0.0;
	int32 StuckPollCount = 0;
	bool bPausedForNoCrew = false;
	bool bRegisteredAsCrowdObstacle = false;
};
