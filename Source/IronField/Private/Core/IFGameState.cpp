#include "Core/IFGameState.h"

#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameMode.h"
#include "Engine/World.h"

void AIFGameState::ApplyMatchResult(EIFGameResult NewResult, EIFMatchEndReason NewReason)
{
	if (NewResult == EIFGameResult::None || MatchResult != EIFGameResult::None)
	{
		return;
	}

	MatchResult = NewResult;
	MatchEndReason = NewReason;
	SetPlayerRespawnCountdownSeconds(0);
	OnGameResultChanged.Broadcast(NewResult);
}

void AIFGameState::SetPlayerRespawnCountdownSeconds(int32 RemainingSeconds)
{
	const int32 ClampedSeconds = FMath::Max(0, RemainingSeconds);
	if (PlayerRespawnCountdownSeconds == ClampedSeconds)
	{
		return;
	}

	PlayerRespawnCountdownSeconds = ClampedSeconds;
	OnPlayerRespawnCountdownChanged.Broadcast(PlayerRespawnCountdownSeconds);
}

void AIFGameState::RegisterTerritory(AIFTerritory* Territory)
{
	if (!IsValid(Territory))
	{
		return;
	}

	RegisteredTerritories.AddUnique(Territory);
	Territory->OnTerritoryOwnershipChanged.AddUniqueDynamic(this, &AIFGameState::HandleTerritoryOwnershipChanged);

	int32 Dawn = 0, Neutral = 0, Dusk = 0;
	GetTerritoryCounts(Dawn, Neutral, Dusk);
	OnTerritoryCountsChanged.Broadcast(Dawn, Neutral, Dusk);
}

void AIFGameState::UnregisterTerritory(AIFTerritory* Territory)
{
	if (IsValid(Territory))
	{
		Territory->OnTerritoryOwnershipChanged.RemoveDynamic(this, &AIFGameState::HandleTerritoryOwnershipChanged);
	}
	RegisteredTerritories.RemoveSingleSwap(Territory);

	int32 Dawn = 0, Neutral = 0, Dusk = 0;
	GetTerritoryCounts(Dawn, Neutral, Dusk);
	OnTerritoryCountsChanged.Broadcast(Dawn, Neutral, Dusk);
}

int32 AIFGameState::CountTerritoriesOwnedByTeam(FGenericTeamId TeamID) const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (const AIFTerritory* const Territory = Ptr.Get(); IsValid(Territory) && Territory->GetGenericTeamId() == TeamID)
		{
			++Count;
		}
	}
	return Count;
}

void AIFGameState::GetTerritoryCounts(int32& OutDawnCount, int32& OutNeutralCount, int32& OutDuskCount) const
{
	OutDawnCount = 0;
	OutNeutralCount = 0;
	OutDuskCount = 0;
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (const AIFTerritory* const Territory = Ptr.Get(); IsValid(Territory))
		{
			const uint8 RawTeam = Territory->GetGenericTeamId().GetId();
			if (RawTeam == IFTeamIds::Dawn)
			{
				++OutDawnCount;
			}
			else if (RawTeam == IFTeamIds::Dusk)
			{
				++OutDuskCount;
			}
			else
			{
				++OutNeutralCount;
			}
		}
	}
}

void AIFGameState::HandleTerritoryOwnershipChanged(AIFTerritory*, uint8, uint8)
{
	int32 Dawn = 0, Neutral = 0, Dusk = 0;
	GetTerritoryCounts(Dawn, Neutral, Dusk);
	OnTerritoryCountsChanged.Broadcast(Dawn, Neutral, Dusk);

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameMode* const GM = World->GetAuthGameMode<AIFGameMode>())
		{
			GM->EvaluateTerritoryMatchOutcome();
		}
	}
}

AIFTerritory* AIFGameState::FindTerritoryAtLocation(const FVector& WorldLocation) const
{
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (AIFTerritory* const Territory = Ptr.Get(); IsValid(Territory) && Territory->ContainsPoint2D(WorldLocation))
		{
			return Territory;
		}
	}
	return nullptr;
}

AIFTerritory* AIFGameState::FindTerritoryContainingBox(const FVector& WorldCenter, const FVector2D& HalfExtents, float YawDegrees) const
{
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (AIFTerritory* const Territory = Ptr.Get();
			IsValid(Territory) && Territory->ContainsOrientedBox2D(WorldCenter, HalfExtents, YawDegrees))
		{
			return Territory;
		}
	}
	return nullptr;
}

AIFTerritory* AIFGameState::FindNearestOwnedTerritoryWithKeep(FGenericTeamId TeamID, const FVector& ReferenceLocation) const
{
	AIFTerritory* BestTerritory = nullptr;
	float BestDistSq = MAX_flt;

	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		AIFTerritory* const Territory = Ptr.Get();
		if (!IsValid(Territory) || Territory->GetGenericTeamId() != TeamID || !Territory->HasActiveKeep())
		{
			continue;
		}

		const AIFStructure* const Keep = Territory->GetActiveKeep();
		const FVector KeepLocation = IsValid(Keep) ? Keep->GetActorLocation() : Territory->GetHeroRespawnTransform().GetLocation();
		const float DistSq = FVector::DistSquared(ReferenceLocation, KeepLocation);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestTerritory = Territory;
		}
	}

	return BestTerritory;
}