#include "Economy/IFEconomyConfig.h"

#include "Castle/IFStructureDataAsset.h"
#include "Character/IFBaseCharacter.h"

namespace
{
	constexpr TCHAR DefaultTeamAUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamA.BP_Unit_TeamA_C");
	constexpr TCHAR DefaultTeamBUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamB.BP_Unit_TeamB_C");

	FIFUnitProductionDefinition MakeDefaultCombatUnitDefinition(const UIFEconomyConfig& Config)
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Soldier"));
		Def.UnitType = EIFRecruitUnitType::CombatUnit;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "SoldierDisplayName", "Soldier");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamAUnitClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBUnitClassPath));
		Def.Cost.Supplies = FMath::Max(0, Config.CombatUnitRecruitSuppliesCost);
		Def.Cost.Power = FMath::Max(0, Config.CombatUnitRecruitPowerCost);
		Def.ProductionDurationSeconds = FMath::Max(0.5f, Config.RecruitDurationSeconds);
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}
}

UIFEconomyConfig::UIFEconomyConfig()
{
	auto AddCost = [this](EIFStructureType Type, int32 Supplies, int32 Power)
	{
		FIFResourceBundle Cost;
		Cost.Supplies = Supplies;
		Cost.Power = Power;
		StructureCosts.Add(Type, Cost);
	};

	// Default Supplies/Power costs for all buildable structures.
	AddCost(EIFStructureType::WallSegment, 20, 0);
	AddCost(EIFStructureType::WallCorner, 25, 0);
	AddCost(EIFStructureType::Gate, 40, 0);
	AddCost(EIFStructureType::GuardTower, 60, 25);
	AddCost(EIFStructureType::Keep, 200, 50);
	AddCost(EIFStructureType::Farm, 70, 0);
	AddCost(EIFStructureType::GoldMine, 80, 0);
	AddCost(EIFStructureType::Barracks, 100, 20);

	UnitProductionDefinitions.Add(MakeDefaultCombatUnitDefinition(*this));
}

FIFResourceBundle UIFEconomyConfig::GetStartingBundle() const
{
	FIFResourceBundle Bundle;
	Bundle.Supplies = FMath::Max(0, StartingSupplies);
	Bundle.Power = FMath::Max(0, StartingPower);
	return Bundle;
}

FIFResourceBundle UIFEconomyConfig::GetStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData) const
{
	if (const FIFResourceBundle* const ConfiguredCost = StructureCosts.Find(StructureType))
	{
		return *ConfiguredCost;
	}

	FIFResourceBundle FallbackCost;
	if (IsValid(StructureData))
	{
		FallbackCost.Supplies = FMath::Max(0, StructureData->SuppliesCost);
		FallbackCost.Power = FMath::Max(0, StructureData->PowerCost);
	}
	return FallbackCost;
}

FName UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType UnitType)
{
	switch (UnitType)
	{
	case EIFRecruitUnitType::CombatUnit: return FName(TEXT("Soldier"));
	default:                             return NAME_None;
	}
}

void UIFEconomyConfig::GetAllUnitProductionDefinitions(TArray<FIFUnitProductionDefinition>& OutDefinitions) const
{
	OutDefinitions.Reset();
	if (!UnitProductionDefinitions.IsEmpty())
	{
		OutDefinitions = UnitProductionDefinitions;
		return;
	}

	OutDefinitions.Add(MakeDefaultCombatUnitDefinition(*this));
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

	if (UnitProductionDefinitions.IsEmpty() && UnitId == FName(TEXT("Soldier")))
	{
		OutDefinition = MakeDefaultCombatUnitDefinition(*this);
		return true;
	}

	return false;
}
