#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "AI/Commander/IFCommanderEconomy.h"
#include "AI/Commander/IFCommanderStrategy.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFDuskCommanderAIController.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFSoldierCharacter;
class AIFStructure;
class AIFTerritory;
class UBehaviorTree;
class UIFFormationSubsystem;
class UIFGatherNodeComponent;
class UIFHealthComponent;
class UIFStructureDataAsset;
class AIFWorker;

struct FIFCommanderDispatchedOrder
{
	EIFCommanderStrategicPlan PlanType = EIFCommanderStrategicPlan::None;
	EIFFormationOrderType OrderType = EIFFormationOrderType::Hold;
	TWeakObjectPtr<AActor> TargetActor;
	FVector Destination = FVector::ZeroVector;
	EIFTacticalFormationType Formation = EIFTacticalFormationType::Line;
	bool bIsBreachRecovery = false;
	bool bHasOrder = false;

	void Reset()
	{
		PlanType = EIFCommanderStrategicPlan::None;
		OrderType = EIFFormationOrderType::Hold;
		TargetActor.Reset();
		Destination = FVector::ZeroVector;
		Formation = EIFTacticalFormationType::Line;
		bIsBreachRecovery = false;
		bHasOrder = false;
	}
};

/**
 * Hybrid AI controller for the Dusk Enemy Commander:
 * - Personal combat runs via BT_DuskCommander + BB_DuskCommander (UIFBTService_CommanderTactics + lean C++ BTTasks).
 * - Macro strategy runs on a zero-tick timer + throttled event-driven emergency interrupts,
 *   evaluating a BattlefieldSnapshot into a single CurrentPlan dispatched to one persistent
 *   UIFFormationSubsystem order group.
 */
UCLASS()
class IRONFIELD_API AIFDuskCommanderAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFDuskCommanderAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	void HandleCommanderDied();
	void HandleCommanderRespawned();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	TObjectPtr<UBehaviorTree> CommanderBehaviorTree;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|AI", meta = (ClampMin = "0.5"))
	float StrategicDecisionIntervalSeconds = 4.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "0.0"))
	float MinPlanCommitSeconds = 8.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "0.0"))
	float OpeningDefensiveDurationSeconds = 30.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "400.0"))
	float ThreatEngageRadiusCm = 1600.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "400.0"))
	float KeepDefenseAlertRadiusCm = 1200.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "1.0"))
	float KeepRecentDamageWindowSeconds = 8.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "0.25"))
	float EmergencyReevalMinIntervalSeconds = 0.75f;

private:
	void StartCommanderBehaviorTree();
	void StopCommanderBehaviorTree(const FString& Reason);
	void ClearTransientBlackboardKeys();

	void StartStrategicTimer();
	void StopStrategicTimer();
	void TickStrategicDecision();
	void EvaluateAndExecuteStrategy(bool bEmergencyTriggered);
	void RequestEmergencyReevaluation();

	void BindStrategicEvents();
	void UnbindStrategicEvents();

	UFUNCTION()
	void HandleKeepDamaged(AActor* InstigatorActor, float DamageAmount);

	UFUNCTION()
	void HandleTerritoryOwnershipChanged(AIFTerritory* Territory, uint8 PreviousTeamId, uint8 NewTeamId);

	UFUNCTION()
	void HandleTerritoryCaptureProgressChanged(
		AIFTerritory* Territory,
		EIFTerritoryCaptureState NewState,
		uint8 CapturingTeamId,
		float Progress);

	UFUNCTION()
	void HandleGatherNodeDepleted(UIFGatherNodeComponent* DepletedNode, EIFResourceType ResourceType, FVector Location);

	UFUNCTION()
	void HandleWorkerBecameIdle(AIFWorker* Worker, uint8 TeamId);

	UFUNCTION()
	void HandleWorkerDiedEvent(AIFWorker* Worker, uint8 TeamId);

	UFUNCTION()
	void HandleWorkerAssignmentFailed(AIFWorker* Worker, uint8 TeamId, UIFGatherNodeComponent* Node);

	UFUNCTION()
	void HandleUnitRecruited(uint8 TeamId, EIFRecruitUnitType UnitType, AIFBaseCharacter* SpawnedUnit);

	void RequestEconomyReevaluation();
	void BuildEconomySnapshot(
		const FIFCommanderBattlefieldSnapshot& MilitarySnapshot,
		FIFCommanderEconomySnapshot& OutSnapshot) const;
	void EvaluateAndExecuteEconomy(const FIFCommanderBattlefieldSnapshot& MilitarySnapshot);
	bool TryBuildEconomicStructure(EIFStructureType StructureType, const FIFCommanderEconomySnapshot& Snapshot);

	FIFCommanderStrategyConfig BuildStrategyConfig() const;
	void BuildBattlefieldSnapshot(
		UIFFormationSubsystem& FormationSubsystem,
		FIFCommanderBattlefieldSnapshot& OutSnapshot) const;

	bool EnsureMainOrderGroup(
		UIFFormationSubsystem& FormationSubsystem,
		const TArray<AIFSoldierCharacter*>& AliveDuskSoldiers,
		EIFTacticalFormationType DefaultFormation);

	AIFStructure* FindBlockingStructureForMainGroup(
		const FVector& GroupCentroid,
		const FVector& GoalLocation,
		const AIFStructure* ExcludedStructure = nullptr) const;

	void SyncCommanderBlackboardObjective(const FIFCommanderStrategicPlan& Plan, bool bPlanChanged);

	void ExecuteCurrentPlan(
		UIFFormationSubsystem& FormationSubsystem,
		const FIFCommanderBattlefieldSnapshot& Snapshot);

	void DispatchGroupAttackIfNeeded(
		UIFFormationSubsystem& FormationSubsystem,
		const FIFCommanderBattlefieldSnapshot& Snapshot,
		AActor* TargetActor,
		EIFTacticalFormationType Formation,
		bool bIsBreachRecovery);

	void DispatchGroupMoveIfNeeded(
		UIFFormationSubsystem& FormationSubsystem,
		const FIFCommanderBattlefieldSnapshot& Snapshot,
		const FVector& Destination,
		const FVector& ForwardDir,
		EIFTacticalFormationType Formation);

	void DispatchGroupHoldIfNeeded(
		UIFFormationSubsystem& FormationSubsystem,
		const FIFCommanderBattlefieldSnapshot& Snapshot);

	FTimerHandle StrategicDecisionTimerHandle;
	FTimerHandle EmergencyReevalTimerHandle;
	FTimerHandle EconomyReevalTimerHandle;

	FIFCommanderStrategicPlan CurrentPlan;
	FIFCommanderDispatchedOrder LastDispatchedOrder;
	TWeakObjectPtr<AIFStructure> ActiveBreachTarget;

	TArray<TWeakObjectPtr<AIFTerritory>> BoundTerritories;
	TArray<TWeakObjectPtr<UIFHealthComponent>> BoundKeepHealthComponents;

	int32 MainGroupId = INDEX_NONE;
	double MatchStartTimeSeconds = -1.0;
	double LastEmergencyEvalTimeSeconds = -1000.0;
	double LastEconomyEvalTimeSeconds = -1000.0;
	float CachedEconomicExpansionBonus = 0.f;
	FVector LastBlackboardObjectiveLocation = FVector::ZeroVector;
	bool bHasBlackboardObjective = false;
	bool bBlockedFallbackActive = false;
	bool bBoundEconomySubsystems = false;
};
