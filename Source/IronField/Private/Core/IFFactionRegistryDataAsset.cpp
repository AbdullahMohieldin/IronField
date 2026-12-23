#include "Core/IFFactionRegistryDataAsset.h"

#include "Algo/Sort.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Siege/IFSiegeEngine.h"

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

TSubclassOf<AIFBaseCharacter> UIFFactionRegistryDataAsset::ResolveUnitClass(uint8 TeamId, FName UnitId) const
{
	const FIFFactionConfig* const Config = FindFactionConfig(TeamId);
	if (Config == nullptr || UnitId.IsNone())
	{
		return nullptr;
	}
	if (const TSubclassOf<AIFBaseCharacter>* const Found = Config->UnitClasses.Find(UnitId))
	{
		return *Found;
	}
	return nullptr;
}

TSubclassOf<AIFSiegeEngine> UIFFactionRegistryDataAsset::ResolveSiegeEngineClass(uint8 TeamId, FName SiegeId) const
{
	const FIFFactionConfig* const Config = FindFactionConfig(TeamId);
	if (Config == nullptr || SiegeId.IsNone())
	{
		return nullptr;
	}
	if (const TSubclassOf<AIFSiegeEngine>* const Found = Config->SiegeEngineClasses.Find(SiegeId))
	{
		return *Found;
	}
	return nullptr;
}
