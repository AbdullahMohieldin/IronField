#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFWorkerSubsystem.generated.h"

class AIFStructure;
class AIFWorker;
class UIFGatherNodeComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnGatherNodeDepleted,
	UIFGatherNodeComponent*,
	DepletedNode,
	EIFResourceType,
	ResourceType,
	FVector,
	Location);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnWorkerBecameIdle,
	AIFWorker*,
	Worker,
	uint8,
	TeamId);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnWorkerDiedEvent,
	AIFWorker*,
	Worker,
	uint8,
	TeamId);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnWorkerAssignmentFailed,
	AIFWorker*,
	Worker,
	uint8,
	TeamId,
	UIFGatherNodeComponent*,
	Node);

USTRUCT()
struct FIFWorkerRuntimeData
{
	GENERATED_BODY()

	EIFWorkerState State = EIFWorkerState::Idle;
	TWeakObjectPtr<UIFGatherNodeComponent> AssignedNode;
	TWeakObjectPtr<AIFStructure> TargetKeep;
	EIFResourceType LastResourceType = EIFResourceType::Wood;
	EIFResourceType CarriedResource = EIFResourceType::Wood;
	int32 CarriedAmount = 0;
	float GatherTimeRemaining = 0.f;
	float GatherHitTimer = 0.f;
	FVector ManualMoveTarget = FVector::ZeroVector;
	bool bHasPreferredType = false;
	bool bMoveIssued = false;
};

/**
 * Central timer-driven worker state machine (zero per-worker Tick).
 * Drives Idle -> MoveToNode -> Gathering -> MoveToKeep -> Depositing -> repeat for all workers.
 */
UCLASS()
class IRONFIELD_API UIFWorkerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Workers|Events")
	FOnGatherNodeDepleted OnGatherNodeDepleted;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Workers|Events")
	FOnWorkerBecameIdle OnWorkerBecameIdle;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Workers|Events")
	FOnWorkerDiedEvent OnWorkerDiedEvent;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Workers|Events")
	FOnWorkerAssignmentFailed OnWorkerAssignmentFailed;

	void RegisterWorker(AIFWorker* Worker);
	void UnregisterWorker(AIFWorker* Worker);
	void HandleWorkerDied(AIFWorker* Worker);

	void RegisterGatherNode(UIFGatherNodeComponent* Node);
	void UnregisterGatherNode(UIFGatherNodeComponent* Node);
	void HandleNodeRemoved(UIFGatherNodeComponent* Node);
	void HandleNodeDepleted(UIFGatherNodeComponent* Node);
	void RefreshRegisteredNodesFromConfig();

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Workers")
	bool AssignWorkerToNode(AIFWorker* Worker, UIFGatherNodeComponent* Node);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Workers")
	int32 AssignWorkersToNode(const TArray<AIFWorker*>& Workers, UIFGatherNodeComponent* Node);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Workers")
	void CancelWorkerAssignment(AIFWorker* Worker);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Workers")
	int32 IssueWorkersMoveOrder(const TArray<AIFWorker*>& Workers, const FVector& TargetLocation);

	void GetTeamWorkers(uint8 TeamId, TArray<AIFWorker*>& OutWorkers) const;
	void GetRegisteredGatherNodes(TArray<UIFGatherNodeComponent*>& OutNodes) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Workers")
	EIFWorkerState GetWorkerState(const AIFWorker* Worker) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Workers")
	UIFGatherNodeComponent* GetWorkerAssignedNode(const AIFWorker* Worker) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Workers")
	int32 GetRegisteredWorkerCount(uint8 TeamId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Workers")
	int32 GetTotalDepositsCompleted() const { return TotalDepositsCompleted; }

	UIFGatherNodeComponent* FindNearestFreeNode(
		uint8 TeamId,
		const FVector& FromLocation,
		bool bFilterResourceType = false,
		EIFResourceType PreferredType = EIFResourceType::Wood) const;

private:
	void EnsureWorkerTimerRunning();
	void StopWorkerTimer();
	void TickWorkers();
	void UpdateSingleWorker(AIFWorker* Worker, FIFWorkerRuntimeData& Data, float DeltaSeconds);
	void ReleaseWorkerFromCurrentNode(AIFWorker* Worker, FIFWorkerRuntimeData& Data);
	void TransitionWorkerToIdle(AIFWorker* Worker, FIFWorkerRuntimeData& Data, bool bNotifyIdle = true);
	bool IssueMoveToLocation(AIFWorker* Worker, const FVector& Destination, float AcceptanceRadius);
	void StopWorkerMovement(AIFWorker* Worker);
	AIFStructure* FindNearestStandingKeep(uint8 TeamId, const FVector& FromLocation) const;

	TArray<TWeakObjectPtr<AIFWorker>> RegisteredWorkers;
	TArray<TWeakObjectPtr<UIFGatherNodeComponent>> RegisteredNodes;
	TMap<TWeakObjectPtr<AIFWorker>, FIFWorkerRuntimeData> WorkerRuntimeMap;

	FTimerHandle WorkerTickTimerHandle;
	int32 TotalDepositsCompleted = 0;

	static constexpr float WorkerTickIntervalSeconds = 0.25f;
	static constexpr float KeepDepositInteractRadius = 175.f;
};
