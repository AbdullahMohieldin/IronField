#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Character/IFUnitCharacter.h"
#include "Economy/IFEconomyTypes.h"
#include "Engine/DataAsset.h"
#include "IFEconomyConfig.generated.h"

class AIFBaseCharacter;
class UIFStructureDataAsset;

UENUM(BlueprintType)
enum class EIFRecruitUnitType : uint8
{
	CombatUnit     UMETA(DisplayName = "Soldier (Melee)"),
	RangedUnit     UMETA(DisplayName = "Marksman (Ranged)"),
	HeavyMeleeUnit UMETA(DisplayName = "Brute (Heavy Melee)"),
	SiegeUnit      UMETA(DisplayName = "Siege (Artillery)"),
	WorkerUnit     UMETA(DisplayName = "Worker"),
	Custom         UMETA(DisplayName = "Custom Unit")
};

/**
 * Single source of truth for a recruitable unit type produced by Barracks.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFUnitProductionDefinition
{
	GENERATED_BODY()

	/** Stable internal identifier used by recruitment queues (e.g., "Soldier"). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FName UnitId = NAME_None;

	/** High-level role category used by AI and HUD shortcuts. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	EIFRecruitUnitType UnitType = EIFRecruitUnitType::Custom;

	/** Tactical unit role associated with this definition. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	EIFUnitRole UnitRole = EIFUnitRole::Melee;

	/** Player-facing unit name shown on Barracks recruitment buttons. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FText DisplayName;

	/** Supplies and Power spent immediately when queuing this unit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FIFResourceBundle Cost;

	/** Training time from queue start to unit spawn (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment", meta = (ClampMin = "0.5", DisplayName = "Production Duration (s)"))
	float ProductionDurationSeconds = 5.f;

	/** Supplies consumed per economy cycle by each living unit of this type (single source of truth). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment", meta = (ClampMin = "0", DisplayName = "Supplies Upkeep / Cycle"))
	int32 SuppliesUpkeepPerCycle = 3;

	/** Structure capability required to train this unit (Military = Barracks). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Recruitment")
	EIFProductionCapability RequiredCapability = EIFProductionCapability::Military;

	/** Extra horizontal standoff outside the producer footprint when spawning a trained unit (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Recruitment", meta = (ClampMin = "40.0", DisplayName = "Spawn Clearance Bonus (cm)"))
	float SpawnClearanceBonusCm = 120.f;

	/** Vertical capsule center offset above ground when spawning a trained unit (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Recruitment", meta = (ClampMin = "0.0", DisplayName = "Spawn Z Offset (cm)"))
	float SpawnZOffsetCm = 98.f;
};

/**
 * Central economy balance DataAsset for IronField's 2-resource (Supplies / Power) territory economy,
 * upkeep/starvation rules, and Barracks unit recruitment definitions.
 * Per-structure build costs live on each structure's UIFStructureDataAsset.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFEconomyConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:

	/** Starting Supplies granted equally to every active faction at match start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting Resources", meta = (ClampMin = "0"))
	int32 StartingSupplies = 250;

	/** Starting Power granted equally to every active faction at match start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting Resources", meta = (ClampMin = "0"))
	int32 StartingPower = 50;

	/** Starting Food granted equally to every active faction at match start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting Resources", meta = (ClampMin = "0"))
	int32 StartingFood = 150;

	/** Interval between economy income and unit upkeep ticks (seconds). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "1.0", DisplayName = "Economy Cycle Interval (s)"))
	float EconomyCycleIntervalSeconds = 5.f;

	/** Passive Supplies generated each cycle by a standing Keep. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "0"))
	int32 KeepBaseSuppliesPerCycle = 15;

	/** Passive Power generated each cycle by a standing Keep. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "0"))
	int32 KeepBasePowerPerCycle = 5;

	/** Passive Food generated each cycle by a standing Keep. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "0"))
	int32 KeepBaseFoodPerCycle = 18;

	/** Passive Supplies generated each cycle per owned territory. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "0"))
	int32 TerritorySuppliesPerCycle = 10;

	/** Passive Food generated each cycle per owned territory. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "0"))
	int32 TerritoryFoodPerCycle = 6;

	/** Base Supplies generated each cycle by a Supply Bay before any Bonus Pad multiplier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "1"))
	int32 SupplyBayBaseSuppliesPerCycle = 15;

	/** Base Power generated each cycle by a Power Extractor before any Bonus Pad multiplier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "1"))
	int32 PowerExtractorBasePowerPerCycle = 12;

	/** Base Food generated each cycle by a Farm before any Bonus Pad multiplier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "1"))
	int32 FarmBaseFoodPerCycle = 18;

	/** Default yield multiplier applied when an economy structure sits on a matching Bonus Pad (e.g., 1.50 = +50%). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Income Cycle", meta = (ClampMin = "1.0", DisplayName = "Default Bonus Pad Multiplier"))
	float DefaultBonusZoneMultiplier = 1.50f;

	/** Fraction of a structure's BuildCost refunded when demolished (0.5 = 50% refund). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Buildings", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "Demolish Refund Ratio (0-1)"))
	float DemolishRefundRatio = 0.5f;

	/** Single source of truth for all recruitable units, their costs, training times, and team Blueprints. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment")
	TArray<FIFUnitProductionDefinition> UnitProductionDefinitions;

	/** Number of builder Workers spawned around each active pre-placed faction Keep at match start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment", meta = (ClampMin = "0", DisplayName = "Starting Workers Per Keep"))
	int32 StartingWorkersPerKeep = 2;

	/** High background safety ceiling per team for 3-team FFA performance protection (not a UI Army Capacity cap). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment", meta = (ClampMin = "10"))
	int32 MaxUnitsPerTeamSafetyCap = 70;

	/** Supplies consumed per economy cycle by each living combat soldier. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0"))
	int32 CombatUnitSuppliesUpkeepPerCycle = 3;

	/** Max-health cap multiplier applied to starving units (0.7 = 70% max HP). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0.1", ClampMax = "1.0", DisplayName = "Starvation Max HP Multiplier"))
	float StarvationMaxHealthMultiplier = 0.7f;

	/** Melee damage multiplier applied to starving units (0.8 = 80% damage). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0.3", ClampMax = "1.0", DisplayName = "Starvation Damage Multiplier"))
	float StarvationDamageMultiplier = 0.80f;

	/** Movement speed multiplier applied to starving units (0.82 = 82% speed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0.3", ClampMax = "1.0", DisplayName = "Starvation Move Speed Multiplier"))
	float StarvationMoveSpeedMultiplier = 0.82f;

	/** Consecutive deficit cycles before starving units begin taking attrition damage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0", ClampMax = "10"))
	int32 StarvationGraceCycles = 2;

	/** Fraction of max health lost per cycle by starving units after grace cycles expire (0.08 = 8% HP/cycle). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep & Starvation", meta = (ClampMin = "0.0", ClampMax = "0.5", DisplayName = "Starvation Attrition Per Cycle (0-0.5)"))
	float StarvationAttritionPercentPerCycle = 0.08f;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	FIFResourceBundle GetStartingBundle() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	FIFResourceBundle GetStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData = nullptr) const;

	bool FindUnitProductionDefinition(FName UnitId, FIFUnitProductionDefinition& OutDefinition) const;
	void GetAllUnitProductionDefinitions(TArray<FIFUnitProductionDefinition>& OutDefinitions) const;
	static FName UnitTypeToId(EIFRecruitUnitType UnitType);
};
