#include "Core/IFGameMode.h"

#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFPlayerController.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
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
		if (UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
		{
			EconomySubsystem->InitializeConfig(EconomyConfig);
		}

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
		if (UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
		{
			EconomySubsystem->StopEconomyCycle();
		}
		World->GetTimerManager().ClearTimer(TeamAHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TeamAHeroRespawnCountdownTimerHandle);
		World->GetTimerManager().ClearTimer(TeamBHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}
	ClearTeamAHeroRespawnCountdown();

	Super::EndPlay(EndPlayReason);
}

void AIFGameMode::EndMatch(EIFGameResult Result, EIFMatchEndReason Reason)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (Result == EIFGameResult::None || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
		{
			EconomySubsystem->StopEconomyCycle();
		}
		World->GetTimerManager().ClearTimer(TeamAHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TeamAHeroRespawnCountdownTimerHandle);
		World->GetTimerManager().ClearTimer(TeamBHeroRespawnTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}
	ClearTeamAHeroRespawnCountdown();

	GS->ApplyMatchResult(Result, Reason);
}

void AIFGameMode::NotifyKeepDestroyed(FGenericTeamId LostKeepTeamId)
{
	const AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const uint8 LostTeamRaw = LostKeepTeamId.GetId();
	if (LostTeamRaw == IFTeamIds::TeamB)
	{
		EndMatch(EIFGameResult::Victory, EIFMatchEndReason::KeepDestroyed);
	}
	else if (LostTeamRaw == IFTeamIds::TeamA)
	{
		EndMatch(EIFGameResult::Defeat, EIFMatchEndReason::KeepDestroyed);
	}
}

void AIFGameMode::EvaluateTerritoryMatchOutcome()
{
	const AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const int32 TeamBTerritories = GS->CountTerritoriesOwnedByTeam(FGenericTeamId(IFTeamIds::TeamB));
	if (TeamBTerritories == 0)
	{
		EndMatch(EIFGameResult::Victory, EIFMatchEndReason::AllTerritoriesConquered);
		return;
	}

	const int32 TeamATerritories = GS->CountTerritoriesOwnedByTeam(FGenericTeamId(IFTeamIds::TeamA));
	if (TeamATerritories == 0)
	{
		EndMatch(EIFGameResult::Defeat, EIFMatchEndReason::AllTerritoriesConquered);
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

	const bool bIsTeamBHero = (DeadHero->GetGenericTeamId().GetId() == IFTeamIds::TeamB);
	FTimerHandle& TeamTimerHandle = bIsTeamBHero ? TeamBHeroRespawnTimerHandle : TeamAHeroRespawnTimerHandle;
	if (World->GetTimerManager().IsTimerActive(TeamTimerHandle))
	{
		return;
	}

	if (!bIsTeamBHero)
	{
		const bool bHasStandingTeamAKeep = IsValid(GS->FindNearestOwnedTerritoryWithKeep(DeadHero->GetGenericTeamId(), DeadHero->GetActorLocation()));
		if (bHasStandingTeamAKeep)
		{
			TeamAHeroRespawnSecondsRemaining = FMath::Max(1, FMath::CeilToInt(HeroRespawnDelaySeconds));
			GS->SetPlayerRespawnCountdownSeconds(TeamAHeroRespawnSecondsRemaining);
			World->GetTimerManager().SetTimer(
				TeamAHeroRespawnCountdownTimerHandle,
				this,
				&AIFGameMode::TickTeamAHeroRespawnCountdown,
				1.0f,
				true);
		}
		else
		{
			ClearTeamAHeroRespawnCountdown();
		}
	}

	const TWeakObjectPtr<AIFBaseCharacter> HeroWeak(DeadHero);
	World->GetTimerManager().SetTimer(
		TeamTimerHandle,
		FTimerDelegate::CreateUObject(this, &AIFGameMode::ExecuteHeroRespawn, HeroWeak),
		HeroRespawnDelaySeconds,
		false);
}

void AIFGameMode::TickTeamAHeroRespawnCountdown()
{
	if (TeamAHeroRespawnSecondsRemaining > 1)
	{
		--TeamAHeroRespawnSecondsRemaining;
		if (AIFGameState* const GS = GetGameState<AIFGameState>())
		{
			GS->SetPlayerRespawnCountdownSeconds(TeamAHeroRespawnSecondsRemaining);
		}
	}
}

void AIFGameMode::ClearTeamAHeroRespawnCountdown()
{
	TeamAHeroRespawnSecondsRemaining = 0;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TeamAHeroRespawnCountdownTimerHandle);
	}
	if (AIFGameState* const GS = GetGameState<AIFGameState>())
	{
		GS->SetPlayerRespawnCountdownSeconds(0);
	}
}

void AIFGameMode::ExecuteHeroRespawn(TWeakObjectPtr<AIFBaseCharacter> DeadHero)
{
	AIFBaseCharacter* const Hero = DeadHero.Get();
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(Hero) || !Hero->IsDead() || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const bool bIsTeamBHero = (Hero->GetGenericTeamId().GetId() == IFTeamIds::TeamB);
	if (!bIsTeamBHero)
	{
		ClearTeamAHeroRespawnCountdown();
	}

	if (const AIFTerritory* const RespawnTerritory = GS->FindNearestOwnedTerritoryWithKeep(Hero->GetGenericTeamId(), Hero->GetActorLocation()))
	{
		const FTransform SpawnXf = RespawnTerritory->GetHeroRespawnTransform();
		Hero->RespawnAtCastle(SpawnXf.GetLocation(), SpawnXf.Rotator());
		return;
	}

	// Symmetric Hero permadeath when no friendly territory has a standing Keep.
	if (bIsTeamBHero)
	{
		EndMatch(EIFGameResult::Victory, EIFMatchEndReason::EnemyCommanderSlain);
	}
	else
	{
		EndMatch(EIFGameResult::Defeat, EIFMatchEndReason::PlayerSlainWithoutKeep);
	}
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