#include "Core/IFGameMode.h"
#include "AI/Commander/IFCommanderBuildCatalog.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Core/IFPlayerController.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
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

		// Initial territory registration completes during BeginPlay; arm elimination checks next tick.
		TWeakObjectPtr<AIFGameMode> WeakThis(this);
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [WeakThis]()
		{
			if (AIFGameMode* const Self = WeakThis.Get(); IsValid(Self))
			{
				if (AIFGameState* const GS = Self->GetGameState<AIFGameState>(); IsValid(GS))
				{
					GS->MarkMatchInitialized();
					Self->EvaluateTerritoryMatchOutcome();
				}
			}
		}));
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
		for (TPair<uint8, FIFHeroRespawnState>& Pair : HeroRespawnStates)
		{
			World->GetTimerManager().ClearTimer(Pair.Value.RespawnTimerHandle);
		}
		World->GetTimerManager().ClearTimer(PlayerRespawnCountdownTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}
	HeroRespawnStates.Reset();
	ClearPlayerRespawnCountdown();

	Super::EndPlay(EndPlayReason);
}

TArray<uint8> AIFGameMode::ResolveActiveTeamIds() const
{
	TArray<uint8> TeamIds;
	if (const AIFGameState* const GS = GetGameState<AIFGameState>(); IsValid(GS))
	{
		if (const UIFFactionRegistryDataAsset* const Registry = GS->GetFactionRegistry(); IsValid(Registry))
		{
			Registry->GetActiveTeamIds(TeamIds);
		}
	}
	if (TeamIds.IsEmpty())
	{
		TeamIds = { IFTeamIds::TeamA, IFTeamIds::TeamB, IFTeamIds::TeamC };
	}
	return TeamIds;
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
		for (TPair<uint8, FIFHeroRespawnState>& Pair : HeroRespawnStates)
		{
			World->GetTimerManager().ClearTimer(Pair.Value.RespawnTimerHandle);
		}
		World->GetTimerManager().ClearTimer(PlayerRespawnCountdownTimerHandle);
		World->GetTimerManager().ClearTimer(TerritoryHealTimerHandle);
	}
	HeroRespawnStates.Reset();
	ClearPlayerRespawnCountdown();

	GS->ApplyMatchResult(Result, Reason);
}

void AIFGameMode::NotifyKeepDestroyed(FGenericTeamId LostKeepTeamId)
{
	// Keep destruction alone never ends the match here: AIFTerritory already collapsed that
	// territory's structures and transferred its ownership. Only the 0-territory rule can eliminate.
	(void)LostKeepTeamId;
	EvaluateTerritoryMatchOutcome();
	RefreshPlayerRespawnDestination();
}

AIFTerritory* AIFGameMode::ResolveRespawnDestination(uint8 TeamRaw, const FVector& ReferenceLocation, bool& bOutAtKeep)
{
	bOutAtKeep = false;
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS))
	{
		return nullptr;
	}

	AIFTerritory* Territory = GS->FindNearestOwnedTerritoryWithKeep(FGenericTeamId(TeamRaw), ReferenceLocation);
	if (IsValid(Territory))
	{
		bOutAtKeep = true;
		return Territory;
	}

	return GS->FindNearestOwnedTerritory(FGenericTeamId(TeamRaw), ReferenceLocation);
}

void AIFGameMode::RefreshPlayerRespawnDestination()
{
	if (PlayerRespawnSecondsRemaining <= 0)
	{
		return;
	}
	AIFBaseCharacter* const Hero = PendingPlayerHero.Get();
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(Hero) || !IsValid(GS))
	{
		return;
	}

	bool bRespawnAtKeep = GS->GetPlayerRespawnState().bRespawnAtKeep;
	ResolveRespawnDestination(IFTeamIds::TeamA, Hero->GetActorLocation(), bRespawnAtKeep);
	GS->SetPlayerRespawnState(PlayerRespawnSecondsRemaining, PlayerRespawnTotalSeconds, bRespawnAtKeep);
}

