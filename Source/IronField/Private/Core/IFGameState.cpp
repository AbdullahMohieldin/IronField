#include "Core/IFGameState.h"

#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameMode.h"
#include "Core/IFLog.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"

void AIFGameState::ApplyMatchResult(EIFGameResult NewResult, EIFMatchEndReason NewReason)
{
	if (NewResult == EIFGameResult::None || MatchResult != EIFGameResult::None)
	{
		return;
	}

	MatchResult = NewResult;
	MatchEndReason = NewReason;
	SetPlayerRespawnState(0, 0, PlayerRespawnState.bRespawnAtKeep);
	OnGameResultChanged.Broadcast(NewResult);
}

void AIFGameState::SetPlayerRespawnState(int32 RemainingSeconds, int32 TotalSeconds, bool bRespawnAtKeep)
{
	const int32 ClampedRemaining = FMath::Max(0, RemainingSeconds);
	const int32 ClampedTotal = FMath::Max(TotalSeconds, ClampedRemaining);
	if (PlayerRespawnState.RemainingSeconds == ClampedRemaining
		&& PlayerRespawnState.TotalSeconds == ClampedTotal
		&& PlayerRespawnState.bRespawnAtKeep == bRespawnAtKeep)
	{
		return;
	}

	PlayerRespawnState.RemainingSeconds = ClampedRemaining;
	PlayerRespawnState.TotalSeconds = ClampedTotal;
	PlayerRespawnState.bRespawnAtKeep = bRespawnAtKeep;
	OnPlayerRespawnStateChanged.Broadcast(PlayerRespawnState);
}

FIFTerritoryStandingsSnapshot AIFGameState::GetTerritoryStandingsSnapshot() const
{
	FIFTerritoryStandingsSnapshot Snapshot;
	Snapshot.bMatchInitialized = bMatchInitialized;

	TArray<uint8> TeamIds;
	if (IsValid(FactionRegistry))
	{
		FactionRegistry->GetActiveTeamIds(TeamIds);
	}
	if (TeamIds.IsEmpty() && !bLoggedMissingFactionRegistry)
	{
		bLoggedMissingFactionRegistry = true;
		UE_LOG(LogIronField, Warning, TEXT("[IF-Match] FactionRegistry is unset or has no active factions on %s."), *GetName());
	}

	TMap<uint8, int32> CountsByTeam;
	GetTerritoryCountsByTeam(CountsByTeam);

	for (const uint8 TeamId : TeamIds)
	{
		FIFTerritoryFactionStanding Standing;
		Standing.TeamId = TeamId;
		Standing.OwnedCount = CountsByTeam.FindRef(TeamId);
		Standing.bEliminated = EliminatedTeams.Contains(TeamId) || (bMatchInitialized && Standing.OwnedCount == 0);
		Snapshot.Factions.Add(Standing);
		Snapshot.TotalCount += FMath::Max(0, Standing.OwnedCount);
	}

	Snapshot.NeutralCount = CountsByTeam.FindRef(IFTeamIds::Neutral);
	Snapshot.TotalCount += FMath::Max(0, Snapshot.NeutralCount);
	return Snapshot;
}

void AIFGameState::BroadcastTerritoryStandings()
{
	OnTerritoryStandingsChanged.Broadcast(GetTerritoryStandingsSnapshot());
}

void AIFGameState::RegisterTerritory(AIFTerritory* Territory)
{
	if (!IsValid(Territory))
	{
		return;
	}

	RegisteredTerritories.AddUnique(Territory);
	Territory->OnTerritoryOwnershipChanged.AddUniqueDynamic(this, &AIFGameState::HandleTerritoryOwnershipChanged);

	BroadcastTerritoryStandings();
}

void AIFGameState::UnregisterTerritory(AIFTerritory* Territory)
{
	if (IsValid(Territory))
	{
		Territory->OnTerritoryOwnershipChanged.RemoveDynamic(this, &AIFGameState::HandleTerritoryOwnershipChanged);
	}
	RegisteredTerritories.RemoveSingleSwap(Territory);

	BroadcastTerritoryStandings();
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

void AIFGameState::GetTerritoryCountsByTeam(TMap<uint8, int32>& OutCountsByTeam) const
{
	OutCountsByTeam.Reset();
	if (IsValid(FactionRegistry))
	{
		TArray<uint8> ActiveTeams;
		FactionRegistry->GetActiveTeamIds(ActiveTeams);
		for (const uint8 TeamId : ActiveTeams)
		{
			OutCountsByTeam.Add(TeamId, 0);
		}
	}
	OutCountsByTeam.Add(IFTeamIds::Neutral, 0);
	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		if (const AIFTerritory* const Territory = Ptr.Get(); IsValid(Territory))
		{
			const uint8 RawTeam = Territory->GetGenericTeamId().GetId();
			int32& Count = OutCountsByTeam.FindOrAdd(RawTeam);
			++Count;
		}
	}
}

void AIFGameState::MarkMatchInitialized()
{
	if (bMatchInitialized)
	{
		return;
	}
	bMatchInitialized = true;
	BroadcastTerritoryStandings();
}

void AIFGameState::MarkFactionEliminated(uint8 TeamId, bool bBroadcast)
{
	if (EliminatedTeams.Contains(TeamId))
	{
		return;
	}
	EliminatedTeams.Add(TeamId);
	if (bBroadcast)
	{
		BroadcastTerritoryStandings();
	}
}

void AIFGameState::HandleTerritoryOwnershipChanged(AIFTerritory*, uint8, uint8)
{
	// Evaluate eliminations first so standings listeners receive a single up-to-date snapshot.
	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameMode* const GM = World->GetAuthGameMode<AIFGameMode>())
		{
			GM->EvaluateTerritoryMatchOutcome(false);
		}
	}

	BroadcastTerritoryStandings();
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
	float BestDistSq = TNumericLimits<float>::Max();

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

AIFTerritory* AIFGameState::FindNearestOwnedTerritory(FGenericTeamId TeamID, const FVector& ReferenceLocation) const
{
	AIFTerritory* BestTerritory = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();

	for (const TWeakObjectPtr<AIFTerritory>& Ptr : RegisteredTerritories)
	{
		AIFTerritory* const Territory = Ptr.Get();
		if (!IsValid(Territory) || Territory->GetGenericTeamId() != TeamID)
		{
			continue;
		}

		const float DistSq = FVector::DistSquared(ReferenceLocation, Territory->GetActorLocation());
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

	// Editor OnConstruction has no live GameState; fall back to WorldSettings or GlobalDefaultGameMode CDO.
	UClass* GameModeClass = nullptr;
	if (const AWorldSettings* const WS = World->GetWorldSettings(); IsValid(WS) && IsValid(WS->DefaultGameMode))
	{
		GameModeClass = WS->DefaultGameMode;
	}
	else
	{
		const FString GlobalGMPath = UGameMapsSettings::GetGlobalDefaultGameMode();
		if (!GlobalGMPath.IsEmpty())
		{
			GameModeClass = FSoftClassPath(GlobalGMPath).TryLoadClass<AGameModeBase>();
		}
	}

	if (IsValid(GameModeClass))
	{
		if (const AGameModeBase* const DefaultGM = GameModeClass->GetDefaultObject<AGameModeBase>();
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