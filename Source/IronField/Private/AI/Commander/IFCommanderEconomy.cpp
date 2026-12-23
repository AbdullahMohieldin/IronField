#include "AI/Commander/IFCommanderEconomy.h"

namespace
{
	bool CanAffordFromPool(const FIFResourceBundle& Pool, const FIFResourceBundle& Cost)
	{
		return Pool.Supplies >= Cost.Supplies && Pool.Power >= Cost.Power;
	}

	void DeductFromPool(FIFResourceBundle& Pool, const FIFResourceBundle& Cost)
	{
		Pool.Supplies -= Cost.Supplies;
		Pool.Power -= Cost.Power;
	}
}

const TCHAR* FIFCommanderEconomyEvaluator::ResourceTypeToString(EIFResourceType Type)
{
	switch (Type)
	{
	case EIFResourceType::Supplies: return TEXT("Gold");
	case EIFResourceType::Power:    return TEXT("Power");
	case EIFResourceType::Food:     return TEXT("Food");
	default:                        return TEXT("Unknown");
	}
}

FIFCommanderEconomyPlan FIFCommanderEconomyEvaluator::Evaluate(
	const FIFCommanderEconomySnapshot& Snapshot,
	const FIFCommanderEconomyConfig& Config)
{
	FIFCommanderEconomyPlan Plan;

	if (!Snapshot.bHasStandingKeep)
	{
		return Plan;
	}

	FIFResourceBundle AvailablePool = Snapshot.Balances;

	// 1. Prioritize Barracks if Commander has none.
	const bool bNeedsBarracks = (Snapshot.FriendlyBarracksCount == 0);
	if (!Snapshot.bUnderMilitaryEmergency
		&& bNeedsBarracks
		&& Snapshot.PrimaryKeepTerritory.IsValid()
		&& CanAffordFromPool(AvailablePool, Snapshot.BarracksCost))
	{
		Plan.bShouldBuildBarracks = true;
		DeductFromPool(AvailablePool, Snapshot.BarracksCost);
	}
	else if (bNeedsBarracks)
	{
		// Reserve Barracks cost before spending on optional economy expansions.
		AvailablePool.Supplies = FMath::Max(0, AvailablePool.Supplies - Snapshot.BarracksCost.Supplies);
		AvailablePool.Power = FMath::Max(0, AvailablePool.Power - Snapshot.BarracksCost.Power);
	}

	// 2. Build Supply Bay first when an unoccupied Supplies bonus pad is available or net Supplies runs low.
	const bool bLowNetSupplies = Snapshot.NetPerCycle.Supplies < Config.LowNetSuppliesThreshold;
	const bool bWantsSupplyBay = !Snapshot.bUnderMilitaryEmergency
		&& Snapshot.PrimaryKeepTerritory.IsValid()
		&& Snapshot.FriendlySupplyBayCount < Config.TargetSupplyBayCount
		&& (Snapshot.bHasAvailableSuppliesPad || bLowNetSupplies || Snapshot.FriendlySupplyBayCount == 0);

	if (bWantsSupplyBay
		&& (Snapshot.FriendlyBarracksCount > 0 || Plan.bShouldBuildBarracks || AvailablePool.Supplies >= Snapshot.SupplyBayCost.Supplies)
		&& CanAffordFromPool(AvailablePool, Snapshot.SupplyBayCost))
	{
		Plan.bShouldBuildSupplyBay = true;
		DeductFromPool(AvailablePool, Snapshot.SupplyBayCost);
	}

	// 3. Build Power Extractor (preferring unoccupied Power bonus pads, e.g. contested center territory).
	const bool bWantsPowerExtractor = !Snapshot.bUnderMilitaryEmergency
		&& Snapshot.PrimaryKeepTerritory.IsValid()
		&& Snapshot.FriendlyPowerExtractorCount < Config.TargetPowerExtractorCount
		&& (Snapshot.bHasAvailablePowerPad
			|| (Snapshot.FriendlyPowerExtractorCount == 0 && Snapshot.FriendlySupplyBayCount > 0)
			|| Snapshot.Balances.Power < Config.DesiredPowerReserve);

	if (bWantsPowerExtractor
		&& (Snapshot.FriendlyBarracksCount > 0 || Plan.bShouldBuildBarracks || AvailablePool.Supplies >= Snapshot.PowerExtractorCost.Supplies)
		&& CanAffordFromPool(AvailablePool, Snapshot.PowerExtractorCost))
	{
		Plan.bShouldBuildPowerExtractor = true;
		DeductFromPool(AvailablePool, Snapshot.PowerExtractorCost);
	}

	// 4. Recruit combat units cleanly through Barracks.
	const int32 TotalCombatUnits = Snapshot.AliveFriendlyUnits + Snapshot.QueuedCombatUnits;
	const bool bHasValidBarracks = Snapshot.FriendlyBarracksCount > 0 && Snapshot.PrimaryBarracks.IsValid();
	if (bHasValidBarracks
		&& TotalCombatUnits < Config.TargetCombatUnitCount
		&& Snapshot.QueuedCombatUnits < 2
		&& CanAffordFromPool(AvailablePool, Snapshot.CombatUnitRecruitCost))
	{
		Plan.bShouldRecruitCombatUnit = true;
	}

	// 5. Expansion coupling: boost CaptureTerritory when more territory income or bonus pads are needed.
	const bool bMilitaryStrongEnough = Snapshot.AliveFriendlyUnits >= 3
		&& (Snapshot.AliveEnemyCombatants == 0
			|| static_cast<float>(Snapshot.AliveFriendlyUnits) >= static_cast<float>(Snapshot.AliveEnemyCombatants) * 0.70f);

	if (!Snapshot.bUnderMilitaryEmergency
		&& bMilitaryStrongEnough
		&& Snapshot.bNeutralTerritoryAvailable
		&& (bLowNetSupplies || Snapshot.FriendlyOwnedTerritories < 2))
	{
		Plan.EconomicExpansionBonus = bLowNetSupplies ? 0.16f : 0.10f;
	}

	return Plan;
}