void AIFGameMode::EvaluateTerritoryMatchOutcome()
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None || !GS->IsMatchInitialized())
	{
		return;
	}

	TArray<uint8> RemainingTeams;
	for (const uint8 TeamId : ResolveActiveTeamIds())
	{
		if (GS->IsFactionEliminated(TeamId))
		{
			continue;
		}
		if (GS->CountTerritoriesOwnedByTeam(FGenericTeamId(TeamId)) == 0)
		{
			EliminateFaction(TeamId);
		}
		else
		{
			RemainingTeams.Add(TeamId);
		}
	}

	GS->BroadcastTerritoryStandings();
	RefreshPlayerRespawnDestination();

	if (GS->IsFactionEliminated(IFTeamIds::TeamA))
	{
		EndMatch(EIFGameResult::Defeat, EIFMatchEndReason::AllTerritoriesConquered);
		return;
	}
	if (RemainingTeams.Num() == 1 && RemainingTeams[0] == IFTeamIds::TeamA)
	{
		EndMatch(EIFGameResult::Victory, EIFMatchEndReason::AllTerritoriesConquered);
	}
}

void AIFGameMode::CancelHeroRespawnForTeam(uint8 TeamId)
{
	if (FIFHeroRespawnState* const State = HeroRespawnStates.Find(TeamId))
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(State->RespawnTimerHandle);
		}
	}
	HeroRespawnStates.Remove(TeamId);
	if (TeamId == IFTeamIds::TeamA)
	{
		ClearPlayerRespawnCountdown();
	}
}

void AIFGameMode::EliminateFaction(uint8 TeamId)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	UWorld* const World = GetWorld();
	if (!IsValid(GS) || !IsValid(World) || GS->IsFactionEliminated(TeamId))
	{
		return;
	}

	GS->MarkFactionEliminated(TeamId);
	UE_LOG(LogIronField, Log, TEXT("[IF-Match] Faction %u eliminated (0 territories)."), TeamId);

	CancelHeroRespawnForTeam(TeamId);

	if (UIFRecruitmentSubsystem* const Recruitment = World->GetSubsystem<UIFRecruitmentSubsystem>())
	{
		Recruitment->CancelAllQueuesForTeam(TeamId);
	}

	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		TArray<AIFBaseCharacter*> AllCharacters;
		Registry->GetAllCharacters(AllCharacters);
		for (AIFBaseCharacter* const Character : AllCharacters)
		{
			if (!IsValid(Character) || Character->IsDead() || Character->GetGenericTeamId().GetId() != TeamId)
			{
				continue;
			}
			if (UIFHealthComponent* const Health = Character->GetHealthComponent(); IsValid(Health))
			{
				Health->ApplyDamage(Health->GetCurrentHealth(), nullptr);
			}
		}

		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);
		for (AIFStructure* const Structure : AllStructures)
		{
			if (IsValid(Structure) && Structure->IsStructureAlive() && Structure->GetGenericTeamId().GetId() == TeamId)
			{
				Structure->CollapseStructure(nullptr);
			}
		}

		if (AIFCommanderAIController* const CommanderController = Registry->FindCommanderControllerForTeam(FGenericTeamId(TeamId)); IsValid(CommanderController))
		{
			CommanderController->DeactivateCommanderAI();
		}
	}
}

float AIFGameMode::ComputeScaledHeroRespawnDelay(uint8 TeamId)
{
	const UWorld* const World = GetWorld();
	const double Now = IsValid(World) ? World->GetTimeSeconds() : 0.0;

	FIFHeroRespawnState& State = HeroRespawnStates.FindOrAdd(TeamId);
	if (State.LastRespawnTimeSeconds >= 0.0 && (Now - State.LastRespawnTimeSeconds) <= static_cast<double>(HeroRespawnEscalationWindowSeconds))
	{
		++State.Streak;
	}
	else
	{
		State.Streak = 0;
	}

	const float ClampedBase = FMath::Max(1.f, BaseHeroRespawnDelaySeconds);
	const float ClampedMax = FMath::Max(ClampedBase, MaxHeroRespawnDelaySeconds);
	const float ClampedStep = FMath::Max(0.f, HeroRespawnEscalationStepSeconds);
	return FMath::Clamp(ClampedBase + static_cast<float>(State.Streak) * ClampedStep, ClampedBase, ClampedMax);
}

