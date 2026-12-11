#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "AI/Commander/IFCommanderPersonalityDataAsset.h"
#include "AI/Commander/IFFortressTemplateDataAsset.h"
#include "Economy/IFEconomyTypes.h"
#include "Math/RandomStream.h"

/**
 * High-level strategic intents evaluated by the Commander AI utility brain.
 */
enum class EIFCommanderIntent : uint8
{
	None,
	Expand,
	Fortify,
	Recruit,
	Defend,
	Escort,
	Assault
};

struct IRONFIELD_API FIFCommanderStrategyConfig
{
	EIFCommanderPersonalityPreset PersonalityPreset = EIFCommanderPersonalityPreset::Balanced;
	FString PersonalityLabel = TEXT("Balanced");

	float ExpandWeight = 1.0f;
	float FortifyWeight = 1.0f;
	float RecruitWeight = 1.15f;
	float DefendWeight = 1.25f;
	float EscortWeight = 0.85f;
	float AssaultWeight = 1.0f;

	int32 MaxArmySize = 40;
	int32 TargetArmySize = 14;
	int32 MinEscortArmySize = 3;
	int32 MinAssaultArmySize = 6;
	int32 MaxSimultaneousRecruitQueue = 3;
	int32 TargetEconomyStructureCount = 5;
	int32 TargetDefenseStructureCount = 30;
	int32 MaxBarracksCount = 2;
	TArray<TObjectPtr<UIFFortressTemplateDataAsset>> FortressTemplates;

	float SoldierTargetRatio = 0.35f;
	float BruteTargetRatio = 0.20f;
	float MarksmanTargetRatio = 0.30f;
	float SiegeTargetRatio = 0.15f;
	TObjectPtr<UIFArmyFormationTemplateDataAsset> SiegeLineFormationTemplate;
	TObjectPtr<UIFArmyFormationTemplateDataAsset> VanguardPushFormationTemplate;
	TObjectPtr<UIFArmyFormationTemplateDataAsset> DefensiveHoldFormationTemplate;

	int32 SuppliesReserve = 20;
	int32 PowerReserve = 15;

	float DecisionIntervalSeconds = 3.0f;
	float MinHoldSeconds = 4.0f;
	float CommitmentDurationSeconds = 10.0f;
	float UrgentOverrideMultiplier = 1.4f;
	float UrgentOverrideDelta = 0.35f;
	float StructureDamageCooldownSeconds = 2.0f;

	float LocalThreatRadiusCm = 1600.f;
	float CriticalStructureHealthThreshold = 0.80f;
	float RapidDamageWindowSeconds = 4.0f;
	float RapidDamageThresholdRatio = 0.12f;

	float ScoreRandomJitter = 0.06f;
	bool bUseFixedRandomSeed = true;
	int32 RandomSeed = 1337;

	int32 EscortUnitCount = 2;
	EIFTacticalFormationType PreferredMainFormation = EIFTacticalFormationType::Line;
	EIFTacticalFormationType PreferredEscortFormation = EIFTacticalFormationType::Line;
	float RetreatHealthPercent = 0.30f;
	float ResumeHealthPercent = 0.70f;
	float EmergencyRetreatHealthPercent = 0.15f;
	float FinishableTargetHealthPercent = 0.30f;
	float RetreatCooldownSeconds = 6.0f;
	float RecentDamageWindowSeconds = 1.5f;
	float LastStandKeepHealthPercent = 0.35f;
	float HeroEngageRadiusCm = 900.f;
	float HeroCombatTickIntervalSeconds = 0.40f;

	static FIFCommanderStrategyConfig FromPersonality(const UIFCommanderPersonalityDataAsset* Personality);
	static FIFCommanderStrategyConfig FromPreset(EIFCommanderPersonalityPreset Preset);
	float GetWeightForIntent(EIFCommanderIntent Intent) const;
};

struct IRONFIELD_API FIFCommanderBoardSnapshot
{
	double WorldTimeSeconds = 0.0;
	double MatchElapsedSeconds = 0.0;

	/** Faction this snapshot describes (the possessing Commander's team). */
	FGenericTeamId TeamId = FGenericTeamId::NoTeam;

	// Friendly Economy
	int32 Supplies = 0;
	int32 Power = 0;
	int32 NetSuppliesPerCycle = 0;
	int32 NetPowerPerCycle = 0;
	FIFResourceBundle CombatUnitRecruitCost;

