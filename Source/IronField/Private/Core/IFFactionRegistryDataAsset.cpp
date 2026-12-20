#include "Core/IFFactionRegistryDataAsset.h"

#include "Algo/Sort.h"
#include "Combat/IFTeamTypes.h"

const FIFFactionConfig* UIFFactionRegistryDataAsset::FindFactionConfig(uint8 TeamId) const
{
	if (const FIFFactionConfig* const Found = Factions.Find(TeamId))
	{
		return Found;
	}
	if (TeamId == IFTeamIds::Neutral)
	{
		return &NeutralConfig;
	}
	return nullptr;
}

const FIFFactionConfig& UIFFactionRegistryDataAsset::GetFactionConfig(uint8 TeamId) const
{
	if (const FIFFactionConfig* const Found = Factions.Find(TeamId))
	{
		return *Found;
	}
	return NeutralConfig;
}

const FIFFactionConfig& UIFFactionRegistryDataAsset::GetFactionConfig(FGenericTeamId TeamId) const
{
	return GetFactionConfig(TeamId.GetId());
}

void UIFFactionRegistryDataAsset::GetActiveTeamIds(TArray<uint8>& OutTeamIds) const
{
	OutTeamIds.Reset();
	for (const TPair<uint8, FIFFactionConfig>& Pair : Factions)
	{
		if (Pair.Key != IFTeamIds::Neutral)
		{
			OutTeamIds.Add(Pair.Key);
		}
	}
	Algo::Sort(OutTeamIds);
}

UClass* UIFFactionRegistryDataAsset::ResolveUnitClass(uint8 TeamId, EIFRecruitUnitType UnitType, FName UnitId) const
{
	const FIFFactionConfig* const Config = FindFactionConfig(TeamId);
	if (Config == nullptr)
	{
		return nullptr;
	}
	if (!UnitId.IsNone())
	{
		if (const TSubclassOf<AIFBaseCharacter>* const ById = Config->UnitClassesById.Find(UnitId);
			ById && IsValid(*ById))
		{
			return ById->Get();
		}
	}
	if (const TSubclassOf<AIFBaseCharacter>* const ByRole = Config->UnitClassesByRole.Find(UnitType);
		ByRole && IsValid(*ByRole))
	{
		return ByRole->Get();
	}
	return nullptr;
}
