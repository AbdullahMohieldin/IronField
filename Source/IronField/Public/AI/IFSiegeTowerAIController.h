#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "GenericTeamAgentInterface.h"
#include "IFSiegeTowerAIController.generated.h"

class AIFSiegeTower;
class AIFStructure;

UENUM(BlueprintType)
enum class EIFSiegeTowerAIState : uint8
{
	Idle,
	MovingToPoint,
	ApproachingWall,
	Docked
};

/**
 * Isolated Siege Tower AI controller. Zero actor tick; strictly timer-driven.
 * Accepts ground Move orders and intact enemy WallSegment Dock orders.
 */
UCLASS()
class IRONFIELD_API AIFSiegeTowerAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFSiegeTowerAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderMoveToLocation(const FVector& Destination);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|AI")
	void OrderDockWall(AIFStructure* TargetWall);

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	AIFStructure* GetAssignedWall() const { return AssignedWall.Get(); }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	EIFSiegeTowerAIState GetTowerState() const { return TowerState; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|AI")
	bool IsBusy() const { return TowerState != EIFSiegeTowerAIState::Idle && TowerState != EIFSiegeTowerAIState::Docked; }

	void HandleTowerDied();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetTowerState(EIFSiegeTowerAIState NewState);
	void StartStateTimer();
	void StopStateTimer();
	void HandleStateTick();
	FVector ComputeWallDockPoint(const AIFStructure& Wall, const AIFSiegeTower& Tower, FVector& OutFacingDir) const;
	bool IsWithinDockReach(const AIFStructure& Wall, const AIFSiegeTower& Tower) const;
	void AlignAndDock(AIFStructure& Wall, AIFSiegeTower& Tower);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Siege|AI", meta = (AllowPrivateAccess = "true"))
	EIFSiegeTowerAIState TowerState = EIFSiegeTowerAIState::Idle;

	TWeakObjectPtr<AIFStructure> AssignedWall;
	FVector PendingMoveDestination = FVector::ZeroVector;
	FTimerHandle StateTimerHandle;
	int32 StuckPollCount = 0;
	bool bPausedForNoCrew = false;
};
