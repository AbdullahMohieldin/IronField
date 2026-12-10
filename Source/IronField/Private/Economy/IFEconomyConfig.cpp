#include "Economy/IFEconomyConfig.h"

#include "Castle/IFStructureDataAsset.h"
#include "Character/IFBaseCharacter.h"

namespace
{
	constexpr TCHAR DefaultTeamAUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamA.BP_Unit_TeamA_C");
	constexpr TCHAR DefaultTeamBUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamB.BP_Unit_TeamB_C");

	FIFUnitProductionDefinition MakeDefaultCombatUnitDefinition()
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Soldier"));
		Def.UnitType = EIFRecruitUnitType::CombatUnit;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "SoldierDisplayName", "Soldier");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamAUnitClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBUnitClassPath));
		Def.Cost.Supplies = 60;
		Def.Cost.Power = 0;
		Def.ProductionDurationSeconds = 5.f;
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}

	FIFResourceBundle GetFallbackStructureCost(EIFStructureType StructureType)
	{
		FIFResourceBundle Cost;
		switch (StructureType)
		{
		case EIFStructureType::WallSegment: Cost.Supplies = 20;  Cost.Power = 0;  break;
		case EIFStructureType::WallCorner:  Cost.Supplies = 25;  Cost.Power = 0;  break;
		case EIFStructureType::Gate:        Cost.Supplies = 40;  Cost.Power = 0;  break;
		case EIFStructureType::GuardTower:  Cost.Supplies = 60;  Cost.Power = 25; break;
		case EIFStructureType::Keep:        Cost.Supplies = 200; Cost.Power = 50; break;
		case EIFStructureType::Farm:        Cost.Supplies = 70;  Cost.Power = 0;  break;
		case EIFStructureType::GoldMine:    Cost.Supplies = 80;  Cost.Power = 0;  break;
		case EIFStructureType::Barracks:    Cost.Supplies = 100; Cost.Power = 20; break;
		default:                            break;
		}
		return Cost;
	}
}

UIFEconomyConfig::UIFEconomyConfig()
{
	UnitProductionDefinitions.Add(MakeDefaultCombatUnitDefinition());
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
	if (IsValid(StructureData))
	{
		FIFResourceBundle Cost;
		Cost.Supplies = FMath::Max(0, StructureData->BuildCost.Supplies);
		Cost.Power = FMath::Max(0, StructureData->BuildCost.Power);
		if (!Cost.IsZero())
		{
			return Cost;
		}
	}

	return GetFallbackStructureCost(StructureType);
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

	OutDefinitions.Add(MakeDefaultCombatUnitDefinition());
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
		OutDefinition = MakeDefaultCombatUnitDefinition();
		return true;
	}

	return false;
}
