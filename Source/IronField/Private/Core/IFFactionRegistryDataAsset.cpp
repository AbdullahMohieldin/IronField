#include "Core/IFFactionRegistryDataAsset.h"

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
