#include "Core/IFGameMode.h"

#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFPlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"
#include "UI/IFTacticalHUD.h"

AIFGameMode::AIFGameMode()
{
	GameStateClass = AIFGameState::StaticClass();
	PlayerControllerClass = AIFPlayerController::StaticClass();
	DefaultPawnClass = AIFPlayerCharacter::StaticClass();
	HUDClass = AIFTacticalHUD::StaticClass();
}

void AIFGameMode::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			TerritoryHealTimerHandle,
			this,
			&AIFGameMode::TickTerritoryHealing,
			FMath::Max(TerritoryHealIntervalSeconds, 0.25f),
			true);
	}
}

void AIFGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DawnHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(DuskHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}

	Super::EndPlay(EndPlayReason);
}

void AIFGameMode::EndMatch(EIFGameResult Result)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (Result == EIFGameResult::None || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DawnHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(DuskHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}

	GS->ApplyMatchResult(Result);
}

void AIFGameMode::EvaluateTerritoryMatchOutcome()
{
	const AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const int32 DuskTerritories = GS->CountTerritoriesOwnedByTeam(FGenericTeamId(IFTeamIds::Dusk));
	if (DuskTerritories == 0)
	{
		EndMatch(EIFGameResult::Victory);
		return;
	}

	const int32 DawnTerritories = GS->CountTerritoriesOwnedByTeam(FGenericTeamId(IFTeamIds::Dawn));
	if (DawnTerritories == 0)
	{
		EndMatch(EIFGameResult::Defeat);
	}
}

void AIFGameMode::RequestHeroRespawn(AIFBaseCharacter* DeadHero)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	UWorld* const World = GetWorld();
	if (!IsValid(DeadHero) || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None || !IsValid(World))
	{
		return;
	}

	const bool bIsDuskHero = (DeadHero->GetGenericTeamId().GetId() == IFTeamIds::Dusk);
	FTimerHandle& TeamTimerHandle = bIsDuskHero ? DuskHeroRespawnTimerHandle : DawnHeroRespawnTimerHandle;
	if (World->GetTimerManager().IsTimerActive(TeamTimerHandle))
	{
		return;
	}

	const TWeakObjectPtr<AIFBaseCharacter> HeroWeak(DeadHero);
	World->GetTimerManager().SetTimer(
		TeamTimerHandle,
		FTimerDelegate::CreateUObject(this, &AIFGameMode::ExecuteHeroRespawn, HeroWeak),
		HeroRespawnDelaySeconds,
		false);
}

void AIFGameMode::ExecuteHeroRespawn(TWeakObjectPtr<AIFBaseCharacter> DeadHero)
{
	AIFBaseCharacter* const Hero = DeadHero.Get();
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(Hero) || !Hero->IsDead() || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	if (const AIFTerritory* const RespawnTerritory = GS->FindNearestOwnedTerritoryWithKeep(Hero->GetGenericTeamId(), Hero->GetActorLocation()))
	{
		const FTransform SpawnXf = RespawnTerritory->GetHeroRespawnTransform();
		Hero->RespawnAtCastle(SpawnXf.GetLocation(), SpawnXf.Rotator());
		return;
	}

	// Symmetric Hero permadeath when no friendly territory has a standing Keep.
	const bool bIsDuskHero = (Hero->GetGenericTeamId().GetId() == IFTeamIds::Dusk);
	EndMatch(bIsDuskHero ? EIFGameResult::Victory : EIFGameResult::Defeat);
}

void AIFGameMode::TickTerritoryHealing()
{
	UWorld* const World = GetWorld();
	const AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(World) || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None || TerritoryHealPercentPerSecond <= 0.f)
	{
		return;
	}

	const float HealFractionPerTick = TerritoryHealPercentPerSecond * FMath::Max(TerritoryHealIntervalSeconds, 0.25f);

	for (TActorIterator<AIFBaseCharacter> It(World); It; ++It)
	{
		AIFBaseCharacter* const Character = *It;
		if (!IsValid(Character) || Character->IsDead())
		{
			continue;
		}

		const FGenericTeamId CharTeam = Character->GetGenericTeamId();
		if (CharTeam.GetId() == IFTeamIds::Neutral)
		{
			continue;
		}

		UIFHealthComponent* const Health = Character->GetHealthComponent();
		if (!IsValid(Health) || Health->GetCurrentHealth() >= Health->GetMaxHealth())
		{
			continue;
		}

		if (Health->GetTimeSinceLastDamage() < TerritoryHealOutOfCombatDelaySeconds)
		{
			continue;
		}

		const AIFTerritory* const Territory = GS->FindTerritoryAtLocation(Character->GetActorLocation());
		if (IsValid(Territory) && Territory->GetGenericTeamId() == CharTeam && Territory->HasActiveKeep())
		{
			Health->ApplyHealing(Health->GetMaxHealth() * HealFractionPerTick);
		}
	}
}

void AIFGameMode::DebugVictory()
{
#if !UE_BUILD_SHIPPING
	EndMatch(EIFGameResult::Victory);
#endif
}

void AIFGameMode::DebugDefeat()
{
#if !UE_BUILD_SHIPPING
	EndMatch(EIFGameResult::Defeat);
#endif
}