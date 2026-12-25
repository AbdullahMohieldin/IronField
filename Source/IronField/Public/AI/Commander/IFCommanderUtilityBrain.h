#pragma once

#include "CoreMinimal.h"
#include "AI/Commander/IFCommanderPersonalityDataAsset.h"
#include "AI/Commander/IFCommanderSnapshot.h"

/**
 * 5 normalized military intents evaluated by FIFCommanderUtilityBrain.
 */
enum class EIFCommanderIntent : uint8
{
	None = 0,
	Expand,
	Defend,
	Assault,
	Siege,
	SmartRetreat
};

/**
 * Compact C++ preset tuning profile (Balanced / Aggressive / Defensive).
 */
struct IRONFIELD_API FIFCommanderPresetProfile
{
	EIFCommanderPersonalityPreset Preset = EIFCommanderPersonalityPreset::Balanced;
	FString Label = TEXT("Balanced");

	// Intent score multipliers
	float ExpandWeight = 1.0f;
	float DefendWeight = 1.15f;
	float AssaultWeight = 1.0f;
	float SiegeWeight = 1.05f;
	float SmartRetreatWeight = 1.0f;

	// Macro economy & military caps
	int32 TargetArmySize = 14;
	int32 MinAssaultArmySize = 6;
	int32 MaxArmySize = 36;
	int32 MaxBarracksCount = 2;
	int32 TargetEconomyStructureCount = 5;
	int32 MaxEcoStructuresPerTypePerKeep = 2;
	int32 MaxConcurrentUnderConstruction = 2;
	int32 TargetDefenseStructureCount = 12;
	int32 MaxActiveSiegeEngines = 2;

	// Target combined-arms composition ratios (sum ~= 1.0)
	float MeleeRatio = 0.35f;
	float BruteRatio = 0.20f;
	float MarksmanRatio = 0.30f;
	float SiegeRatio = 0.15f;
};

/**
 * 3-layer hysteresis parameters sourced from UIFCommanderPersonalityDataAsset (with UIFAISettings fallback).
 */
struct IRONFIELD_API FIFCommanderHysteresisConfig
{
	float IntentInertiaBonus = 0.15f;
	float MinIntentHoldSeconds = 5.0f;
	float UrgentOverrideMargin = 0.35f;
};

/**
 * All 5 normalized (0.0-1.0) utility scores produced on each evaluation.
 */
struct IRONFIELD_API FIFCommanderIntentScoreboard
{
	float Expand = 0.f;
	float Defend = 0.f;
	float Assault = 0.f;
	float Siege = 0.f;
	float SmartRetreat = 0.f;

	float GetScore(EIFCommanderIntent Intent) const
	{
		switch (Intent)
		{
		case EIFCommanderIntent::Expand:       return Expand;
		case EIFCommanderIntent::Defend:       return Defend;
		case EIFCommanderIntent::Assault:      return Assault;
		case EIFCommanderIntent::Siege:        return Siege;
		case EIFCommanderIntent::SmartRetreat: return SmartRetreat;
		default:                               return 0.f;
		}
	}
};

struct IRONFIELD_API FIFCommanderBrainDecision
{
	EIFCommanderIntent ActiveIntent = EIFCommanderIntent::None;
	float WinningScore = 0.f;
	FIFCommanderIntentScoreboard Scoreboard;
	double StartedTimeSeconds = -1000.0;
	float HoldElapsedSeconds = 0.f;
	FString ReasonTag;
	bool bIntentChanged = false;
	bool bWasUrgentOverride = false;

	void Reset()
	{
		ActiveIntent = EIFCommanderIntent::None;
		WinningScore = 0.f;
		Scoreboard = FIFCommanderIntentScoreboard();
		StartedTimeSeconds = -1000.0;
		HoldElapsedSeconds = 0.f;
		ReasonTag.Reset();
		bIntentChanged = false;
		bWasUrgentOverride = false;
	}

	bool IsValid() const { return ActiveIntent != EIFCommanderIntent::None; }
};

/**
 * Stateless pure-C++ military utility evaluator (zero UWorld* dependency).
 * Scores 5 normalized intents (Expand, Defend, Assault, Siege, SmartRetreat) with 3-layer hysteresis.
 */
class IRONFIELD_API FIFCommanderUtilityBrain
{
public:
	static const TCHAR* IntentToString(EIFCommanderIntent Intent);

	static FIFCommanderPresetProfile GetPresetProfile(EIFCommanderPersonalityPreset Preset);

	static FIFCommanderIntentScoreboard ScoreAllIntents(
		const FIFCommanderSnapshot& Snapshot,
		const FIFCommanderPresetProfile& Preset,
		TStaticArray<FString, 5>* OutReasonTags = nullptr);

	static FIFCommanderBrainDecision Evaluate(
		const FIFCommanderSnapshot& Snapshot,
		const FIFCommanderBrainDecision& PreviousDecision,
		const FIFCommanderPresetProfile& Preset,
		const FIFCommanderHysteresisConfig& Hysteresis,
		bool bEventTriggered = false);
};
