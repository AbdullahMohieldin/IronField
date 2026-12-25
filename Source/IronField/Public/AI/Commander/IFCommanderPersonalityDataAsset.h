#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "IFCommanderPersonalityDataAsset.generated.h"

struct FIFCommanderHysteresisConfig;
struct FIFCommanderPresetProfile;

UENUM(BlueprintType)
enum class EIFCommanderPersonalityPreset : uint8
{
	Balanced   UMETA(DisplayName = "Balanced"),
	Aggressive UMETA(DisplayName = "Aggressive"),
	Defensive  UMETA(DisplayName = "Defensive")
};

/**
 * Designer-authored strategic personality and macro tuning asset for AIFCommanderAIController.
 * When assigned on a Commander Blueprint, overrides the built-in C++ preset profile and hysteresis settings.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFCommanderPersonalityDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	FIFCommanderPresetProfile BuildProfile() const;
	FIFCommanderHysteresisConfig BuildHysteresisConfig() const;

	// Identity
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Identity", meta = (ToolTip = "Human-readable personality name shown in Visual Logger and Gameplay Debugger."))
	FString DisplayLabel = TEXT("Balanced");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Identity", meta = (ToolTip = "Base strategic archetype tag for this personality."))
	EIFCommanderPersonalityPreset PresetType = EIFCommanderPersonalityPreset::Balanced;

	// Intent Weights
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Intent Weights", meta = (ClampMin = "0.0", ClampMax = "3.0", ToolTip = "Multiplier applied to the Expand intent score."))
	float ExpandWeight = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Intent Weights", meta = (ClampMin = "0.0", ClampMax = "3.0", ToolTip = "Multiplier applied to the Defend intent score."))
	float DefendWeight = 1.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Intent Weights", meta = (ClampMin = "0.0", ClampMax = "3.0", ToolTip = "Multiplier applied to the Assault intent score."))
	float AssaultWeight = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Intent Weights", meta = (ClampMin = "0.0", ClampMax = "3.0", ToolTip = "Multiplier applied to the Siege intent score."))
	float SiegeWeight = 1.05f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Intent Weights", meta = (ClampMin = "0.0", ClampMax = "3.0", ToolTip = "Multiplier applied to the SmartRetreat intent score."))
	float SmartRetreatWeight = 1.0f;

	// Hysteresis
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Hysteresis", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Score bonus added to the active intent to prevent oscillation."))
	float IntentInertiaBonus = 0.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Hysteresis", meta = (ClampMin = "0.0", ClampMax = "60.0", ToolTip = "Minimum seconds an intent is held before non-urgent switches."))
	float MinIntentHoldSeconds = 5.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Hysteresis", meta = (ClampMin = "0.0", ClampMax = "2.0", ToolTip = "Score lead required for Defend/SmartRetreat to override the active hold timer."))
	float UrgentOverrideMargin = 0.35f;

	// Economy & Building Caps
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Economy & Building Caps", meta = (ClampMin = "0", ClampMax = "24", ToolTip = "Target total economy structures (Farms, Supply Bays, Power Extractors) per active Keep."))
	int32 TargetEconomyStructureCount = 5;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Economy & Building Caps", meta = (ClampMin = "1", ClampMax = "8", ToolTip = "Maximum economy structures of each type (Farm, Supply Bay, Power Extractor) allowed per active Keep."))
	int32 MaxEcoStructuresPerTypePerKeep = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Economy & Building Caps", meta = (ClampMin = "1", ClampMax = "10", ToolTip = "Maximum concurrent UnderConstruction structures allowed before pausing new non-Keep build goals."))
	int32 MaxConcurrentUnderConstruction = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Economy & Building Caps", meta = (ClampMin = "1", ClampMax = "8", ToolTip = "Maximum total Barracks the Commander AI will construct."))
	int32 MaxBarracksCount = 2;

	// Defense & Siege
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Defense & Siege", meta = (ClampMin = "0", ClampMax = "40", ToolTip = "Target total perimeter defense pieces (Gate, Guard Towers, Walls, Wall Stairs)."))
	int32 TargetDefenseStructureCount = 12;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Defense & Siege", meta = (ClampMin = "0", ClampMax = "6", ToolTip = "Maximum simultaneous field-built Battering Rams and Siege Towers."))
	int32 MaxActiveSiegeEngines = 2;

	// Army Composition
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "1", ClampMax = "60", ToolTip = "Desired standing army size before scaling back recruitment bias."))
	int32 TargetArmySize = 14;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "1", ClampMax = "40", ToolTip = "Minimum combat units required before committing to Assault or Siege."))
	int32 MinAssaultArmySize = 6;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "1", ClampMax = "80", ToolTip = "Hard cap on total living plus queued combat units."))
	int32 MaxArmySize = 36;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Target fraction of army composed of Melee soldiers."))
	float MeleeRatio = 0.35f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Target fraction of army composed of Heavy Melee brutes."))
	float BruteRatio = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Target fraction of army composed of Ranged marksmen."))
	float MarksmanRatio = 0.30f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|Army Composition", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Target fraction of army composed of Siege artillery units."))
	float SiegeRatio = 0.15f;
};
