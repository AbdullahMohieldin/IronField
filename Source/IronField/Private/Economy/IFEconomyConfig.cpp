#include "Economy/IFEconomyConfig.h"

#include "Castle/IFStructureDataAsset.h"
#include "Core/IFLog.h"

FIFResourceBundle UIFEconomyConfig::GetStartingBundle() const
{
	FIFResourceBundle Bundle;
	Bundle.Supplies = FMath::Max(0, StartingSupplies);
	Bundle.Power = FMath::Max(0, StartingPower);
	Bundle.Food = FMath::Max(0, StartingFood);
	return Bundle;
}

FIFResourceBundle UIFEconomyConfig::GetStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData) const
{
	if (IsValid(StructureData))
	{
		FIFResourceBundle Cost;
		Cost.Supplies = FMath::Max(0, StructureData->BuildCost.Supplies);
		Cost.Power = FMath::Max(0, StructureData->BuildCost.Power);
		Cost.Food = FMath::Max(0, StructureData->BuildCost.Food);
		if (!Cost.IsZero())
		{
			return Cost;
		}
	}

	// Every DA_Structure_* asset carries a non-zero BuildCost; a zero here is an authoring error, never a free structure.
	ensureMsgf(false, TEXT("GetStructureCost: missing/zero BuildCost for structure type %d (StructureData=%s). Author BuildCost on the DA_Structure asset."),
		static_cast<int32>(StructureType), StructureData ? *StructureData->GetName() : TEXT("null"));
	UE_LOG(LogIronField, Error, TEXT("GetStructureCost: missing/zero BuildCost for structure type %d. Author BuildCost on the DA_Structure asset."),
		static_cast<int32>(StructureType));
	return FIFResourceBundle();
}

FName UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType UnitType)
{
	switch (UnitType)
	{
	case EIFRecruitUnitType::CombatUnit:     return FName(TEXT("Soldier"));
	case EIFRecruitUnitType::RangedUnit:     return FName(TEXT("Marksman"));
	case EIFRecruitUnitType::HeavyMeleeUnit: return FName(TEXT("Brute"));
	case EIFRecruitUnitType::SiegeUnit:      return FName(TEXT("Siege"));
	case EIFRecruitUnitType::WorkerUnit:     return FName(TEXT("Worker"));
	default:                                 return NAME_None;
	}
}

void UIFEconomyConfig::GetAllUnitProductionDefinitions(TArray<FIFUnitProductionDefinition>& OutDefinitions) const
{
	OutDefinitions = UnitProductionDefinitions;
}

bool UIFEconomyConfig::FindUnitProductionDefinition(FName UnitId, FIFUnitProductionDefinition& OutDefinition) const
{
	if (UnitId.IsNone())
	{
		return false;
	}

	for (const FIFUnitProductionDefinition& Def : UnitProductionDefinitions)
	{
		if (Def.UnitId == UnitId)
		{
			OutDefinition = Def;
			return true;
		}
	}

	return false;
}
