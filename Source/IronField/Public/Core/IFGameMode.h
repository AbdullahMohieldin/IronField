#pragma once

#include "CoreMinimal.h"
#include "Core/IFGameTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GenericTeamAgentInterface.h"
#include "IFGameMode.generated.h"

class AIFBaseCharacter;
class UIFCommanderBuildCatalog;
class UIFEconomyConfig;

/**
 * Central match ruleset for IronField: Victory/Defeat evaluation, symmetric scaling Hero respawn,
 * friendly territory out-of-combat healing, and economy subsystem initialization.
 */
UCLASS()
class IRONFIELD_API AIFGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AIFGameMode();

	void EndMatch(EIFGameResult Result, EIFMatchEndReason Reason = EIFMatchEndReason::KeepDestroyed);
	void NotifyKeepDestroyed(FGenericTeamId LostKeepTeamId);
	void EvaluateTerritoryMatchOutcome();
	void RequestHeroRespawn(AIFBaseCharacter* DeadHero);
	const UIFCommanderBuildCatalog* GetCommanderBuildCatalog() const;
	const UIFEconomyConfig* GetEconomyConfigAsset() const;

	UFUNCTION(Exec)
	void DebugVictory();

	UFUNCTION(Exec)
	void DebugDefeat();

	UFUNCTION(Exec)
	void DebugBuildDuskTemplate(int32 TemplateIndex = 0);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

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
	float ComputeScaledHeroRespawnDelay(bool bIsTeamBHero);
	void ExecuteHeroRespawn(TWeakObjectPtr<AIFBaseCharacter> DeadHero);
	void TickTeamAHeroRespawnCountdown();
	void ClearTeamAHeroRespawnCountdown();
	void TickTerritoryHealing();

	FTimerHandle TeamAHeroRespawnTimerHandle;
	FTimerHandle TeamAHeroRespawnCountdownTimerHandle;
	FTimerHandle TeamBHeroRespawnTimerHandle;
	FTimerHandle TerritoryHealTimerHandle;
	int32 TeamAHeroRespawnSecondsRemaining = 0;

	int32 TeamARespawnStreak = 0;
	int32 TeamBRespawnStreak = 0;
	double TeamALastRespawnTimeSeconds = -1.0;
	double TeamBLastRespawnTimeSeconds = -1.0;
};
