#pragma once

#include "CoreMinimal.h"
#include "Core/IFGameTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GenericTeamAgentInterface.h"
#include "IFGameMode.generated.h"

class AIFBaseCharacter;
class AIFTerritory;
class UIFCommanderBuildCatalog;
class UIFEconomyConfig;

/**
 * Match referee for IronField: evaluates territory/Keep rules, eliminations, and Hero respawns,
 * then pushes updated state to AIFGameState.
 */
UCLASS()
class IRONFIELD_API AIFGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AIFGameMode();

	void EndMatch(EIFGameResult Result, EIFMatchEndReason Reason = EIFMatchEndReason::AllTerritoriesConquered);
	void NotifyTerritoryOwnershipChanged();
	void NotifyKeepDestroyed();
	void EvaluateTerritoryMatchOutcome(bool bBroadcastStandings = true);
	void RequestHeroRespawn(AIFBaseCharacter* DeadHero);
	const UIFCommanderBuildCatalog* GetCommanderBuildCatalog() const;
	const UIFEconomyConfig* GetEconomyConfigAsset() const;

	UFUNCTION(Exec)
	void DebugVictory();

	UFUNCTION(Exec)
	void DebugDefeat();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** When true on levels with bIsHomeSpawnCandidate territories, randomly shuffles active factions across home bases on match start. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match|Spawns")
	bool bRandomizeHomeTerritoriesOnMatchStart = true;

	/** Economy balance DataAsset passed to UIFEconomySubsystem on BeginPlay. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy")
	TObjectPtr<UIFEconomyConfig> EconomyConfig;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander")
	TObjectPtr<UIFCommanderBuildCatalog> CommanderBuildCatalog;

	/** Initial Hero respawn wait time on a fresh death streak (seconds). Applies symmetrically to Player and Enemy Commander. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match|Hero Respawn", meta = (ClampMin = "1.0", DisplayName = "Base Respawn Delay (s)"))
	float BaseHeroRespawnDelaySeconds = 6.f;

	/** Extra respawn time added for each repeated Hero death within the escalation window (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match|Hero Respawn", meta = (ClampMin = "0.0", DisplayName = "Escalation Step Per Death (s)"))
	float HeroRespawnEscalationStepSeconds = 3.f;

	/** Maximum Hero respawn wait time regardless of consecutive deaths (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match|Hero Respawn", meta = (ClampMin = "1.0", DisplayName = "Max Respawn Delay (s)"))
	float MaxHeroRespawnDelaySeconds = 18.f;

	/** Survival duration after respawning required to reset the Hero death streak back to base delay (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match|Hero Respawn", meta = (ClampMin = "5.0", DisplayName = "Streak Reset Window (s)"))
	float HeroRespawnEscalationWindowSeconds = 60.f;

	/** Fraction of max health restored per second while standing in a friendly territory with an active Keep (0.025 = 2.5%/s). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.0", ClampMax = "1.0", DisplayName = "Territory Heal Rate (%/s)"))
	float TerritoryHealPercentPerSecond = 0.025f;

	/** Time a unit or Hero must avoid taking damage before friendly territory healing resumes (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.0", DisplayName = "Out-Of-Combat Delay (s)"))
	float TerritoryHealOutOfCombatDelaySeconds = 4.0f;

	/** Polling interval for applying friendly territory regeneration ticks (seconds). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.25", DisplayName = "Heal Tick Interval (s)"))
	float TerritoryHealIntervalSeconds = 1.0f;

private:
	struct FIFHeroRespawnState
	{
		int32 Streak = 0;
		double LastRespawnTimeSeconds = -1.0;
		FTimerHandle RespawnTimerHandle;
	};

	float ComputeScaledHeroRespawnDelay(uint8 TeamId);

	/** Single destination resolver shared by respawn telemetry and execution: nearest owned Keep, else nearest owned territory (Flag), no extra penalty. */
	AIFTerritory* ResolveRespawnDestination(uint8 TeamRaw, const FVector& ReferenceLocation, bool& bOutAtKeep);

	/** Re-resolves the pending local-player respawn destination (e.g. last Keep fell mid-countdown) and republishes respawn state. */
	void RefreshPlayerRespawnDestination();

	void ExecuteHeroRespawn(TWeakObjectPtr<AIFBaseCharacter> DeadHero);
	void TickPlayerRespawnCountdown();
	void ClearPlayerRespawnCountdown(bool bBroadcastState = true);
	void StopMatchSystems(bool bBroadcastRespawnClear);
	void TickTerritoryHealing();
	void InitializeRandomizedHomeTerritories();
	void CancelHeroRespawnForTeam(uint8 TeamId);
	void EliminateFaction(uint8 TeamId, bool bBroadcastStandings = true);
	TArray<uint8> ResolveActiveTeamIds() const;

	TMap<uint8, FIFHeroRespawnState> HeroRespawnStates;
	FTimerHandle PlayerRespawnCountdownTimerHandle;
	FTimerHandle TerritoryHealTimerHandle;
	int32 PlayerRespawnSecondsRemaining = 0;
	int32 PlayerRespawnTotalSeconds = 0;
	TWeakObjectPtr<AIFBaseCharacter> PendingPlayerHero;
	mutable bool bLoggedMissingActiveTeams = false;
};
