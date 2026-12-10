#include "Economy/IFEconomyConfig.h"

#include "Castle/IFStructureDataAsset.h"
#include "Character/IFBaseCharacter.h"

namespace
{
	constexpr TCHAR DefaultTeamAUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamA.BP_Unit_TeamA_C");
	constexpr TCHAR DefaultTeamBUnitClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_TeamB.BP_Unit_TeamB_C");
	constexpr TCHAR DefaultTeamAMarksmanClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Ranged_TeamA.BP_Unit_Ranged_TeamA_C");
	constexpr TCHAR DefaultTeamBMarksmanClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Ranged_TeamB.BP_Unit_Ranged_TeamB_C");
	constexpr TCHAR DefaultTeamABruteClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Super_TeamA.BP_Unit_Super_TeamA_C");
	constexpr TCHAR DefaultTeamBBruteClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Super_TeamB.BP_Unit_Super_TeamB_C");
	constexpr TCHAR DefaultTeamASiegeClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Siege_TeamA.BP_Unit_Siege_TeamA_C");
	constexpr TCHAR DefaultTeamBSiegeClassPath[] = TEXT("/Game/IronField/Characters/Units/BP_Unit_Siege_TeamB.BP_Unit_Siege_TeamB_C");

	FIFUnitProductionDefinition MakeDefaultCombatUnitDefinition()
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Soldier"));
		Def.UnitType = EIFRecruitUnitType::CombatUnit;
		Def.UnitRole = EIFUnitRole::Melee;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "SoldierDisplayName", "Soldier");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamAUnitClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBUnitClassPath));
		Def.Cost.Supplies = 60;
		Def.Cost.Power = 0;
		Def.ProductionDurationSeconds = 5.f;
		Def.SuppliesUpkeepPerCycle = 3;
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}

	FIFUnitProductionDefinition MakeDefaultMarksmanDefinition()
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Marksman"));
		Def.UnitType = EIFRecruitUnitType::RangedUnit;
		Def.UnitRole = EIFUnitRole::Ranged;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "MarksmanDisplayName", "Marksman");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamAMarksmanClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBMarksmanClassPath));
		Def.Cost.Supplies = 75;
		Def.Cost.Power = 15;
		Def.ProductionDurationSeconds = 6.f;
		Def.SuppliesUpkeepPerCycle = 3;
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}

	FIFUnitProductionDefinition MakeDefaultBruteDefinition()
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Brute"));
		Def.UnitType = EIFRecruitUnitType::HeavyMeleeUnit;
		Def.UnitRole = EIFUnitRole::HeavyMelee;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "BruteDisplayName", "Brute");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamABruteClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBBruteClassPath));
		Def.Cost.Supplies = 110;
		Def.Cost.Power = 30;
		Def.ProductionDurationSeconds = 8.f;
		Def.SuppliesUpkeepPerCycle = 4;
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 135.f;
		Def.SpawnZOffsetCm = 108.f;
		return Def;
	}

	FIFUnitProductionDefinition MakeDefaultSiegeDefinition()
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Siege"));
		Def.UnitType = EIFRecruitUnitType::SiegeUnit;
		Def.UnitRole = EIFUnitRole::Siege;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "SiegeDisplayName", "Siege");
		Def.TeamAUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamASiegeClassPath));
		Def.TeamBUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultTeamBSiegeClassPath));
		Def.Cost.Supplies = 120;
		Def.Cost.Power = 45;
		Def.ProductionDurationSeconds = 9.f;
		Def.SuppliesUpkeepPerCycle = 5;
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 145.f;
		Def.SpawnZOffsetCm = 110.f;
		return Def;
	}

	void PopulateDefaultUnitDefinitions(TArray<FIFUnitProductionDefinition>& OutDefinitions)
	{
		OutDefinitions.Add(MakeDefaultCombatUnitDefinition());
		OutDefinitions.Add(MakeDefaultMarksmanDefinition());
		OutDefinitions.Add(MakeDefaultBruteDefinition());
		OutDefinitions.Add(MakeDefaultSiegeDefinition());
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
	PopulateDefaultUnitDefinitions(UnitProductionDefinitions);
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
	case EIFRecruitUnitType::CombatUnit:     return FName(TEXT("Soldier"));
	case EIFRecruitUnitType::RangedUnit:     return FName(TEXT("Marksman"));
	case EIFRecruitUnitType::HeavyMeleeUnit: return FName(TEXT("Brute"));
	case EIFRecruitUnitType::SiegeUnit:      return FName(TEXT("Siege"));
	default:                                 return NAME_None;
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

	PopulateDefaultUnitDefinitions(OutDefinitions);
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

	if (UnitProductionDefinitions.IsEmpty())
	{
		TArray<FIFUnitProductionDefinition> Defaults;
		PopulateDefaultUnitDefinitions(Defaults);
		for (const FIFUnitProductionDefinition& Def : Defaults)
		{
			if (Def.UnitId == UnitId)
			{
				OutDefinition = Def;
				return true;
			}
		}
	}

	return false;
}
