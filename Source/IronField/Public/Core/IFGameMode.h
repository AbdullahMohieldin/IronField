#pragma once

#include "CoreMinimal.h"
#include "Core/IFGameTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GenericTeamAgentInterface.h"
#include "IFGameMode.generated.h"

class AIFBaseCharacter;
class UIFEconomyConfig;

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

	UFUNCTION(Exec)
	void DebugVictory();

	UFUNCTION(Exec)
	void DebugDefeat();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Match", meta = (ClampMin = "0.5"))
	float HeroRespawnDelaySeconds = 4.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TerritoryHealPercentPerSecond = 0.025f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.0"))
	float TerritoryHealOutOfCombatDelaySeconds = 4.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Territory|Healing", meta = (ClampMin = "0.25"))
	float TerritoryHealIntervalSeconds = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy")
	TObjectPtr<UIFEconomyConfig> EconomyConfig;

private:
	void ExecuteHeroRespawn(TWeakObjectPtr<AIFBaseCharacter> DeadHero);
	void TickTeamAHeroRespawnCountdown();
	void ClearTeamAHeroRespawnCountdown();
	void TickTerritoryHealing();

	FTimerHandle TeamAHeroRespawnTimerHandle;
	FTimerHandle TeamAHeroRespawnCountdownTimerHandle;
	FTimerHandle TeamBHeroRespawnTimerHandle;
	FTimerHandle TerritoryHealTimerHandle;
	int32 TeamAHeroRespawnSecondsRemaining = 0;
};