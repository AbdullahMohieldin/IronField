#include "Core/IFGameMode.h"
#include "AI/Commander/IFCommanderBuildCatalog.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFCommanderCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/PrimitiveComponent.h"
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

		// Initial territory registration completes during BeginPlay; spawn starting workers and arm elimination checks next tick.
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			InitializeRandomizedHomeTerritories();
			if (UWorld* const W = GetWorld())
			{
				UIFRecruitmentSubsystem* const Recruit = W->GetSubsystem<UIFRecruitmentSubsystem>();
				const UIFCombatantRegistrySubsystem* const Registry = W->GetSubsystem<UIFCombatantRegistrySubsystem>();
				if (IsValid(Recruit) && IsValid(Registry))
				{
					TArray<AIFStructure*> AllStructures;
					Registry->GetAllStructures(AllStructures);
					for (AIFStructure* const Struct : AllStructures)
					{
						if (IsValid(Struct)
							&& Struct->IsKeep()
							&& Struct->IsStructureAlive()
							&& Struct->IsStructureActive()
							&& Struct->GetGenericTeamId().GetId() != IFTeamIds::Neutral)
						{
							Recruit->SpawnStartingWorkersForKeep(Struct);
						}
					}
				}
			}
			if (AIFGameState* const GS = GetGameState<AIFGameState>(); IsValid(GS))
			{
				GS->MarkMatchInitialized();
				EvaluateTerritoryMatchOutcome();
			}
		}));
	}
}

void AIFGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopMatchSystems(false);

	Super::EndPlay(EndPlayReason);
}

void AIFGameMode::StopMatchSystems(bool bBroadcastRespawnClear)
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
	ClearPlayerRespawnCountdown(bBroadcastRespawnClear);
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
	if (TeamIds.IsEmpty() && !bLoggedMissingActiveTeams)
	{
		bLoggedMissingActiveTeams = true;
		UE_LOG(LogIronField, Warning, TEXT("[IF-Match] FactionRegistry is unset or empty; active team evaluation skipped."));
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

	StopMatchSystems(true);
	GS->ApplyMatchResult(Result, Reason);
}

void AIFGameMode::NotifyTerritoryOwnershipChanged()
{
	// Evaluate eliminations first so standings listeners receive a single up-to-date snapshot.
	EvaluateTerritoryMatchOutcome(false);
	if (AIFGameState* const GS = GetGameState<AIFGameState>(); IsValid(GS))
	{
		GS->BroadcastTerritoryStandings();
	}
}

void AIFGameMode::NotifyKeepDestroyed()
{
	// Keep destruction alone never ends the match; AIFTerritory already collapsed its structures and
	// transferred ownership, so only the 0-territory rule can eliminate.
	EvaluateTerritoryMatchOutcome();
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

void AIFGameMode::EvaluateTerritoryMatchOutcome(bool bBroadcastStandings)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None || !GS->IsMatchInitialized() || GS->GetRegisteredTerritories().IsEmpty())
	{
		return;
	}

	const TArray<uint8> ActiveTeams = ResolveActiveTeamIds();
	if (ActiveTeams.IsEmpty())
	{
		return;
	}

	bool bEliminatedAny = false;
	TArray<uint8> RemainingTeams;
	for (const uint8 TeamId : ActiveTeams)
	{
		if (GS->IsFactionEliminated(TeamId))
		{
			continue;
		}
		if (GS->CountTerritoriesOwnedByTeam(FGenericTeamId(TeamId)) == 0)
		{
			EliminateFaction(TeamId, false);
			bEliminatedAny = true;
		}
		else
		{
			RemainingTeams.Add(TeamId);
		}
	}

	if (bBroadcastStandings && bEliminatedAny)
	{
		GS->BroadcastTerritoryStandings();
	}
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

