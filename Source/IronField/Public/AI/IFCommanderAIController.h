#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "AI/Commander/IFCommanderEconomyPlanner.h"
#include "AI/Commander/IFCommanderPersonalityDataAsset.h"
#include "AI/Commander/IFCommanderSnapshot.h"
#include "AI/Commander/IFCommanderUtilityBrain.h"
#include "IFCommanderAIController.generated.h"

class AActor;
class AIFCommanderCharacter;
class AIFGateDoor;
class AIFSiegeTower;
class AIFStructure;
class AIFUnitCharacter;
struct FStreamableHandle;
struct FVisualLogEntry;

/**
 * Thin zero-tick Commander AI orchestrator:
 * - Staggered MacroEvalInterval timer (+1.0s team phase offset) + throttled OnAnyStructureDamaged interrupt.
 * - Runs FIFCommanderSnapshotBuilder -> FIFCommanderUtilityBrain -> FIFCommanderEconomyPlanner.
 * - Dispatches all squad and siege orders through UIFSquadCommandSubsystem::DispatchOrder.
 * - Drives Hero personal combat with Schmitt-trigger retreat (30% / 70% / 15% emergency / <35% Keep Last Stand).
 */
UCLASS()
class IRONFIELD_API AIFCommanderAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFCommanderAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	void HandleCommanderDied();
	void DeactivateCommanderAI();
	void NotifyFriendlyUnitUnderRangedFire(AActor* DamagedActor, AActor* AttackerActor);

	EIFCommanderIntent GetCommittedIntent() const { return LastDecision.ActiveIntent; }
	const FIFCommanderBrainDecision& GetLastBrainDecision() const { return LastDecision; }
	EIFCommanderPersonalityPreset GetActivePersonalityPreset() const { return ActivePersonalityPreset; }
	FString GetActiveBuildGoalSummary() const;
	bool IsCommanderRetreating() const { return bCommanderRetreating; }
	bool IsCommanderInLastStand() const { return bCommanderInLastStand; }

#if ENABLE_VISUAL_LOG
	virtual void GrabDebugSnapshot(FVisualLogEntry* Snapshot) const override;
#endif

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	/** Enables Commander AI utility brain, base building, recruitment, and tactical squad/hero control. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	bool bEnableCommanderAI = true;

	/** Preset used when randomization is disabled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	EIFCommanderPersonalityPreset DefaultPersonalityPreset = EIFCommanderPersonalityPreset::Balanced;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy")
	bool bRandomizePersonalityPerMatch = true;

	/** Preserved legacy reference slot so existing Blueprints load without warnings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	TObjectPtr<UIFCommanderPersonalityDataAsset> PersonalityAsset;

private:
	struct FCriticalDamageSample
	{
		double TimeSeconds = 0.0;
		float DamageRatio = 0.f;
	};

	UFUNCTION()
	void HandleSiegeRampNavReady(AIFSiegeTower* SiegeTower);

	void StartMacroTimer();
	void StopMacroTimer();
	void StartHeroCombatTimer();
	void StopHeroCombatTimer();
	void BindEvents();
	void UnbindEvents();

	void TickMacroStrategy();
	void TickHeroTactics();
	void EvaluateMacroStrategy(bool bEventTriggered);

	void HandleStructureDamaged(AIFStructure* Structure, AActor* InstigatorActor, float DamageAmount);
	void HandleCommanderRespawned(AIFCommanderCharacter* RespawnedCommander);
	void RequestThrottledDamageEval();

	float ComputeRecentCriticalDamageRatio(double NowSeconds) const;
	void DispatchSquadAndSiegeOrders(const FIFCommanderSnapshot& Snapshot, EIFCommanderIntent Intent);
	void BindTrackedSiegeTowers(const TArray<class AIFSiegeEngine*>& FriendlyEngines);
	void UpdateDynamicGateControls();

	FTimerHandle MacroTimerHandle;
	FTimerHandle DamageReevalTimerHandle;
	FTimerHandle HeroCombatTimerHandle;

	FDelegateHandle StructureDamagedHandle;
	FDelegateHandle CommanderRespawnedHandle;
	TWeakObjectPtr<AIFCommanderCharacter> BoundCommanderCharacter;
	TSharedPtr<FStreamableHandle> CatalogPreloadHandle;
	TSet<TWeakObjectPtr<AIFSiegeTower>> BoundSiegeTowers;

	FIFCommanderBrainDecision LastDecision;
	FIFCommanderEconomyPlanner EconomyPlanner;
	EIFCommanderPersonalityPreset ActivePersonalityPreset = EIFCommanderPersonalityPreset::Balanced;

	TArray<FCriticalDamageSample> RecentDamageSamples;
	TMap<TWeakObjectPtr<AIFGateDoor>, double> GateLastToggleTimes;

	FVector CurrentObjectiveLocation = FVector::ZeroVector;
	bool bHasObjectiveLocation = false;
	FVector LastHeroMoveGoal = FVector::ZeroVector;
	bool bHasHeroMoveGoal = false;
	bool bCommanderRetreating = false;
	bool bCommanderInLastStand = false;

	double MatchStartTimeSeconds = -1.0;
	double LastDamageEvalTimeSeconds = -1000.0;
	double LastRetreatStartTimeSeconds = -1000.0;
	double LastResumeTimeSeconds = -1000.0;
};
