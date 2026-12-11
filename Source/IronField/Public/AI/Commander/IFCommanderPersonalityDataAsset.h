#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFCommanderPersonalityDataAsset.generated.h"

class UIFArmyFormationTemplateDataAsset;
class UIFFortressTemplateDataAsset;

UENUM(BlueprintType)
enum class EIFCommanderPersonalityPreset : uint8
{
	Balanced   UMETA(DisplayName = "Balanced"),
	Aggressive UMETA(DisplayName = "Aggressive"),
	Defensive  UMETA(DisplayName = "Defensive")
};

/**
 * Tuning and personality weights for the Enemy Commander AI utility brain.
 * Safe C++ defaults apply if no DataAsset is assigned on AIFCommanderAIController.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFCommanderPersonalityDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UIFCommanderPersonalityDataAsset();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	UFUNCTION(BlueprintPure, Category = "IronField|Commander|Personality")
	FString GetPresetLabel() const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Commander|Personality")
	void ApplyPresetDefaults(EIFCommanderPersonalityPreset InPreset);

	/** High-level strategic temperament used to select default weights and fortress templates. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Personality")
	EIFCommanderPersonalityPreset PersonalityPreset = EIFCommanderPersonalityPreset::Balanced;

	/** Utility multiplier for capturing neutral territories and building economy structures. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float ExpandWeight = 1.0f;

	/** Utility multiplier for constructing fortress walls, gates, and guard towers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float FortifyWeight = 1.0f;

	/** Utility multiplier for training combat soldiers at Barracks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float RecruitWeight = 1.15f;

	/** Utility multiplier for rallying defenders to protect threatened territories and structures. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float DefendWeight = 1.25f;

	/** Utility multiplier for escorting the Enemy Commander during contested pushes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float EscortWeight = 0.85f;

	/** Utility multiplier for launching full-army siege assaults against enemy territories. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Utility Weights", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float AssaultWeight = 1.0f;

	/** Hard cap on total living soldiers the Commander AI will recruit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "8", ClampMax = "60"))
	int32 MaxArmySize = 40;

	/** Desired standing army size before prioritizing assaults over recruitment. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "1", ClampMax = "40"))
	int32 TargetArmySize = 12;

	/** Minimum living soldiers required before assigning an escort squad to the Commander. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "1", ClampMax = "20"))
	int32 MinEscortArmySize = 3;

	/** Minimum living soldiers required before launching a coordinated siege assault. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "1", ClampMax = "30"))
	int32 MinAssaultArmySize = 6;

	/** Maximum simultaneous pending recruit slots queued across all Barracks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "1", ClampMax = "10"))
	int32 MaxSimultaneousRecruitQueue = 3;

	/** Target number of Supply Bays and Power Extractors before slowing economic expansion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "0", ClampMax = "16"))
	int32 TargetEconomyStructureCount = 4;

	/** Target number of perimeter fortification pieces (walls, corners, gates, towers). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "0", ClampMax = "55"))
	int32 TargetDefenseStructureCount = 30;

	/** Maximum number of Barracks the Commander AI will construct. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army & Base Targets", meta = (ClampMin = "1", ClampMax = "6"))
	int32 MaxBarracksCount = 2;

	/** Visual fortress templates available to this Commander for Home and Midfield territories. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Fortify")
	TArray<TObjectPtr<UIFFortressTemplateDataAsset>> FortressTemplates;

	/** Target fraction of standing army composed of Soldiers (Melee; 0-1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SoldierTargetRatio = 0.35f;

	/** Target fraction of standing army composed of Brutes (Heavy Melee; 0-1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BruteTargetRatio = 0.20f;

	/** Target fraction of standing army composed of Marksmen (Ranged; 0-1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MarksmanTargetRatio = 0.30f;

	/** Target fraction of standing army composed of Siege units (Artillery; 0-1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SiegeTargetRatio = 0.15f;

	/** Optional DataAsset defining the Siege Line army formation (falls back to C++ defaults if unset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition")
	TObjectPtr<UIFArmyFormationTemplateDataAsset> SiegeLineFormationTemplate;

	/** Optional DataAsset defining the Vanguard Push army formation (falls back to C++ defaults if unset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition")
	TObjectPtr<UIFArmyFormationTemplateDataAsset> VanguardPushFormationTemplate;

	/** Optional DataAsset defining the Defensive Hold army formation (falls back to C++ defaults if unset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Army Composition")
	TObjectPtr<UIFArmyFormationTemplateDataAsset> DefensiveHoldFormationTemplate;

	/** Minimum Supplies kept in reserve for emergencies before discretionary spending. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Resources", meta = (ClampMin = "0"))
	int32 SuppliesReserve = 25;

	/** Minimum Power kept in reserve for emergencies before discretionary spending. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Resources", meta = (ClampMin = "0"))
	int32 PowerReserve = 20;

	/** Number of soldiers assigned to the Commander's personal escort group. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Tactics", meta = (ClampMin = "0", ClampMax = "8"))
	int32 EscortUnitCount = 2;

	/** Default formation shape used for main army maneuvers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Tactics")
	EIFTacticalFormationType PreferredMainFormation = EIFTacticalFormationType::Line;

	/** Default formation shape used for the Commander's escort squad. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Tactics")
	EIFTacticalFormationType PreferredEscortFormation = EIFTacticalFormationType::Line;

	/** Health fraction below which the Enemy Commander retreats to friendly territory to heal (0.30 = 30% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.05", ClampMax = "0.80", DisplayName = "Retreat Health Fraction (0-1)"))
	float RetreatHealthPercent = 0.30f;

	/** Health fraction the Commander must recover before re-entering combat (0.70 = 70% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.20", ClampMax = "0.99", DisplayName = "Resume Health Fraction (0-1)"))
	float ResumeHealthPercent = 0.70f;

	/** Critical HP floor: at or below this fraction the Commander always retreats when a hostile is nearby (0.15 = 15% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.05", ClampMax = "0.50", DisplayName = "Emergency Retreat Fraction (0-1)"))
	float EmergencyRetreatHealthPercent = 0.15f;

	/** Enemy-duelist HP fraction below which the fight is considered finishable, so the Commander commits instead of retreating (0.30 = 30% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.05", ClampMax = "0.80", DisplayName = "Finishable Target Fraction (0-1)"))
	float FinishableTargetHealthPercent = 0.30f;

	/** Seconds a retreat must last before resuming, and the standard-band re-retreat lockout after resuming (anti ping-pong). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.0", ClampMax = "30.0", DisplayName = "Retreat Cooldown (s)"))
	float RetreatCooldownSeconds = 6.0f;

	/** How recently the Commander must have taken damage to count as under active focus fire (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.25", ClampMax = "5.0", DisplayName = "Recent Damage Window (s)"))
	float RecentDamageWindowSeconds = 1.5f;

	/** Keep health fraction below which the Commander refuses to retreat and fights to the death (0.35 = 35% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.05", ClampMax = "0.80", DisplayName = "Last Stand Keep HP Fraction (0-1)"))
	float LastStandKeepHealthPercent = 0.35f;

	/** Distance at which the Commander actively engages nearby hostile units in melee (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "300.0", ClampMax = "3000.0", DisplayName = "Hero Engage Radius (cm)"))
	float HeroEngageRadiusCm = 900.f;

	/** Evaluation cadence for the Commander's strategic utility brain (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "0.5", ClampMax = "15.0", DisplayName = "Decision Interval (s)"))
	float DecisionIntervalSeconds = 3.0f;

	/** Minimum time a chosen strategic intent is held before switching (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "0.0", ClampMax = "20.0", DisplayName = "Min Intent Hold (s)"))
	float MinHoldSeconds = 4.0f;

	/** Duration of normal commitment hysteresis favoring the active intent (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "1.0", ClampMax = "60.0", DisplayName = "Commitment Duration (s)"))
	float CommitmentDurationSeconds = 10.0f;

	/** Score ratio a competing intent must exceed to interrupt an active commitment early. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "1.05", ClampMax = "3.0"))
	float UrgentOverrideMultiplier = 1.4f;

	/** Minimum absolute score lead required alongside UrgentOverrideMultiplier to interrupt early. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "0.05", ClampMax = "2.0"))
	float UrgentOverrideDelta = 0.35f;

	/** Opening match duration where early expansion and fortification are favored over premature rushes (seconds). */

	/** Cooldown between event-driven threat re-evaluations triggered by structure damage (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Timing", meta = (ClampMin = "0.25", ClampMax = "10.0", DisplayName = "Damage Re-Eval Cooldown (s)"))
	float StructureDamageCooldownSeconds = 2.0f;

	/** Radius around friendly Keeps and territories scanned for hostile threats (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Threat", meta = (ClampMin = "400.0", ClampMax = "6000.0", DisplayName = "Local Threat Radius (cm)"))
	float LocalThreatRadiusCm = 1600.f;

	/** Structure health fraction below which it is flagged as critically damaged (0.80 = 80% HP). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Threat", meta = (ClampMin = "0.1", ClampMax = "0.99"))
	float CriticalStructureHealthThreshold = 0.80f;

	/** Rolling window used to detect burst siege damage on critical structures (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Threat", meta = (ClampMin = "1.0", ClampMax = "15.0", DisplayName = "Rapid Damage Window (s)"))
	float RapidDamageWindowSeconds = 4.0f;

	/** Fraction of max health lost within RapidDamageWindowSeconds that triggers urgent defense (0.12 = 12%). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Threat", meta = (ClampMin = "0.02", ClampMax = "0.5"))
	float RapidDamageThresholdRatio = 0.12f;

	/** Update cadence for the Commander's tactical hero combat service (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Hero Combat", meta = (ClampMin = "0.20", ClampMax = "2.0", DisplayName = "Hero Combat Tick Interval (s)"))
	float HeroCombatTickIntervalSeconds = 0.40f;

	/** Small random tie-breaking noise added to utility scores (0 = fully deterministic). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Random", meta = (ClampMin = "0.0", ClampMax = "0.25"))
	float ScoreRandomJitter = 0.06f;

	/** When true, seeds the Commander's RNG with RandomSeed for repeatable playtests. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Random")
	bool bUseFixedRandomSeed = true;

	/** Fixed RNG seed used when bUseFixedRandomSeed is enabled. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Commander|Random", meta = (EditCondition = "bUseFixedRandomSeed"))
	int32 RandomSeed = 1337;
};
