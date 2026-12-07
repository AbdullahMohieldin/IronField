#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"
#include "Engine/DataAsset.h"
#include "IFEconomyConfig.generated.h"

class AIFBaseCharacter;
class UIFStructureDataAsset;

UENUM(BlueprintType)
enum class EIFRecruitUnitType : uint8
{
	Worker,
	CombatUnit,
	Custom
};

/**
 * Data-driven unit production entry shared by Keep (Civilian) and Barracks (Military).
 * Adding future military unit types requires only registering another definition here
 * with RequiredCapability = Military — no RecruitmentSubsystem rewrite needed.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFUnitProductionDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FName UnitId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	EIFRecruitUnitType UnitType = EIFRecruitUnitType::Custom;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	TSoftClassPtr<AIFBaseCharacter> TeamAUnitClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	TSoftClassPtr<AIFBaseCharacter> TeamBUnitClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	FIFResourceBundle Cost;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment", meta = (ClampMin = "0.5"))
	float ProductionDurationSeconds = 5.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment")
	EIFProductionCapability RequiredCapability = EIFProductionCapability::Military;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment", meta = (ClampMin = "40.0"))
	float SpawnClearanceBonusCm = 120.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Recruitment", meta = (ClampMin = "0.0"))
	float SpawnZOffsetCm = 98.f;
};

/**
 * Single source of truth for all IronField economy, gathering, building cost, and upkeep tunables.
 * Referenced by AIFGameMode (BP_GameMode) and passed into UIFEconomySubsystem::InitializeConfig on BeginPlay.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFEconomyConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UIFEconomyConfig();

	// Equal starting balances for TeamA and TeamB.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting", meta = (ClampMin = "0"))
	int32 StartingGold = 200;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting", meta = (ClampMin = "0"))
	int32 StartingWood = 100;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting", meta = (ClampMin = "0"))
	int32 StartingStone = 100;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Starting", meta = (ClampMin = "0"))
	int32 StartingFood = 50;

	// Economy cycle timer and Keep base income per owned territory with a standing Keep.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Cycle", meta = (ClampMin = "1.0"))
	float EconomyCycleIntervalSeconds = 10.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Cycle", meta = (ClampMin = "0"))
	int32 KeepBaseGoldPerCycle = 10;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Cycle", meta = (ClampMin = "0"))
	int32 KeepBaseFoodPerCycle = 6;

	// Gathering defaults shared by map nodes and economy structures.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "0.5"))
	float DefaultGatherDurationSeconds = 4.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1"))
	int32 DefaultMaxWorkersPerNode = 3;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1"))
	int32 TreeYieldPerTrip = 10;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1"))
	int32 StoneYieldPerTrip = 10;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1"))
	int32 FarmYieldPerTrip = 8;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1"))
	int32 GoldMineYieldPerTrip = 10;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Gathering", meta = (ClampMin = "1.0"))
	float DefaultBonusZoneMultiplier = 1.5f;

	// Building costs and demolish refund ratio.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Buildings", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DemolishRefundRatio = 0.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Buildings")
	TMap<EIFStructureType, FIFResourceBundle> StructureCosts;

	// Recruitment costs, upkeep rates, and starvation penalty shared across all economy systems.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment", meta = (ClampMin = "0"))
	int32 WorkerRecruitGoldCost = 50;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment", meta = (ClampMin = "0"))
	int32 CombatUnitRecruitGoldCost = 75;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment", meta = (ClampMin = "0.5"))
	float RecruitDurationSeconds = 5.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Recruitment")
	TArray<FIFUnitProductionDefinition> UnitProductionDefinitions;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep", meta = (ClampMin = "0"))
	int32 CombatUnitFoodUpkeepPerCycle = 1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep", meta = (ClampMin = "0"))
	int32 WorkerFoodUpkeepPerCycle = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Upkeep", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float StarvationMaxHealthMultiplier = 0.7f;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	FIFResourceBundle GetStartingBundle() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	FIFResourceBundle GetStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData = nullptr) const;

	bool FindUnitProductionDefinition(FName UnitId, FIFUnitProductionDefinition& OutDefinition) const;
	void GetAllUnitProductionDefinitions(TArray<FIFUnitProductionDefinition>& OutDefinitions) const;
	static FName UnitTypeToId(EIFRecruitUnitType UnitType);
};