void AIFGameMode::RequestHeroRespawn(AIFBaseCharacter* DeadHero)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	UWorld* const World = GetWorld();
	if (!IsValid(DeadHero) || !IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None || !IsValid(World))
	{
		return;
	}

	const uint8 TeamRaw = DeadHero->GetGenericTeamId().GetId();
	if (GS->IsFactionEliminated(TeamRaw) || GS->CountTerritoriesOwnedByTeam(FGenericTeamId(TeamRaw)) <= 0)
	{
		return;
	}

	FIFHeroRespawnState& State = HeroRespawnStates.FindOrAdd(TeamRaw);
	if (World->GetTimerManager().IsTimerActive(State.RespawnTimerHandle))
	{
		return;
	}

	const float RespawnDelay = ComputeScaledHeroRespawnDelay(TeamRaw);

	if (TeamRaw == IFTeamIds::TeamA)
	{
		PlayerRespawnSecondsRemaining = FMath::Max(1, FMath::CeilToInt(RespawnDelay));
		PlayerRespawnTotalSeconds = PlayerRespawnSecondsRemaining;
		PendingPlayerHero = DeadHero;
		bool bRespawnAtKeep = true;
		ResolveRespawnDestination(TeamRaw, DeadHero->GetActorLocation(), bRespawnAtKeep);
		GS->SetPlayerRespawnState(PlayerRespawnSecondsRemaining, PlayerRespawnTotalSeconds, bRespawnAtKeep);
		World->GetTimerManager().SetTimer(
			PlayerRespawnCountdownTimerHandle,
			this,
			&AIFGameMode::TickPlayerRespawnCountdown,
			1.0f,
			true);
	}

	const TWeakObjectPtr<AIFBaseCharacter> HeroWeak(DeadHero);
	World->GetTimerManager().SetTimer(
		State.RespawnTimerHandle,
		FTimerDelegate::CreateUObject(this, &AIFGameMode::ExecuteHeroRespawn, HeroWeak),
		RespawnDelay,
		false);
}

void AIFGameMode::TickPlayerRespawnCountdown()
{
	if (PlayerRespawnSecondsRemaining > 1)
	{
		--PlayerRespawnSecondsRemaining;
		if (AIFGameState* const GS = GetGameState<AIFGameState>())
		{
			GS->SetPlayerRespawnState(
				PlayerRespawnSecondsRemaining,
				PlayerRespawnTotalSeconds,
				GS->GetPlayerRespawnState().bRespawnAtKeep);
		}
	}
}

void AIFGameMode::ClearPlayerRespawnCountdown()
{
	PlayerRespawnSecondsRemaining = 0;
	PlayerRespawnTotalSeconds = 0;
	PendingPlayerHero.Reset();
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayerRespawnCountdownTimerHandle);
	}
	if (AIFGameState* const GS = GetGameState<AIFGameState>())
	{
		GS->SetPlayerRespawnState(0, 0, GS->GetPlayerRespawnState().bRespawnAtKeep);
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

	const uint8 TeamRaw = Hero->GetGenericTeamId().GetId();
	if (GS->IsFactionEliminated(TeamRaw) || GS->CountTerritoriesOwnedByTeam(FGenericTeamId(TeamRaw)) <= 0)
	{
		return;
	}

	if (TeamRaw == IFTeamIds::TeamA)
	{
		ClearPlayerRespawnCountdown();
	}

	bool bRespawnAtKeep = false;
	const AIFTerritory* const RespawnTerritory = ResolveRespawnDestination(TeamRaw, Hero->GetActorLocation(), bRespawnAtKeep);
	if (!IsValid(RespawnTerritory))
	{
		return;
	}

	const FTransform SpawnXf = RespawnTerritory->GetHeroRespawnTransform();
	Hero->RespawnAtCastle(SpawnXf.GetLocation(), SpawnXf.Rotator());
	if (const UWorld* const World = GetWorld())
	{
		if (FIFHeroRespawnState* const State = HeroRespawnStates.Find(TeamRaw))
		{
			State->LastRespawnTimeSeconds = World->GetTimeSeconds();
		}
	}
}

const UIFCommanderBuildCatalog* AIFGameMode::GetCommanderBuildCatalog() const
{
	return CommanderBuildCatalog;
}

const UIFEconomyConfig* AIFGameMode::GetEconomyConfigAsset() const
{
	return EconomyConfig;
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
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return;
	}

	TArray<AIFBaseCharacter*> AllCharacters;
	Registry->GetAllCharacters(AllCharacters);
	for (AIFBaseCharacter* const Character : AllCharacters)
	{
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
			const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
			if (IsValid(Economy) && Economy->IsTeamStarving(CharTeam.GetId()))
			{
				continue;
			}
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
