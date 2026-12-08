#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"

class AIFStructure;
class AIFTerritory;

struct FIFCommanderEconomyConfig
{
	int32 TargetCombatUnitCount = 8;
	int32 TargetSupplyBayCount = 2;
	int32 TargetPowerExtractorCount = 2;
	int32 LowNetSuppliesThreshold = 20;
	int32 DesiredPowerReserve = 30;
};

struct FIFCommanderEconomySnapshot
{
	FIFResourceBundle Balances;
	FIFResourceBundle NetPerCycle;
	int32 AliveFriendlyUnits = 0;
	int32 AliveEnemyCombatants = 0;
	bool bUnderMilitaryEmergency = false;
	bool bHasStandingKeep = false;

	TWeakObjectPtr<AIFTerritory> PrimaryKeepTerritory;
	TWeakObjectPtr<AIFStructure> PrimaryKeep;
	FVector KeepLocation = FVector::ZeroVector;

	int32 FriendlyOwnedTerritories = 0;
	int32 FriendlyPowerExtractorCount = 0;
	int32 FriendlySupplyBayCount = 0;
	int32 FriendlyBarracksCount = 0;
	TWeakObjectPtr<AIFStructure> PrimaryBarracks;
	FIFResourceBundle BarracksCost;
	FIFResourceBundle PowerExtractorCost;
	FIFResourceBundle SupplyBayCost;

	int32 QueuedCombatUnits = 0;
	FIFResourceBundle CombatUnitRecruitCost;

	bool bHasAvailablePowerPad = false;
	bool bHasAvailableSuppliesPad = false;
	bool bNeutralTerritoryAvailable = false;
};

struct FIFCommanderEconomyPlan
{
	bool bShouldBuildBarracks = false;
	bool bShouldBuildPowerExtractor = false;
	bool bShouldBuildSupplyBay = false;
	bool bShouldRecruitCombatUnit = false;
	float EconomicExpansionBonus = 0.f;
};

class IRONFIELD_API FIFCommanderEconomyEvaluator
{
public:
	static const TCHAR* ResourceTypeToString(EIFResourceType Type);

	static FIFCommanderEconomyPlan Evaluate(
		const FIFCommanderEconomySnapshot& Snapshot,
		const FIFCommanderEconomyConfig& Config);
};