void AIFGameMode::InitializeRandomizedHomeTerritories()
{
	if (!bRandomizeHomeTerritoriesOnMatchStart)
	{
		return;
	}

	UWorld* const World = GetWorld();
	AIFGameState* const GS = GetGameState<AIFGameState>();
	if (!IsValid(World) || !IsValid(GS))
	{
		return;
	}

	TArray<AIFTerritory*> HomeCandidates;
	TArray<AIFTerritory*> NeutralTerritories;
	for (const TWeakObjectPtr<AIFTerritory>& TerrPtr : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const Territory = TerrPtr.Get();
		if (!IsValid(Territory))
		{
			continue;
		}
		if (Territory->IsHomeSpawnCandidate())
		{
			HomeCandidates.Add(Territory);
		}
		else
		{
			NeutralTerritories.Add(Territory);
		}
	}

	// No-op on maps without bIsHomeSpawnCandidate territories (keeps MainLevel / StressTestLevel intact).
	if (HomeCandidates.Num() < 2)
	{
		return;
	}

	const TArray<uint8> ActiveTeams = ResolveActiveTeamIds();
	if (ActiveTeams.IsEmpty())
	{
		return;
	}

	for (int32 i = HomeCandidates.Num() - 1; i > 0; --i)
	{
		const int32 SwapIdx = FMath::RandRange(0, i);
		if (SwapIdx != i)
		{
			HomeCandidates.Swap(i, SwapIdx);
		}
	}

	for (AIFTerritory* const NeutralTerr : NeutralTerritories)
	{
		NeutralTerr->AssignMatchStartOwner(FGenericTeamId(IFTeamIds::Neutral));
	}

	UIFStructureDataAsset* KeepData = nullptr;
	if (IsValid(CommanderBuildCatalog))
	{
		if (const TSoftObjectPtr<UIFStructureDataAsset>* const FoundKeep = CommanderBuildCatalog->Structures.Find(EIFStructureType::Keep))
		{
			KeepData = FoundKeep->LoadSynchronous();
		}
	}

	const UIFFactionRegistryDataAsset* const FactionRegistry = GS->GetFactionRegistry();
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();

	auto TraceFloorZ = [World](const FVector& Point) -> float
	{
		FCollisionObjectQueryParams GroundParams;
		GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFHomeSpawnGround), false);
		TArray<FHitResult> Hits;
		const FVector Start(Point.X, Point.Y, Point.Z + 800.f);
		const FVector End(Point.X, Point.Y, Point.Z - 1200.f);
		if (World->LineTraceMultiByObjectType(Hits, Start, End, GroundParams, QueryParams))
		{
			for (const FHitResult& Hit : Hits)
			{
				const UPrimitiveComponent* const HitComp = Hit.GetComponent();
				if (Hit.bBlockingHit && (!IsValid(HitComp) || !HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
				{
					return Hit.ImpactPoint.Z;
				}
			}
		}
		return Point.Z;
	};

	const int32 AssignCount = FMath::Min(ActiveTeams.Num(), HomeCandidates.Num());
	for (int32 Idx = 0; Idx < AssignCount; ++Idx)
	{
		const uint8 TeamId = ActiveTeams[Idx];
		AIFTerritory* const HomeTerr = HomeCandidates[Idx];
		HomeTerr->AssignMatchStartOwner(FGenericTeamId(TeamId));

		const FVector TerrLoc = HomeTerr->GetActorLocation();
		FVector TowardCenter = (FVector::ZeroVector - TerrLoc).GetSafeNormal2D();
		if (TowardCenter.IsNearlyZero())
		{
			TowardCenter = FVector::ForwardVector;
		}
		const FRotator FaceCenterRot = TowardCenter.Rotation();

		// Spawn starting Keep cleanly behind the Flag if this Home territory does not already have one.
		if (!HomeTerr->HasActiveKeep() && IsValid(KeepData))
		{
			FVector KeepLoc = TerrLoc - TowardCenter * 600.f;
			KeepLoc.Z = TraceFloorZ(KeepLoc);
			UClass* KeepClass = KeepData->StructureClassHard;
			if (!IsValid(KeepClass))
			{
				KeepClass = AIFStructure::StaticClass();
			}
			const FTransform KeepXf(FRotator(0.f, FaceCenterRot.Yaw, 0.f), KeepLoc);
			if (AIFStructure* const NewKeep = World->SpawnActorDeferred<AIFStructure>(
				KeepClass,
				KeepXf,
				HomeTerr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
			{
				NewKeep->InitializeStructure(KeepData, FGenericTeamId(TeamId), HomeTerr, false);
				NewKeep->FinishSpawning(KeepXf);
			}
		}

		// Position or spawn each faction's Hero / Commander facing the center of the battlefield.
		FVector SpawnLoc = TerrLoc + TowardCenter * 450.f;
		SpawnLoc.Z = TraceFloorZ(SpawnLoc) + 105.f;
		const FTransform HeroXf(FRotator(0.f, FaceCenterRot.Yaw, 0.f), SpawnLoc);

		if (TeamId == IFTeamIds::TeamA)
		{
			if (APlayerController* const PC = World->GetFirstPlayerController(); IsValid(PC))
			{
				if (APawn* const PlayerPawn = PC->GetPawn(); IsValid(PlayerPawn))
				{
					PlayerPawn->SetActorLocationAndRotation(
						HeroXf.GetLocation(),
						HeroXf.Rotator(),
						false,
						nullptr,
						ETeleportType::TeleportPhysics);
				}
				PC->SetControlRotation(FRotator(-12.f, FaceCenterRot.Yaw, 0.f));
			}
		}
		else
		{
			AIFCommanderCharacter* ExistingCommander = nullptr;
			if (IsValid(Registry))
			{
				TArray<AIFBaseCharacter*> TeamChars;
				Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamChars);
				for (AIFBaseCharacter* const Char : TeamChars)
				{
					if (AIFCommanderCharacter* const Cmd = Cast<AIFCommanderCharacter>(Char); IsValid(Cmd) && Cmd->IsAlive())
					{
						ExistingCommander = Cmd;
						break;
					}
				}
			}

			if (IsValid(ExistingCommander))
			{
				ExistingCommander->SetActorLocationAndRotation(
					HeroXf.GetLocation(),
					HeroXf.Rotator(),
					false,
					nullptr,
					ETeleportType::TeleportPhysics);
			}
			else if (IsValid(FactionRegistry))
			{
				const FIFFactionConfig& Config = FactionRegistry->GetFactionConfig(TeamId);
				if (UClass* const CmdClass = Config.CommanderClass.Get())
				{
					FActorSpawnParameters SpawnParams;
					SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
					if (AIFBaseCharacter* const NewCommander = World->SpawnActor<AIFBaseCharacter>(CmdClass, HeroXf, SpawnParams))
					{
						NewCommander->SetGenericTeamId(FGenericTeamId(TeamId));
						if (!IsValid(NewCommander->GetController()))
						{
							NewCommander->SpawnDefaultController();
						}
					}
				}
			}
		}

		UE_LOG(LogIronField, Log, TEXT("[IF-Match] Assigned Team %u home base -> %s (%s)"),
			TeamId, *HomeTerr->GetTerritoryName().ToString(), *HomeTerr->GetName());
	}

	if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
	{
		Economy->RefreshAllTeamNetRates();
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

void AIFGameMode::EliminateFaction(uint8 TeamId, bool bBroadcastStandings)
{
	AIFGameState* const GS = GetGameState<AIFGameState>();
	UWorld* const World = GetWorld();
	if (!IsValid(GS) || !IsValid(World) || GS->IsFactionEliminated(TeamId))
	{
		return;
	}

	GS->MarkFactionEliminated(TeamId, bBroadcastStandings);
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

void AIFGameMode::ClearPlayerRespawnCountdown(bool bBroadcastState)
{
	PlayerRespawnSecondsRemaining = 0;
	PlayerRespawnTotalSeconds = 0;
	PendingPlayerHero.Reset();
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PlayerRespawnCountdownTimerHandle);
	}
	if (bBroadcastState)
	{
		if (AIFGameState* const GS = GetGameState<AIFGameState>())
		{
			GS->SetPlayerRespawnState(0, 0, GS->GetPlayerRespawnState().bRespawnAtKeep);
		}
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
	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();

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
