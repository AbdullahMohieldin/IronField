#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "AI/Commander/IFFortressTemplateDataAsset.h"
#include "AI/Commander/IFCommanderStrategy.h"
#include "Math/RandomStream.h"
#include "IFCommanderAIController.generated.h"

struct FStreamableHandle;
class AActor;
class AIFCommanderCharacter;
class AIFGateDoor;
class AIFStructure;
class AIFUnitCharacter;
class UIFCommanderPersonalityDataAsset;

/**
 * Commander AI controller (Stage 3a Brain + Stage 3b Base Builder + Stage 3c Squad Tactics & Hero Combat):
 * - Zero idle tick; runs utility scoring on a configurable timer (~3.0s) plus throttled event delegates.
 * - Executes base building (Barracks, Expand, Fortify), army recruitment, and Escort/Main squad orders
 *   via UIFSquadCommandSubsystem, plus bounded hero combat with retreat hysteresis and Last Stand.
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

	EIFCommanderIntent GetCommittedIntent() const { return CurrentDecision.Intent; }

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	/** Enables Commander AI utility brain, base building, recruitment, and tactical squad/hero control. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	bool bEnableCommanderAI = true;

	/** Preset used when there is no personality asset and randomization is disabled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	EIFCommanderPersonalityPreset DefaultPersonalityPreset = EIFCommanderPersonalityPreset::Balanced;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy")
	bool bRandomizePersonalityPerMatch = true;

	/** Optional personality/tuning asset; DefaultPersonalityPreset C++ defaults apply when unset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	TObjectPtr<UIFCommanderPersonalityDataAsset> PersonalityAsset;

private:
	FGenericTeamId GetMyTeamId() const { return GetGenericTeamId(); }
	uint8 GetMyTeamIdRaw() const { return GetGenericTeamId().GetId(); }

	struct FCriticalDamageSample
	{
		double TimeSeconds = 0.0;
		float DamageRatio = 0.f;
	};

	struct FDefensiveSectorSample
	{
		double TimeSeconds = 0.0;
		bool bIsMidfield = false;
		EIFBaseSector Sector = EIFBaseSector::Front;
		float Heat = 0.f;
	};

	enum class EObjectivePurpose : uint8
	{
		March,
		CaptureNeutral,
		DefendInsideWalls,
		InterceptBaseThreat
	};

	struct FIFCommanderTacticalObjective
	{
		FVector Location = FVector::ZeroVector;
		TWeakObjectPtr<AActor> TargetActor;
		FString TargetLabel = TEXT("Staging");
		FString ReasonTag = TEXT("BaseFrontStaging");
		EObjectivePurpose Purpose = EObjectivePurpose::March;
		bool bValid = false;
	};

	struct FIFCommanderTacticalPlan
	{
		FIFCommanderTacticalObjective Primary;
		FIFCommanderTacticalObjective Raid;
		int32 RaidDesiredUnits = 0;
		float MidfieldUtility = 0.f;
		float HomeUtility = 0.f;
	};

	void StartStrategicTimer();
	void StopStrategicTimer();
	void StartHeroCombatTimer();
	void StopHeroCombatTimer();

	void TickStrategicDecision();
	void TickHeroTactics();
	void EvaluateAndExecuteStrategy(bool bEventTriggered);
	void RequestThrottledDamageEvaluation();

	void BindStrategicEvents();
	void UnbindStrategicEvents();

	void HandleStructureDamaged(AIFStructure* Structure, AActor* InstigatorActor, float DamageAmount);
	void HandleCommanderRespawned(AIFCommanderCharacter* RespawnedCommander);

	FIFCommanderStrategyConfig BuildStrategyConfig() const;
	void BuildBoardSnapshot(FIFCommanderBoardSnapshot& OutSnapshot, const FIFCommanderStrategyConfig& Config) const;
	bool TryExecuteRecruitment(const FIFCommanderBoardSnapshot& Snapshot, const FIFCommanderStrategyConfig& Config);

	FIFCommanderTacticalPlan ResolveTacticalPlan(
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		int32 AvailableUnitCount,
		bool bHasAliveCommander) const;
	void DispatchSquadTactics(
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		const FIFCommanderTacticalPlan& Plan);

	void PruneDamageSamples(double NowSeconds, float WindowSeconds);
	float ComputeRecentCriticalDamageRatio(double NowSeconds, float WindowSeconds) const;
	void LogBuildFailureThrottled(double NowSeconds, const TCHAR* IntentLabel, const FString& FailureReason);
	int32 CountAliveEnemyFortifications() const;
	void UpdateAssaultOutcomeTracking(const FIFCommanderBoardSnapshot& Snapshot, const FIFCommanderStrategyConfig& Config);
	void UpdateDynamicGateControls();

	FTimerHandle StrategicDecisionTimerHandle;
	FTimerHandle DamageReevalTimerHandle;
	FTimerHandle HeroCombatTimerHandle;

	FDelegateHandle StructureDamagedDelegateHandle;
	FDelegateHandle CommanderRespawnedDelegateHandle;
	TWeakObjectPtr<AIFCommanderCharacter> BoundCommanderCharacter;
	TSharedPtr<FStreamableHandle> BuilderPreloadHandle;

	FIFCommanderDecision CurrentDecision;
	FRandomStream DecisionRandomStream;
	float FieldOpportunityBias = 0.f;
	EIFCommanderPersonalityPreset ActivePersonalityPreset = EIFCommanderPersonalityPreset::Balanced;
	bool bLoggedOpeningDecision = false;
	TArray<FCriticalDamageSample> RecentCriticalDamageSamples;
	TArray<FDefensiveSectorSample> RecentSectorDamageSamples;
	TMap<TWeakObjectPtr<AIFGateDoor>, double> GateLastToggleTimeSeconds;

	// Stage 3c Squad Dispatch & Hero State
	TArray<TWeakObjectPtr<AIFUnitCharacter>> LastEscortUnits;
	EIFCommanderIntent LastDispatchedIntent = EIFCommanderIntent::None;
	FVector LastDispatchedObjectiveLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> LastDispatchedTargetActor;
	EObjectivePurpose LastDispatchedPurpose = EObjectivePurpose::March;
	FVector LastDispatchedRaidLoc = FVector::ZeroVector;
	TWeakObjectPtr<AActor> LastDispatchedRaidActor;
	int32 LastDispatchedRaidCount = -1;
	int32 LastDispatchedMainCount = -1;
	bool bForceEscortRefresh = false;

	FVector CurrentObjectiveLocation = FVector::ZeroVector;
	bool bHasObjectiveLocation = false;
	bool bCommanderRetreating = false;
	bool bCommanderInLastStand = false;
	FVector LastHeroMoveGoal = FVector::ZeroVector;
	bool bHasHeroMoveGoal = false;

	double MatchStartTimeSeconds = -1.0;
	double LastRetreatStartTimeSeconds = -1000.0;
	double LastResumeTimeSeconds = -1000.0;
	double LastDamageEvalTimeSeconds = -1000.0;
	double LastBuildFailureLogTimeSeconds = -1000.0;
	double ExpandBackoffUntilSeconds = -1000.0;
	double FortifyBackoffUntilSeconds = -1000.0;

	// Adaptive siege memory (Issue 3): escalates wave size after repelled assaults against walled bases.
	int32 ConsecutiveFailedAssaults = 0;
	int32 ActiveAssaultWavePeakUnits = 0;
	int32 ActiveAssaultEnemyDefenseCount = 0;
	bool bActiveAssaultWaveCommitted = false;
	bool bHoldingInsideWalls = false;
	double LastAssaultWaveStartSeconds = -1000.0;
	double LastAssaultFailureTimeSeconds = -1000.0;
	double LastHarassmentResponseTimeSeconds = -1000.0;
};
