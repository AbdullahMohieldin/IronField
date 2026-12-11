#include "Core/IFGameState.h"

#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameMode.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"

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

	int32 TeamA = 0, Neutral = 0, TeamB = 0;
	GetTerritoryCounts(TeamA, Neutral, TeamB);
	OnTerritoryCountsChanged.Broadcast(TeamA, Neutral, TeamB);
}

void AIFGameState::UnregisterTerritory(AIFTerritory* Territory)
{
	if (IsValid(Territory))
	{
		Territory->OnTerritoryOwnershipChanged.RemoveDynamic(this, &AIFGameState::HandleTerritoryOwnershipChanged);
	}
	RegisteredTerritories.RemoveSingleSwap(Territory);

	int32 TeamA = 0, Neutral = 0, TeamB = 0;
	GetTerritoryCounts(TeamA, Neutral, TeamB);
	OnTerritoryCountsChanged.Broadcast(TeamA, Neutral, TeamB);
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

void AIFGameState::GetTerritoryCounts(int32& OutTeamACount, int32& OutNeutralCount, int32& OutTeamBCount) const
{
	OutTeamACount = 0;
	OutNeutralCount = 0;
	OutTeamBCount = 0;
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (const AIFTerritory* const Territory = Ptr.Get(); IsValid(Territory))
		{
			const uint8 RawTeam = Territory->GetGenericTeamId().GetId();
			if (RawTeam == IFTeamIds::TeamA)
			{
				++OutTeamACount;
			}
			else if (RawTeam == IFTeamIds::TeamB)
			{
				++OutTeamBCount;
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
	int32 TeamA = 0, Neutral = 0, TeamB = 0;
	GetTerritoryCounts(TeamA, Neutral, TeamB);
	OnTerritoryCountsChanged.Broadcast(TeamA, Neutral, TeamB);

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

const UIFFactionRegistryDataAsset* AIFGameState::ResolveFactionRegistry(const UWorld* World)
{
	if (!IsValid(World))
	{
		return nullptr;
	}

	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
	{
		return GS->GetFactionRegistry();
	}

	// Editor OnConstruction has no live GameState instance; read from WorldSettings' DefaultGameMode CDO.
	if (const AWorldSettings* const WS = World->GetWorldSettings(); IsValid(WS) && IsValid(WS->DefaultGameMode))
	{
		if (const AGameModeBase* const DefaultGM = WS->DefaultGameMode->GetDefaultObject<AGameModeBase>();
			IsValid(DefaultGM) && IsValid(DefaultGM->GameStateClass))
		{
			if (const AIFGameState* const DefaultGS = Cast<AIFGameState>(DefaultGM->GameStateClass->GetDefaultObject()))
			{
				return DefaultGS->GetFactionRegistry();
			}
		}
	}

	return nullptr;
}