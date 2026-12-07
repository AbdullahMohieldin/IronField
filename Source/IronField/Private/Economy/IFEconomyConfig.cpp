#include "Economy/IFEconomyConfig.h"

#include "Castle/IFStructureDataAsset.h"
#include "Character/IFBaseCharacter.h"

namespace
{
	constexpr TCHAR DefaultDawnSoldierClassPath[] = TEXT("/Game/IronField/Characters/Minions/BP_Minion_Dawn.BP_Minion_Dawn_C");
	constexpr TCHAR DefaultDuskSoldierClassPath[] = TEXT("/Game/IronField/Characters/Minions/BP_Minion_Dusk.BP_Minion_Dusk_C");
	constexpr TCHAR DefaultWorkerClassPath[] = TEXT("/Game/IronField/Characters/Worker/BP_Worker.BP_Worker_C");

	FIFUnitProductionDefinition MakeDefaultWorkerDefinition(const UIFEconomyConfig& Config)
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Worker"));
		Def.UnitType = EIFRecruitUnitType::Worker;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "WorkerDisplayName", "Worker");
		Def.DawnUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultWorkerClassPath));
		Def.DuskUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultWorkerClassPath));
		Def.Cost.Gold = FMath::Max(0, Config.WorkerRecruitGoldCost);
		Def.ProductionDurationSeconds = FMath::Max(0.5f, Config.RecruitDurationSeconds);
		Def.RequiredCapability = EIFProductionCapability::Civilian;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}

	FIFUnitProductionDefinition MakeDefaultSoldierDefinition(const UIFEconomyConfig& Config)
	{
		FIFUnitProductionDefinition Def;
		Def.UnitId = FName(TEXT("Soldier"));
		Def.UnitType = EIFRecruitUnitType::Soldier;
		Def.DisplayName = NSLOCTEXT("IronFieldRecruit", "SoldierDisplayName", "Soldier");
		Def.DawnUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultDawnSoldierClassPath));
		Def.DuskUnitClass = TSoftClassPtr<AIFBaseCharacter>(FSoftObjectPath(DefaultDuskSoldierClassPath));
		Def.Cost.Gold = FMath::Max(0, Config.SoldierRecruitGoldCost);
		Def.ProductionDurationSeconds = FMath::Max(0.5f, Config.RecruitDurationSeconds);
		Def.RequiredCapability = EIFProductionCapability::Military;
		Def.SpawnClearanceBonusCm = 120.f;
		Def.SpawnZOffsetCm = 98.f;
		return Def;
	}
}

UIFEconomyConfig::UIFEconomyConfig()
{
	auto AddCost = [this](EIFStructureType Type, int32 Wood, int32 Stone)
	{
		FIFResourceBundle Cost;
		Cost.Wood = Wood;
		Cost.Stone = Stone;
		StructureCosts.Add(Type, Cost);
	};

	// Default Wood/Stone costs so every buildable structure has balanced costs even before a Blueprint DA overrides them.
	AddCost(EIFStructureType::WallSegment, 0, 20);
	AddCost(EIFStructureType::WallCorner, 0, 20);
	AddCost(EIFStructureType::Gate, 10, 30);
	AddCost(EIFStructureType::GateDoor, 20, 0);
	AddCost(EIFStructureType::WoodWalkway, 15, 0);
	AddCost(EIFStructureType::CornerWalkway, 15, 0);
	AddCost(EIFStructureType::WallStairs, 20, 0);
	AddCost(EIFStructureType::GuardTower, 15, 35);
	AddCost(EIFStructureType::Keep, 50, 80);
	AddCost(EIFStructureType::Farm, 40, 0);
	AddCost(EIFStructureType::GoldMine, 50, 0);
	AddCost(EIFStructureType::Barracks, 60, 60);

	UnitProductionDefinitions.Add(MakeDefaultWorkerDefinition(*this));
	UnitProductionDefinitions.Add(MakeDefaultSoldierDefinition(*this));
}

FIFResourceBundle UIFEconomyConfig::GetStartingBundle() const
{
	FIFResourceBundle Bundle;
	Bundle.Wood = FMath::Max(0, StartingWood);
	Bundle.Stone = FMath::Max(0, StartingStone);
	Bundle.Gold = FMath::Max(0, StartingGold);
	Bundle.Food = FMath::Max(0, StartingFood);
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
		FallbackCost.Wood = FMath::Max(0, StructureData->WoodCost);
		FallbackCost.Stone = FMath::Max(0, StructureData->StoneCost);
	}
	return FallbackCost;
}

FName UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType UnitType)
{
	switch (UnitType)
	{
	case EIFRecruitUnitType::Worker:  return FName(TEXT("Worker"));
	case EIFRecruitUnitType::Soldier: return FName(TEXT("Soldier"));
	default:                          return NAME_None;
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

	// Safe fallback for saved DataAssets created before UnitProductionDefinitions was added.
	OutDefinitions.Add(MakeDefaultWorkerDefinition(*this));
	OutDefinitions.Add(MakeDefaultSoldierDefinition(*this));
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
		if (UnitId == FName(TEXT("Worker")))
		{
			OutDefinition = MakeDefaultWorkerDefinition(*this);
			return true;
		}
		if (UnitId == FName(TEXT("Soldier")))
		{
			OutDefinition = MakeDefaultSoldierDefinition(*this);
			return true;
		}
	}

	return false;
}