	// Friendly Structures & Territory (build-goal counts include UnderConstruction)
	int32 FriendlyKeepCount = 0;
	int32 FriendlyBarracksCount = 0;
	int32 FriendlyActiveBarracksCount = 0;
	int32 FriendlyActiveGuardTowerCount = 0;
	int32 FriendlyHomeBarracksCount = 0;
	int32 FriendlyMidBarracksCount = 0;
	int32 FriendlySupplyBayCount = 0;
	int32 FriendlyPowerExtractorCount = 0;
	int32 FriendlyDefenseStructureCount = 0;
	int32 FriendlyOwnedTerritories = 0;
	int32 NeutralTerritoryCount = 0;
	int32 UnitSuppliesUpkeepPerCycle = 3;
	bool bIsTeamStarving = false;
	bool bHasAvailableEconomyPad = false;
	float HomeFrontThreatHeat = 0.f;
	float HomeLeftThreatHeat = 0.f;
	float HomeRightThreatHeat = 0.f;
	float HomeRearThreatHeat = 0.f;
	float MidThreatHeat = 0.f;
	bool bHasCapturedMidTerritory = false;
	bool bHasCapturedMidTerritoryNeedingKeep = false;
	bool bHasFriendlyPresenceInMidTerritory = false;
	bool bMidTerritoryNeedsBuildOrFortify = false;
	bool bFortressHasGateAndTowers = false;
	EIFCommanderPersonalityPreset ActivePersonalityPreset = EIFCommanderPersonalityPreset::Balanced;

	// Adaptive siege scaling from assault history
	int32 ConsecutiveFailedAssaults = 0;
	int32 EffectiveMinAssaultArmySize = 6;
	int32 AdaptiveTargetArmySize = 14;
	bool bEnemyPerimeterFortified = false;

	// Forces
	int32 FriendlyCombatUnits = 0;
	int32 FriendlyMeleeUnits = 0;
	int32 FriendlyBruteUnits = 0;
	int32 FriendlyMarksmanUnits = 0;
	int32 FriendlySiegeUnits = 0;
	int32 QueuedCombatUnits = 0;
	int32 QueuedMeleeUnits = 0;
	int32 QueuedBruteUnits = 0;
	int32 QueuedMarksmanUnits = 0;
	int32 QueuedSiegeUnits = 0;
	int32 EnemyCombatants = 0;
	int32 EnemyMeleeUnits = 0;
	int32 EnemyBruteUnits = 0;
	int32 EnemyMarksmanUnits = 0;
	int32 EnemySiegeUnits = 0;
	bool bCommanderAlive = false;
	float CommanderHealthPercent = 1.f;
	bool bHasEnemyKeep = false;

	// Local Threat Around Friendly Territory / Keep / Structures
	int32 LocalAttackerCount = 0;
	int32 LocalDefenderCount = 0;
	float FriendlyKeepHealthPercent = 1.f;
	float LowestCriticalStructureHealthPercent = 1.f;
	float CriticalStructureRecentDamageRatio = 0.f;
	bool bAnyFriendlyTerritoryContested = false;

	// Build-site backoff flags (prevents Expand/Fortify from looping when no valid site is available)
	bool bExpandOnBackoff = false;
	bool bFortifyOnBackoff = false;
};

struct IRONFIELD_API FIFCommanderIntentScore
{
	EIFCommanderIntent Intent = EIFCommanderIntent::None;
	float RawScore = 0.f;
	float WeightedScore = 0.f;
	FString Reason;
};

struct IRONFIELD_API FIFCommanderDecision
{
	EIFCommanderIntent Intent = EIFCommanderIntent::None;
	float Score = 0.f;
	double StartedTimeSeconds = -1000.0;
	double WindowStartTimeSeconds = -1000.0;
	FString Reason;
	bool bIntentChanged = false;
	bool bWasUrgentOverride = false;

	void Reset()
	{
		Intent = EIFCommanderIntent::None;
		Score = 0.f;
		StartedTimeSeconds = -1000.0;
		WindowStartTimeSeconds = -1000.0;
		Reason.Reset();
		bIntentChanged = false;
		bWasUrgentOverride = false;
	}

	bool IsValid() const
	{
		return Intent != EIFCommanderIntent::None;
	}
};

class IRONFIELD_API FIFCommanderStrategicEvaluator
{
public:
	static const TCHAR* IntentToString(EIFCommanderIntent Intent);

	static FIFCommanderIntentScore ScoreIntent(
		EIFCommanderIntent Intent,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		FRandomStream& RandStream);

	static FIFCommanderDecision Evaluate(
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderDecision& CurrentDecision,
		const FIFCommanderStrategyConfig& Config,
		FRandomStream& RandStream,
		bool bEventTriggered = false);
};
