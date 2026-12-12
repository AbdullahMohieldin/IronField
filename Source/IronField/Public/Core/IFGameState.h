#pragma once

#include "CoreMinimal.h"
#include "Core/IFGameTypes.h"
#include "GameFramework/GameStateBase.h"
#include "GenericTeamAgentInterface.h"
#include "IFGameState.generated.h"

class AIFTerritory;
class UIFFactionRegistryDataAsset;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnTerritoryCountsChanged, int32, TeamACount, int32, TeamBCount, int32, TeamCCount, int32, NeutralCount);

/** Per-faction territory ownership row in a standings snapshot. */
USTRUCT(BlueprintType)
struct FIFTerritoryFactionStanding
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	uint8 TeamId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	int32 OwnedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	bool bEliminated = false;
};

/** N-faction territory standings snapshot (active factions from the registry plus Neutral). */
USTRUCT(BlueprintType)
struct FIFTerritoryStandingsSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	TArray<FIFTerritoryFactionStanding> Factions;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	int32 NeutralCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	int32 TotalCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Territory")
	bool bMatchInitialized = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTerritoryStandingsChanged, FIFTerritoryStandingsSnapshot, Snapshot);

/** Local player respawn telemetry: countdown plus resolved destination (Keep vs Flag fallback). */
USTRUCT(BlueprintType)
struct FIFPlayerRespawnState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Match")
	int32 RemainingSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Match")
	int32 TotalSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Match")
	bool bRespawnAtKeep = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerRespawnStateChanged, FIFPlayerRespawnState, State);

UCLASS()
class IRONFIELD_API AIFGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	EIFGameResult GetMatchResult() const { return MatchResult; }

	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	EIFMatchEndReason GetMatchEndReason() const { return MatchEndReason; }

	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	int32 GetPlayerRespawnCountdownSeconds() const { return PlayerRespawnCountdownSeconds; }

	/** Full respawn telemetry (remaining/total seconds plus Keep-vs-Flag destination). */
	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	FIFPlayerRespawnState GetPlayerRespawnState() const { return PlayerRespawnState; }

	/** N-faction territory standings snapshot seeded from the faction registry (supports 2, 3, or 4+ factions). */
	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	FIFTerritoryStandingsSnapshot GetTerritoryStandingsSnapshot() const;

	/** Rebuilds the standings snapshot from live counts and broadcasts OnTerritoryStandingsChanged. */
	void BroadcastTerritoryStandings();

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnGameResultChanged OnGameResultChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnTerritoryCountsChanged OnTerritoryCountsChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnPlayerRespawnCountdownChanged OnPlayerRespawnCountdownChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnTerritoryStandingsChanged OnTerritoryStandingsChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Match")
	FOnPlayerRespawnStateChanged OnPlayerRespawnStateChanged;

	void ApplyMatchResult(EIFGameResult NewResult, EIFMatchEndReason NewReason = EIFMatchEndReason::AllTerritoriesConquered);
	void SetPlayerRespawnCountdownSeconds(int32 RemainingSeconds);

	/** GameMode-facing: sets countdown, total, and destination atomically; broadcasts only on change. */
	void SetPlayerRespawnState(int32 RemainingSeconds, int32 TotalSeconds, bool bRespawnAtKeep);

	void RegisterTerritory(AIFTerritory* Territory);
	void UnregisterTerritory(AIFTerritory* Territory);
	int32 CountTerritoriesOwnedByTeam(FGenericTeamId TeamID) const;
	void GetTerritoryCountsByTeam(TMap<uint8, int32>& OutCountsByTeam) const;
	const TArray<TWeakObjectPtr<AIFTerritory>>& GetRegisteredTerritories() const { return RegisteredTerritories; }
	AIFTerritory* FindTerritoryAtLocation(const FVector& WorldLocation) const;
	AIFTerritory* FindTerritoryContainingBox(const FVector& WorldCenter, const FVector2D& HalfExtents, float YawDegrees) const;
	AIFTerritory* FindNearestOwnedTerritoryWithKeep(FGenericTeamId TeamID, const FVector& ReferenceLocation) const;
	AIFTerritory* FindNearestOwnedTerritory(FGenericTeamId TeamID, const FVector& ReferenceLocation) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	bool IsMatchInitialized() const { return bMatchInitialized; }
	void MarkMatchInitialized();

	UFUNCTION(BlueprintPure, Category = "IronField|Match")
	bool IsFactionEliminated(uint8 TeamId) const { return EliminatedTeams.Contains(TeamId); }
	void MarkFactionEliminated(uint8 TeamId);

	UFUNCTION(BlueprintPure, Category = "IronField|Faction")
	const UIFFactionRegistryDataAsset* GetFactionRegistry() const { return FactionRegistry; }

	static const UIFFactionRegistryDataAsset* ResolveFactionRegistry(const UWorld* World);

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Faction")
	TObjectPtr<UIFFactionRegistryDataAsset> FactionRegistry;

private:
	UFUNCTION()
	void HandleTerritoryOwnershipChanged(AIFTerritory* Territory, uint8 PreviousTeamId, uint8 NewTeamId);
	void BroadcastTerritoryCounts();
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Match", meta = (AllowPrivateAccess = "true"))
	EIFGameResult MatchResult = EIFGameResult::None;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Match", meta = (AllowPrivateAccess = "true"))
	EIFMatchEndReason MatchEndReason = EIFMatchEndReason::None;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Match", meta = (AllowPrivateAccess = "true"))
	int32 PlayerRespawnCountdownSeconds = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Match", meta = (AllowPrivateAccess = "true"))
	FIFPlayerRespawnState PlayerRespawnState;

	TArray<TWeakObjectPtr<AIFTerritory>> RegisteredTerritories;
	TSet<uint8> EliminatedTeams;
	bool bMatchInitialized = false;
};