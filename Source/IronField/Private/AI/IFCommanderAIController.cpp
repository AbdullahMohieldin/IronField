#include "AI/IFCommanderAIController.h"

#include "AI/IFAISettings.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFOrderTypes.h"
#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBatteringRam.h"
#include "Character/IFCommanderCharacter.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFSiegeTower.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"
#include "VisualLogger/VisualLoggerTypes.h"

namespace
{
	constexpr float HeroCombatTickIntervalSeconds = 0.40f;
	constexpr float DamageEvalCooldownSeconds = 2.0f;
	constexpr float DamageSampleWindowSeconds = 4.0f;
	constexpr float HeroRetreatHpPercent = 0.30f;
	constexpr float HeroResumeHpPercent = 0.70f;
	constexpr float HeroEmergencyRetreatHpPercent = 0.15f;
	constexpr float HeroRetreatCooldownSeconds = 6.0f;
	constexpr float HeroLastStandKeepHpPercent = 0.35f;
	constexpr float HeroEngageRadiusCm = 1050.f;
	constexpr int32 EscortSquadCount = 2;
	constexpr float RallyForwardOffsetCm = 900.f;
	constexpr float HeroKeepSafeRadiusCm = 500.f;
	constexpr float RallyReissueDistanceCm = 400.f;
	constexpr float EnemyBaseApproachOffsetCm = 550.f;
	constexpr float EnemyKeepStormRadiusCm = 1400.f;
	constexpr float ObjectiveReissueDistanceCm = 600.f;
	constexpr float ObjectiveSignatureDeltaCm = 450.f;
	constexpr float RallyGuardLeashCm = 800.f;
	constexpr float DefendGuardLeashCm = 1400.f;

	EIFUnitFSMState GetUnitFSMState(const AActor* Actor, bool* OutValid = nullptr)
	{
		const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Actor);
		const AIFUnitAIController* const UnitAI = IsValid(Unit) ? Cast<AIFUnitAIController>(Unit->GetController()) : nullptr;
		if (OutValid)
		{
			*OutValid = IsValid(UnitAI);
		}
		return IsValid(UnitAI) ? UnitAI->GetFSMState() : EIFUnitFSMState::Dead;
	}

	FVector ProjectEnemyBaseApproachLocation(const UWorld* World, const FIFCommanderSnapshot& Snapshot)
	{
		const FVector ToHomeDir = (Snapshot.HomeBaseLocation - Snapshot.NearestEnemyBaseLocation).GetSafeNormal2D();
		FVector ApproachLoc = ToHomeDir.IsNearlyZero()
			? Snapshot.NearestEnemyBaseLocation
			: (Snapshot.NearestEnemyBaseLocation + ToHomeDir * EnemyBaseApproachOffsetCm);
		if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			FNavLocation ProjectedObj;
			if (NavSys->ProjectPointToNavigation(ApproachLoc, ProjectedObj, FVector(600.f, 600.f, 400.f)))
			{
				ApproachLoc = ProjectedObj.Location;
			}
		}
		return ApproachLoc;
	}

	FVector ComputeNavProjectedRallyLocation(
		const UWorld* World,
		const FVector& HomeBaseLocation,
		const FVector& ObjectiveLocation)
	{
		if (HomeBaseLocation.IsNearlyZero())
		{
			return ObjectiveLocation;
		}

		FVector Dir = (ObjectiveLocation - HomeBaseLocation).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector::ForwardVector;
		}

		const FVector PrimaryDesired = HomeBaseLocation + Dir * RallyForwardOffsetCm;
		if (!IsValid(World))
		{
			return PrimaryDesired;
		}

		const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		if (!IsValid(NavSys))
		{
			return PrimaryDesired;
		}

		const FVector QueryExtent(300.f, 300.f, 400.f);
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(PrimaryDesired, Projected, QueryExtent))
		{
			return Projected.Location;
		}

		static constexpr float FallbackAnglesDeg[] = { 45.f, -45.f, 90.f, -90.f, 180.f };
		for (const float AngleDeg : FallbackAnglesDeg)
		{
			const FVector RotDir = Dir.RotateAngleAxis(AngleDeg, FVector::UpVector);
			const FVector Candidate = HomeBaseLocation + RotDir * RallyForwardOffsetCm;
			if (NavSys->ProjectPointToNavigation(Candidate, Projected, QueryExtent))
			{
				return Projected.Location;
			}
		}

		return PrimaryDesired;
	}

	bool IsCriticalStructure(EIFStructureType Type)
	{
		return Type == EIFStructureType::Keep
			|| Type == EIFStructureType::Barracks
			|| Type == EIFStructureType::Farm
			|| Type == EIFStructureType::GoldMine
			|| Type == EIFStructureType::PowerExtractor;
	}

	AIFStructure* FindNearestEnemySiegeTarget(
		const UIFCombatantRegistrySubsystem* Registry,
		FGenericTeamId MyTeamId,
		const FVector& Origin,
		bool bPreferWallOnly)
	{
		if (!IsValid(Registry))
		{
			return nullptr;
		}
		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);

		AIFStructure* Best = nullptr;
		float BestScore = FLT_MAX;
		for (AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive() || Struct->IsBreachedRubble())
			{
				continue;
			}
			if (IFTeamUtils::SolveAttitude(MyTeamId, Struct->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const EIFStructureType Type = Struct->GetStructureType();
			if (bPreferWallOnly)
			{
				if (Type != EIFStructureType::WallSegment)
				{
					continue;
				}
			}
			else if (Type != EIFStructureType::Gate && Type != EIFStructureType::WallSegment && Type != EIFStructureType::Keep)
			{
				continue;
			}

			float Score = FVector::Dist2D(Origin, Struct->GetActorLocation());
			if (!bPreferWallOnly && Type == EIFStructureType::Gate)
			{
				Score -= 450.f;
			}
			if (Score < BestScore)
			{
				BestScore = Score;
				Best = Struct;
			}
		}
		return Best;
	}
}

AIFCommanderAIController::AIFCommanderAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

void AIFCommanderAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(InPawn))
	{
		FGenericTeamId PawnTeam = Commander->GetGenericTeamId();
		if (PawnTeam == FGenericTeamId::NoTeam)
		{
			PawnTeam = Commander->GetDefaultTeamId();
		}
		SetGenericTeamId(PawnTeam);
	}
	else if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(InPawn))
	{
		SetGenericTeamId(BaseChar->GetGenericTeamId());
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterCommanderController(this, GetGenericTeamId());
		}
		if (MatchStartTimeSeconds < 0.0)
		{
			MatchStartTimeSeconds = World->GetTimeSeconds();
			ActivePersonalityPreset = DefaultPersonalityPreset;
			if (bRandomizePersonalityPerMatch)
			{
				constexpr EIFCommanderPersonalityPreset Presets[] = {
					EIFCommanderPersonalityPreset::Balanced,
					EIFCommanderPersonalityPreset::Aggressive,
					EIFCommanderPersonalityPreset::Defensive
				};
				const int32 Idx = FMath::RandRange(0, UE_ARRAY_COUNT(Presets) - 1);
				ActivePersonalityPreset = Presets[Idx];
			}
		}
	}

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(bEnableCommanderAI);
	}

	LastDecision.Reset();
	EconomyPlanner.Reset();
	RecentDamageSamples.Reset();
	bHasObjectiveLocation = false;
	bHasHeroMoveGoal = false;
	bCommanderRetreating = false;
	bCommanderInLastStand = false;

	if (!bEnableCommanderAI)
	{
		return;
	}

	if (!CatalogPreloadHandle.IsValid())
	{
		TArray<FSoftObjectPath> AssetPaths;
		FIFBasePlacementPlanner::GatherPreloadAssetPaths(GetWorld(), AssetPaths);
		if (!AssetPaths.IsEmpty())
		{
			CatalogPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(AssetPaths);
		}
	}

	BindEvents();
	StartMacroTimer();
	StartHeroCombatTimer();
}

void AIFCommanderAIController::OnUnPossess()
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCommanderController(this);
		}
	}
	StopMacroTimer();
	StopHeroCombatTimer();
	UnbindEvents();
	ResetDispatchedOrderCache();
	StopMovement();

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
	Super::OnUnPossess();
}

void AIFCommanderAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (CatalogPreloadHandle.IsValid())
	{
		CatalogPreloadHandle->CancelHandle();
		CatalogPreloadHandle.Reset();
	}
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCommanderController(this);
		}
	}
	StopMacroTimer();
	StopHeroCombatTimer();
	UnbindEvents();
	Super::EndPlay(EndPlayReason);
}

ETeamAttitude::Type AIFCommanderAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

void AIFCommanderAIController::HandleCommanderDied()
{
	StopHeroCombatTimer();
	StopMovement();
	ResetDispatchedOrderCache();
	bHasHeroMoveGoal = false;
	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
}

void AIFCommanderAIController::DeactivateCommanderAI()
{
	bEnableCommanderAI = false;
	StopMacroTimer();
	StopHeroCombatTimer();
	UnbindEvents();
	ResetDispatchedOrderCache();
	StopMovement();
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
}

void AIFCommanderAIController::NotifyFriendlyUnitUnderRangedFire(AActor* DamagedActor, AActor* AttackerActor)
{
	if (!bEnableCommanderAI || !IsValid(AttackerActor))
	{
		return;
	}
	if (IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(AttackerActor)) == ETeamAttitude::Hostile)
	{
		RequestThrottledDamageEval();
	}
}

const UIFCommanderPersonalityDataAsset* AIFCommanderAIController::ResolvePersonalityAsset() const
{
	if (const AIFCommanderCharacter* const CmdPawn = Cast<AIFCommanderCharacter>(GetPawn()); IsValid(CmdPawn))
	{
		if (const UIFCommanderPersonalityDataAsset* const PawnPersonality = CmdPawn->GetPersonalityAsset(); IsValid(PawnPersonality))
		{
			return PawnPersonality;
		}
	}
	return IsValid(PersonalityAsset) ? PersonalityAsset.Get() : nullptr;
}

FIFCommanderPresetProfile AIFCommanderAIController::GetEffectivePresetProfile() const
{
	if (const UIFCommanderPersonalityDataAsset* const ResolvedPersonality = ResolvePersonalityAsset())
	{
		return ResolvedPersonality->BuildProfile();
	}
	return FIFCommanderUtilityBrain::GetPresetProfile(ActivePersonalityPreset);
}

FString AIFCommanderAIController::GetActiveBuildGoalSummary() const
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	return EconomyPlanner.GetActiveBuildGoalSummary(Now);
}

#if ENABLE_VISUAL_LOG
void AIFCommanderAIController::GrabDebugSnapshot(FVisualLogEntry* Snapshot) const
{
	Super::GrabDebugSnapshot(Snapshot);
	if (!Snapshot)
	{
		return;
	}

	FVisualLogStatusCategory Category;
	Category.Category = TEXT("IronFieldCommander");
	Category.Add(TEXT("Team"), FString::Printf(TEXT("%u"), GetGenericTeamId().GetId()));
	Category.Add(TEXT("Preset"), GetEffectivePresetProfile().Label);
	Category.Add(TEXT("Intent"), FString::Printf(TEXT("%s (%.2f, Hold %.1fs)"),
		FIFCommanderUtilityBrain::IntentToString(LastDecision.ActiveIntent),
		LastDecision.WinningScore,
		LastDecision.HoldElapsedSeconds));
	Category.Add(TEXT("Scores"), FString::Printf(TEXT("Exp=%.2f Def=%.2f Aslt=%.2f Sge=%.2f Ret=%.2f"),
		LastDecision.Scoreboard.Expand,
		LastDecision.Scoreboard.Defend,
		LastDecision.Scoreboard.Assault,
		LastDecision.Scoreboard.Siege,
		LastDecision.Scoreboard.SmartRetreat));
	Category.Add(TEXT("Reason"), LastDecision.ReasonTag);
	Category.Add(TEXT("BuildGoal"), GetActiveBuildGoalSummary());
	Category.Add(TEXT("HeroState"), bCommanderInLastStand ? TEXT("LastStand") : (bCommanderRetreating ? TEXT("Retreating") : TEXT("Active")));
	Snapshot->Status.Add(MoveTemp(Category));
}
#endif

void AIFCommanderAIController::StartMacroTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	const UIFAISettings* const Settings = UIFAISettings::Get();
	const float Interval = IsValid(Settings) ? FMath::Max(0.25f, Settings->MacroEvalInterval) : 2.0f;
	// Staggered phase offset (+1.0s per team index) so factions never spike the same frame
	const float FirstDelay = 0.5f + static_cast<float>(GetGenericTeamId().GetId() % 4) * 1.0f;
	World->GetTimerManager().SetTimer(
		MacroTimerHandle,
		this,
		&AIFCommanderAIController::TickMacroStrategy,
		Interval,
		true,
		FirstDelay);
}

void AIFCommanderAIController::StopMacroTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MacroTimerHandle);
		World->GetTimerManager().ClearTimer(DamageReevalTimerHandle);
	}
}

void AIFCommanderAIController::StartHeroCombatTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			HeroCombatTimerHandle,
			this,
			&AIFCommanderAIController::TickHeroTactics,
			HeroCombatTickIntervalSeconds,
			true,
			0.25f);
	}
}

void AIFCommanderAIController::StopHeroCombatTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HeroCombatTimerHandle);
	}
}

void AIFCommanderAIController::BindEvents()
{
	UnbindEvents();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			StructureDamagedHandle = Registry->OnAnyStructureDamaged.AddUObject(this, &AIFCommanderAIController::HandleStructureDamaged);
		}
	}

	if (AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn()); IsValid(Commander))
	{
		BoundCommanderCharacter = Commander;
		CommanderRespawnedHandle = Commander->OnCommanderRespawned.AddUObject(this, &AIFCommanderAIController::HandleCommanderRespawned);
	}
}

void AIFCommanderAIController::UnbindEvents()
{
	if (StructureDamagedHandle.IsValid())
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->OnAnyStructureDamaged.Remove(StructureDamagedHandle);
			}
		}
		StructureDamagedHandle.Reset();
	}

	if (CommanderRespawnedHandle.IsValid())
	{
		if (AIFCommanderCharacter* const Commander = BoundCommanderCharacter.Get(); IsValid(Commander))
		{
			Commander->OnCommanderRespawned.Remove(CommanderRespawnedHandle);
		}
		CommanderRespawnedHandle.Reset();
		BoundCommanderCharacter.Reset();
	}

	for (const TWeakObjectPtr<AIFSiegeTower>& WeakTower : BoundSiegeTowers)
	{
		if (AIFSiegeTower* const Tower = WeakTower.Get(); IsValid(Tower))
		{
			Tower->OnSiegeRampNavReady.RemoveDynamic(this, &AIFCommanderAIController::HandleSiegeRampNavReady);
		}
	}
	BoundSiegeTowers.Reset();
}

void AIFCommanderAIController::HandleStructureDamaged(AIFStructure* Structure, AActor* InstigatorActor, float DamageAmount)
{
	UWorld* const World = GetWorld();
	if (!bEnableCommanderAI || !IsValid(World) || !IsValid(Structure) || DamageAmount <= 0.f)
	{
		return;
	}
	if (Structure->GetGenericTeamId() != GetGenericTeamId())
	{
		return;
	}

	if (IsCriticalStructure(Structure->GetStructureType()))
	{
		const UIFHealthComponent* const HP = Structure->GetHealthComponent();
		const float MaxHP = IsValid(HP) ? FMath::Max(1.f, HP->GetMaxHealth()) : 1000.f;
		RecentDamageSamples.Add({ World->GetTimeSeconds(), DamageAmount / MaxHP });
	}
	RequestThrottledDamageEval();
}

void AIFCommanderAIController::HandleCommanderRespawned(AIFCommanderCharacter* RespawnedCommander)
{
	if (!bEnableCommanderAI || !IsValid(RespawnedCommander))
	{
		return;
	}
	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	bHasHeroMoveGoal = false;
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}
	StartHeroCombatTimer();
}

void AIFCommanderAIController::RequestThrottledDamageEval()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !bEnableCommanderAI)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	const double Elapsed = Now - LastDamageEvalTimeSeconds;
	if (Elapsed >= DamageEvalCooldownSeconds)
	{
		LastDamageEvalTimeSeconds = Now;
		EvaluateMacroStrategy(true);
	}
	else if (!World->GetTimerManager().IsTimerActive(DamageReevalTimerHandle))
	{
		const float Delay = FMath::Max(0.1f, static_cast<float>(DamageEvalCooldownSeconds - Elapsed));
		World->GetTimerManager().SetTimer(
			DamageReevalTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (const UWorld* const W = GetWorld())
				{
					LastDamageEvalTimeSeconds = W->GetTimeSeconds();
				}
				EvaluateMacroStrategy(true);
			}),
			Delay,
			false);
	}
}

float AIFCommanderAIController::ComputeRecentCriticalDamageRatio(double NowSeconds) const
{
	float Sum = 0.f;
	for (const FCriticalDamageSample& Sample : RecentDamageSamples)
	{
		if ((NowSeconds - Sample.TimeSeconds) <= DamageSampleWindowSeconds)
		{
			Sum += Sample.DamageRatio;
		}
	}
	return Sum;
}

void AIFCommanderAIController::TickMacroStrategy()
{
	EvaluateMacroStrategy(false);
}

void AIFCommanderAIController::EvaluateMacroStrategy(bool bEventTriggered)
{
	UWorld* const World = GetWorld();
	if (!bEnableCommanderAI || !IsValid(World))
	{
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	RecentDamageSamples.RemoveAll([Now](const FCriticalDamageSample& Sample)
	{
		return (Now - Sample.TimeSeconds) > DamageSampleWindowSeconds;
	});

	FIFCommanderSnapshot Snapshot;
	FIFCommanderSnapshotBuilder::BuildSnapshot(
		World,
		GetGenericTeamId(),
		Cast<AIFCommanderCharacter>(GetPawn()),
		MatchStartTimeSeconds,
		ComputeRecentCriticalDamageRatio(Now),
		Snapshot);

	const FIFCommanderPresetProfile Preset = GetEffectivePresetProfile();
	FIFCommanderHysteresisConfig Hysteresis;
	if (const UIFCommanderPersonalityDataAsset* const ResolvedPersonality = ResolvePersonalityAsset())
	{
		Hysteresis = ResolvedPersonality->BuildHysteresisConfig();
	}
	else if (const UIFAISettings* const Settings = UIFAISettings::Get(); IsValid(Settings))
	{
		Hysteresis.IntentInertiaBonus = Settings->IntentInertiaBonus;
		Hysteresis.MinIntentHoldSeconds = Settings->MinIntentHoldSeconds;
		Hysteresis.UrgentOverrideMargin = Settings->UrgentOverrideMargin;
	}

	LastDecision = FIFCommanderUtilityBrain::Evaluate(Snapshot, LastDecision, Preset, Hysteresis, bEventTriggered);

	if (LastDecision.bIntentChanged)
	{
		UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Team %u Intent -> %s (%.2f, %s)"),
			Now,
			GetGenericTeamId().GetId(),
			FIFCommanderUtilityBrain::IntentToString(LastDecision.ActiveIntent),
			LastDecision.WinningScore,
			*LastDecision.ReasonTag);
	}

	// Independent 4-tier economy ledger runs every macro tick
	EconomyPlanner.ExecuteMacroTick(World, Snapshot, Preset, LastDecision.ActiveIntent);

	// Dispatch squad & siege orders through UIFSquadCommandSubsystem
	DispatchSquadAndSiegeOrders(Snapshot, LastDecision.ActiveIntent);
}

void AIFCommanderAIController::BindTrackedSiegeTowers(const TArray<AIFSiegeEngine*>& FriendlyEngines)
{
	for (AIFSiegeEngine* const Engine : FriendlyEngines)
	{
		if (AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(Engine); IsValid(Tower) && !BoundSiegeTowers.Contains(Tower))
		{
			Tower->OnSiegeRampNavReady.AddDynamic(this, &AIFCommanderAIController::HandleSiegeRampNavReady);
			BoundSiegeTowers.Add(Tower);
		}
	}
}

void AIFCommanderAIController::HandleSiegeRampNavReady(AIFSiegeTower* SiegeTower)
{
	UWorld* const World = GetWorld();
	if (!bEnableCommanderAI || !IsValid(World) || !IsValid(SiegeTower))
	{
		return;
	}
	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(SquadCmd) || !IsValid(Registry))
	{
		return;
	}

	// Transition friendly combat units onto the docked wall deck
	const AIFStructure* const DockedWall = SiegeTower->GetDockedWall();
	const FVector WallDeckLocation = IsValid(DockedWall)
		? (DockedWall->GetActorLocation() + FVector(0.f, 0.f, 450.f))
		: (SiegeTower->GetActorLocation() + SiegeTower->GetActorForwardVector() * 350.f + FVector(0.f, 0.f, 450.f));

	TArray<AIFBaseCharacter*> TeamChars;
	Registry->GetCharactersForTeam(GetGenericTeamId(), TeamChars);
	TArray<AActor*> AssaultRecipients;
	for (AIFBaseCharacter* const Char : TeamChars)
	{
		if (AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
			IsValid(Unit) && Unit->IsAlive() && !Unit->IsWorkerUnit() && !IsValid(Unit->GetAssignedSiegeCrew()))
		{
			AssaultRecipients.Add(Unit);
		}
	}

	if (!AssaultRecipients.IsEmpty())
	{
		FIFTacticalOrder Order;
		Order.Source = EIFTacticalOrderSource::AICommander;
		Order.Type = EIFOrderType::AttackMove;
		Order.Formation = EIFTacticalFormationType::Line;
		Order.TargetLocation = WallDeckLocation;
		Order.FacingYaw = SiegeTower->GetActorRotation().Yaw;
		SquadCmd->DispatchOrder(GetGenericTeamId(), AssaultRecipients, Order);
	}
}

void AIFCommanderAIController::ResetDispatchedOrderCache()
{
	bHasDispatchedMainOrder = false;
	LastDispatchedIntent = EIFCommanderIntent::None;
	LastDispatchedOrderType = EIFOrderType::Stop;
	LastDispatchedFormation = EIFTacticalFormationType::Line;
	LastDispatchedObjectiveLocation = FVector::ZeroVector;
	LastDispatchedTargetActor.Reset();
	DispatchedMainOrderUnits.Reset();
	RalliedReinforcementUnits.Reset();
	CurrentRallyLocation = FVector::ZeroVector;
	LastEscortTargetActor.Reset();
	DispatchedEscortUnits.Reset();
}

int32 AIFCommanderAIController::GetRalliedUnitCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AActor>& WeakUnit : RalliedReinforcementUnits)
	{
		if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(WeakUnit.Get()); IsValid(Unit) && Unit->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

int32 AIFCommanderAIController::GetDispatchedMainUnitCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AActor>& WeakUnit : DispatchedMainOrderUnits)
	{
		if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(WeakUnit.Get()); IsValid(Unit) && Unit->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

bool AIFCommanderAIController::IsUnitRallied(const AActor* Unit) const
{
	if (!IsValid(Unit))
	{
		return false;
	}
	return RalliedReinforcementUnits.Contains(const_cast<AActor*>(Unit));
}

bool AIFCommanderAIController::IsUnitDispatchedMain(const AActor* Unit) const
{
	if (!IsValid(Unit))
	{
		return false;
	}
	return DispatchedMainOrderUnits.Contains(const_cast<AActor*>(Unit));
}

void AIFCommanderAIController::AssignSiegeCrewOrders(
	UIFSquadCommandSubsystem& SquadCmd,
	const TArray<AIFBaseCharacter*>& TeamChars,
	const TArray<AIFSiegeEngine*>& FriendlyEngines,
	TSet<AIFUnitCharacter*>& OutReservedCrewUnits)
{
	for (AIFSiegeEngine* const Engine : FriendlyEngines)
	{
		if (!IsValid(Engine) || !Engine->IsAlive())
		{
			continue;
		}
		UIFSiegeCrewComponent* const Crew = Engine->GetSiegeCrewComponent();
		if (!IsValid(Crew) || !Crew->HasOpenSlot())
		{
			continue;
		}
		for (AIFBaseCharacter* const Char : TeamChars)
		{
			if (!Crew->HasOpenSlot())
			{
				break;
			}
			AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
			if (!IsValid(Unit) || !Unit->IsAlive() || Unit->GetUnitRole() != EIFUnitRole::Melee
				|| IsValid(Unit->GetAssignedSiegeCrew()) || OutReservedCrewUnits.Contains(Unit))
			{
				continue;
			}
			FIFTacticalOrder CrewOrder;
			CrewOrder.Source = EIFTacticalOrderSource::AICommander;
			CrewOrder.Type = EIFOrderType::CrewSiegeEngine;
			CrewOrder.TargetActor = Engine;
			AActor* SingleRecipient[1] = { Unit };
			SquadCmd.DispatchOrder(GetGenericTeamId(), SingleRecipient, CrewOrder);
			OutReservedCrewUnits.Add(Unit);
		}
	}
}

void AIFCommanderAIController::DispatchEscortOrders(
	UIFSquadCommandSubsystem& SquadCmd,
	AIFCommanderCharacter* Hero,
	const TArray<AActor*>& EscortRecipients)
{
	if (EscortRecipients.IsEmpty() || !IsValid(Hero))
	{
		LastEscortTargetActor.Reset();
		DispatchedEscortUnits.Reset();
		return;
	}

	const bool bEscortTargetChanged = (LastEscortTargetActor.Get() != Hero);
	TArray<AActor*> EscortToDispatch;
	TSet<TWeakObjectPtr<AActor>> CurrentEscortSet;
	CurrentEscortSet.Reserve(EscortRecipients.Num());

	for (AActor* const EscortActor : EscortRecipients)
	{
		CurrentEscortSet.Add(EscortActor);
		bool bNeedsOrder = bEscortTargetChanged || !DispatchedEscortUnits.Contains(EscortActor);
		if (!bNeedsOrder)
		{
			bool bHasAI = false;
			const EIFUnitFSMState State = GetUnitFSMState(EscortActor, &bHasAI);
			bNeedsOrder = bHasAI && (State == EIFUnitFSMState::IdleGuard);
		}
		if (bNeedsOrder)
		{
			EscortToDispatch.Add(EscortActor);
		}
	}

	if (!EscortToDispatch.IsEmpty())
	{
		FIFTacticalOrder EscortOrder;
		EscortOrder.Source = EIFTacticalOrderSource::AICommander;
		EscortOrder.Type = EIFOrderType::FollowActor;
		EscortOrder.Formation = EIFTacticalFormationType::Line;
		EscortOrder.TargetActor = Hero;
		SquadCmd.DispatchOrder(GetGenericTeamId(), EscortToDispatch, EscortOrder);
	}
	LastEscortTargetActor = Hero;
	DispatchedEscortUnits = MoveTemp(CurrentEscortSet);
}

void AIFCommanderAIController::StageOrFlushRallyWave(
	UIFSquadCommandSubsystem& SquadCmd,
	const FIFCommanderSnapshot& Snapshot,
	const FVector& ObjectiveLoc,
	const FVector& RallyLocation,
	const TArray<AActor*>& PendingWaveUnits,
	TArray<AActor*>& InOutUnitsToDispatch,
	TSet<TWeakObjectPtr<AActor>>& InOutNextDispatchedSet,
	bool& OutFlushedRallyWave)
{
	OutFlushedRallyWave = false;
	const int32 WaveThreshold = FMath::Max(1, MinReinforcementWaveSize);
	if (PendingWaveUnits.Num() >= WaveThreshold)
	{
		for (AActor* const WaveActor : PendingWaveUnits)
		{
			InOutUnitsToDispatch.Add(WaveActor);
			InOutNextDispatchedSet.Add(WaveActor);
		}
		OutFlushedRallyWave = true;
		return;
	}

	if (PendingWaveUnits.IsEmpty())
	{
		RalliedReinforcementUnits.Reset();
		return;
	}

	TArray<AActor*> RallyUnitsToDispatch;
	TSet<TWeakObjectPtr<AActor>> NextRalliedSet;
	NextRalliedSet.Reserve(PendingWaveUnits.Num());

	for (AActor* const WaveActor : PendingWaveUnits)
	{
		const bool bAlreadyRallied = RalliedReinforcementUnits.Contains(WaveActor);
		bool bNeedsRallyOrder = !bAlreadyRallied;
		if (!bNeedsRallyOrder)
		{
			bool bHasAI = false;
			const EIFUnitFSMState State = GetUnitFSMState(WaveActor, &bHasAI);
			bNeedsRallyOrder = bHasAI
				&& (State == EIFUnitFSMState::IdleGuard)
				&& (FVector::Dist2D(WaveActor->GetActorLocation(), RallyLocation) > RallyReissueDistanceCm);
		}

		if (bNeedsRallyOrder)
		{
			RallyUnitsToDispatch.Add(WaveActor);
		}
		else if (bAlreadyRallied)
		{
			NextRalliedSet.Add(WaveActor);
		}
	}

	if (!RallyUnitsToDispatch.IsEmpty())
	{
		FIFTacticalOrder RallyOrder;
		RallyOrder.Source = EIFTacticalOrderSource::AICommander;
		RallyOrder.Type = EIFOrderType::GuardAnchor;
		RallyOrder.Formation = EIFTacticalFormationType::Square;
		RallyOrder.TargetLocation = RallyLocation;
		const FVector RallyDir = (ObjectiveLoc - Snapshot.HomeBaseLocation).GetSafeNormal2D();
		RallyOrder.FacingYaw = RallyDir.IsNearlyZero() ? 0.f : RallyDir.Rotation().Yaw;
		RallyOrder.LeashRadiusCm = RallyGuardLeashCm;

		const FIFOrderDispatchResult RallyResult = SquadCmd.DispatchOrder(GetGenericTeamId(), RallyUnitsToDispatch, RallyOrder);
		if (RallyResult.AcceptedCount > 0)
		{
			for (AActor* const RalliedActor : RallyUnitsToDispatch)
			{
				NextRalliedSet.Add(RalliedActor);
			}
		}
	}

	RalliedReinforcementUnits = MoveTemp(NextRalliedSet);
}

void AIFCommanderAIController::DispatchSquadAndSiegeOrders(const FIFCommanderSnapshot& Snapshot, EIFCommanderIntent Intent)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(SquadCmd) || !IsValid(Registry))
	{
		return;
	}

	TArray<AIFBaseCharacter*> TeamChars;
	TArray<AIFSiegeEngine*> FriendlyEngines;
	Registry->GetCharactersForTeam(GetGenericTeamId(), TeamChars);
	Registry->GetSiegeEnginesForTeam(GetGenericTeamId(), FriendlyEngines);
	BindTrackedSiegeTowers(FriendlyEngines);

	// 1. Assign Melee crew to any under-crewed mobile siege engine.
	TSet<AIFUnitCharacter*> ReservedCrewUnits;
	AssignSiegeCrewOrders(*SquadCmd, TeamChars, FriendlyEngines, ReservedCrewUnits);

	// 2. Split free combat units into Escort + Main Army.
	TArray<AActor*> EscortRecipients;
	TArray<AActor*> MainRecipients;
	AIFCommanderCharacter* const Hero = Cast<AIFCommanderCharacter>(GetPawn());
	const bool bCanEscort = IsValid(Hero) && Hero->IsAlive() && !bCommanderRetreating && Intent != EIFCommanderIntent::SmartRetreat;

	for (AIFBaseCharacter* const Char : TeamChars)
	{
		AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
		if (!IsValid(Unit) || !Unit->IsAlive() || Unit->IsWorkerUnit()
			|| IsValid(Unit->GetAssignedSiegeCrew()) || ReservedCrewUnits.Contains(Unit))
		{
			continue;
		}
		if (bCanEscort && EscortRecipients.Num() < EscortSquadCount && Unit->GetUnitRole() == EIFUnitRole::Melee)
		{
			EscortRecipients.Add(Unit);
		}
		else
		{
			MainRecipients.Add(Unit);
		}
	}

	DispatchEscortOrders(*SquadCmd, Hero, EscortRecipients);

	// 3. Resolve primary objective and dispatch Siege Engine orders.
	FVector ObjectiveLoc = Snapshot.HomeBaseLocation;
	EIFOrderType MainOrderType = EIFOrderType::AttackMove;
	AActor* MainTargetActor = nullptr;

	switch (Intent)
	{
	case EIFCommanderIntent::Expand:
		if (!Snapshot.NeutralTerritories.IsEmpty())
		{
			ObjectiveLoc = Snapshot.NeutralTerritories[0].FlagLocation;
		}
		else if (Snapshot.bHasCapturedTerritoryNeedingKeep)
		{
			for (const FIFCommanderTerritoryInfo& Owned : Snapshot.OwnedTerritories)
			{
				if (!Owned.bHasActiveKeep)
				{
					ObjectiveLoc = Owned.Location;
					break;
				}
			}
		}
		break;

	case EIFCommanderIntent::Defend:
		if (Snapshot.LocalAttackerCount > 0 && !Snapshot.PrimaryThreatLocation.IsNearlyZero())
		{
			ObjectiveLoc = Snapshot.PrimaryThreatLocation;
		}
		else
		{
			MainOrderType = EIFOrderType::GuardAnchor;
			ObjectiveLoc = Snapshot.HomeBaseLocation;
		}
		break;

	case EIFCommanderIntent::Assault:
		if (Snapshot.bHasEnemyBase)
		{
			ObjectiveLoc = ProjectEnemyBaseApproachLocation(World, Snapshot);
			MainTargetActor = Snapshot.NearestEnemyKeep.Get();
		}
		break;

	case EIFCommanderIntent::Siege:
		if (Snapshot.bHasEnemyBase)
		{
			ObjectiveLoc = ProjectEnemyBaseApproachLocation(World, Snapshot);
			for (AIFSiegeEngine* const Engine : FriendlyEngines)
			{
				if (!IsValid(Engine) || !Engine->IsAlive())
				{
					continue;
				}
				const bool bIsTower = (Cast<AIFSiegeTower>(Engine) != nullptr);
				AIFStructure* const SiegeTarget = FindNearestEnemySiegeTarget(Registry, GetGenericTeamId(), Engine->GetActorLocation(), bIsTower);
				if (IsValid(SiegeTarget))
				{
					FIFTacticalOrder SiegeOrder;
					SiegeOrder.Source = EIFTacticalOrderSource::AICommander;
					SiegeOrder.Type = bIsTower ? EIFOrderType::DockWall : EIFOrderType::AttackTarget;
					SiegeOrder.TargetActor = SiegeTarget;
					SiegeOrder.TargetLocation = SiegeTarget->GetActorLocation();
					AActor* SingleEngine[1] = { Engine };
					SquadCmd->DispatchOrder(GetGenericTeamId(), SingleEngine, SiegeOrder);
				}
			}
		}
		break;

	case EIFCommanderIntent::SmartRetreat:
		MainOrderType = EIFOrderType::MoveTo;
		ObjectiveLoc = Snapshot.HomeBaseLocation;
		break;

	default:
		break;
	}

	CurrentObjectiveLocation = ObjectiveLoc;
	bHasObjectiveLocation = !ObjectiveLoc.IsNearlyZero();
	CachedHomeBaseLocation = Snapshot.HomeBaseLocation;
	const FVector RallyLocation = ComputeNavProjectedRallyLocation(World, Snapshot.HomeBaseLocation, ObjectiveLoc);
	CurrentRallyLocation = RallyLocation;

	if (MainRecipients.IsEmpty())
	{
		DispatchedMainOrderUnits.Reset();
		RalliedReinforcementUnits.Reset();
		return;
	}
	if (!bHasObjectiveLocation)
	{
		return;
	}

	const bool bIsOffensiveIntent =
		Intent == EIFCommanderIntent::Assault
		|| Intent == EIFCommanderIntent::Siege
		|| Intent == EIFCommanderIntent::Expand;

	EIFTacticalFormationType MainFormation = EIFTacticalFormationType::Line;
	if (MainOrderType == EIFOrderType::GuardAnchor)
	{
		MainFormation = EIFTacticalFormationType::Circle;
	}
	else if (bIsOffensiveIntent)
	{
		MainFormation = EIFTacticalFormationType::Square;
	}

	const bool bOrderSignatureChanged =
		!bHasDispatchedMainOrder
		|| LastDispatchedIntent != Intent
		|| LastDispatchedOrderType != MainOrderType
		|| LastDispatchedFormation != MainFormation
		|| LastDispatchedTargetActor.Get() != MainTargetActor
		|| FVector::Dist2D(LastDispatchedObjectiveLocation, ObjectiveLoc) > ObjectiveSignatureDeltaCm;

	const bool bUseRallyWave =
		bIsOffensiveIntent
		&& !bOrderSignatureChanged
		&& Snapshot.LocalAttackerCount == 0
		&& !Snapshot.HomeBaseLocation.IsNearlyZero();

	const bool bCanStormEnemyKeep = (Intent == EIFCommanderIntent::Assault || Intent == EIFCommanderIntent::Siege)
		&& Snapshot.NearestEnemyKeep.IsValid()
		&& Snapshot.NearestEnemyKeep->IsStructureAlive();

	const bool bImmediateDispatchAll =
		!bUseRallyWave
		&& (Intent == EIFCommanderIntent::Defend
			|| Intent == EIFCommanderIntent::SmartRetreat
			|| bOrderSignatureChanged);

	if (!bUseRallyWave)
	{
		RalliedReinforcementUnits.Reset();
	}

	TArray<AActor*> ArrivedAttackUnits;
	TArray<AActor*> UnitsToDispatch;
	TArray<AActor*> PendingWaveUnits;
	TSet<TWeakObjectPtr<AActor>> NextDispatchedMainSet;
	NextDispatchedMainSet.Reserve(MainRecipients.Num());

	for (AActor* const Actor : MainRecipients)
	{
		bool bHasAI = false;
		const EIFUnitFSMState UnitState = GetUnitFSMState(Actor, &bHasAI);

		if (bCanStormEnemyKeep && !bImmediateDispatchAll && bHasAI
			&& UnitState == EIFUnitFSMState::IdleGuard
			&& FVector::Dist2D(Actor->GetActorLocation(), Snapshot.NearestEnemyBaseLocation) <= EnemyKeepStormRadiusCm)
		{
			ArrivedAttackUnits.Add(Actor);
			NextDispatchedMainSet.Add(Actor);
			continue;
		}

		if (bUseRallyWave)
		{
			if (!DispatchedMainOrderUnits.Contains(Actor))
			{
				PendingWaveUnits.Add(Actor);
				continue;
			}
			NextDispatchedMainSet.Add(Actor);
			if (bHasAI && UnitState == EIFUnitFSMState::IdleGuard
				&& FVector::Dist2D(Actor->GetActorLocation(), ObjectiveLoc) > ObjectiveReissueDistanceCm)
			{
				UnitsToDispatch.Add(Actor);
			}
			continue;
		}

		NextDispatchedMainSet.Add(Actor);
		const bool bNeedsOrder = bOrderSignatureChanged
			|| !DispatchedMainOrderUnits.Contains(Actor)
			|| (bHasAI && UnitState == EIFUnitFSMState::IdleGuard
				&& FVector::Dist2D(Actor->GetActorLocation(), ObjectiveLoc) > ObjectiveReissueDistanceCm);
		if (bNeedsOrder)
		{
			UnitsToDispatch.Add(Actor);
		}
	}

	bool bFlushedRallyWave = false;
	if (bUseRallyWave)
	{
		StageOrFlushRallyWave(*SquadCmd, Snapshot, ObjectiveLoc, RallyLocation, PendingWaveUnits, UnitsToDispatch, NextDispatchedMainSet, bFlushedRallyWave);
	}

	if (!ArrivedAttackUnits.IsEmpty())
	{
		FIFTacticalOrder AttackKeepOrder;
		AttackKeepOrder.Source = EIFTacticalOrderSource::AICommander;
		AttackKeepOrder.Type = EIFOrderType::AttackTarget;
		AttackKeepOrder.TargetActor = Snapshot.NearestEnemyKeep.Get();
		AttackKeepOrder.TargetLocation = Snapshot.NearestEnemyKeep->GetActorLocation();
		SquadCmd->DispatchOrder(GetGenericTeamId(), ArrivedAttackUnits, AttackKeepOrder);
	}

	bool bShouldUpdateCache = true;
	if (!UnitsToDispatch.IsEmpty())
	{
		FIFTacticalOrder MainOrder;
		MainOrder.Source = EIFTacticalOrderSource::AICommander;
		MainOrder.Type = MainOrderType;
		MainOrder.Formation = MainFormation;
		MainOrder.TargetLocation = ObjectiveLoc;
		MainOrder.TargetActor = MainTargetActor;
		const FVector Dir = (ObjectiveLoc - Snapshot.HomeBaseLocation).GetSafeNormal2D();
		MainOrder.FacingYaw = Dir.IsNearlyZero() ? 0.f : Dir.Rotation().Yaw;
		if (MainOrderType == EIFOrderType::GuardAnchor)
		{
			MainOrder.LeashRadiusCm = DefendGuardLeashCm;
		}
		const FIFOrderDispatchResult DispatchResult = SquadCmd->DispatchOrder(GetGenericTeamId(), UnitsToDispatch, MainOrder);
		bShouldUpdateCache = (DispatchResult.AcceptedCount > 0);
	}

	if (bShouldUpdateCache)
	{
		bHasDispatchedMainOrder = true;
		LastDispatchedIntent = Intent;
		LastDispatchedOrderType = MainOrderType;
		LastDispatchedFormation = MainFormation;
		LastDispatchedObjectiveLocation = ObjectiveLoc;
		LastDispatchedTargetActor = MainTargetActor;
		DispatchedMainOrderUnits = MoveTemp(NextDispatchedMainSet);
		if (bFlushedRallyWave)
		{
			RalliedReinforcementUnits.Reset();
		}
	}
}

void AIFCommanderAIController::TickHeroTactics()
{
	UWorld* const World = GetWorld();
	AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	if (!bEnableCommanderAI || !IsValid(World) || !IsValid(Commander) || Commander->IsDead())
	{
		return;
	}

	UpdateDynamicGateControls();

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		StopMovement();
		return;
	}

	const UIFHealthComponent* const HeroHP = Commander->GetHealthComponent();
	const float HpPct = IsValid(HeroHP) ? HeroHP->GetHealthPercent() : 1.f;
	const double Now = World->GetTimeSeconds();

	// Find friendly Keep & health for Schmitt-trigger retreat / Last Stand
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	const AIFStructure* FriendlyKeep = nullptr;
	float KeepHpPct = 0.f;
	if (IsValid(Registry))
	{
		TArray<AIFStructure*> FriendlyStructs;
		Registry->GetStructuresForTeam(GetGenericTeamId(), FriendlyStructs);
		for (const AIFStructure* const Struct : FriendlyStructs)
		{
			if (IsValid(Struct) && Struct->IsKeep() && Struct->IsStructureAlive())
			{
				FriendlyKeep = Struct;
				if (const UIFHealthComponent* const KeepHP = Struct->GetHealthComponent(); IsValid(KeepHP))
				{
					KeepHpPct = KeepHP->GetHealthPercent();
				}
				break;
			}
		}
	}

	const FVector SelfLoc = Commander->GetActorLocation();
	const FVector AnchorLoc = bHasObjectiveLocation ? CurrentObjectiveLocation : SelfLoc;
	AActor* Hostile = nullptr;
	int32 NearbyHostiles = 0;
	if (IsValid(Registry))
	{
		Registry->FindNearestHostileBounded(SelfLoc, HeroEngageRadiusCm, GetGenericTeamId(), Hostile, AnchorLoc, 1600.f, true, Commander);
		TArray<AIFBaseCharacter*> HostileChars;
		Registry->FindHostileCharactersInRadius(SelfLoc, HeroEngageRadiusCm, GetGenericTeamId(), HostileChars, Commander);
		NearbyHostiles = HostileChars.Num();
	}

	// Schmitt-trigger retreat (<=30% retreat, >=70% resume, <=15% emergency, Last Stand when Keep <35% HP)
	const bool bKeepAlive = IsValid(FriendlyKeep);
	bCommanderInLastStand = !bKeepAlive || (KeepHpPct < HeroLastStandKeepHpPercent);
	if (bCommanderInLastStand)
	{
		bCommanderRetreating = false;
	}
	else
	{
		const bool bEmergency = (HpPct <= HeroEmergencyRetreatHpPercent && NearbyHostiles > 0);
		const bool bStandard = (HpPct <= HeroRetreatHpPercent && NearbyHostiles > 0
			&& (Now - LastResumeTimeSeconds) >= HeroRetreatCooldownSeconds);
		if (!bCommanderRetreating && (bEmergency || bStandard))
		{
			bCommanderRetreating = true;
			LastRetreatStartTimeSeconds = Now;
			bHasHeroMoveGoal = false;
		}
		else if (bCommanderRetreating && HpPct >= HeroResumeHpPercent
			&& (Now - LastRetreatStartTimeSeconds) >= HeroRetreatCooldownSeconds)
		{
			bCommanderRetreating = false;
			LastResumeTimeSeconds = Now;
			bHasHeroMoveGoal = false;
		}
	}

	const FVector HomeLoc = !CachedHomeBaseLocation.IsNearlyZero()
		? CachedHomeBaseLocation
		: (bKeepAlive ? FriendlyKeep->GetActorLocation() : FVector::ZeroVector);

	auto ResolveSafeHeroGoal = [&](const FVector& DesiredGoal) -> FVector
	{
		if (!HomeLoc.IsNearlyZero() && FVector::Dist2D(DesiredGoal, HomeLoc) < HeroKeepSafeRadiusCm)
		{
			if (!CurrentRallyLocation.IsNearlyZero() && FVector::Dist2D(CurrentRallyLocation, HomeLoc) >= HeroKeepSafeRadiusCm)
			{
				return CurrentRallyLocation;
			}
			const FVector DirTarget = (bHasObjectiveLocation && FVector::Dist2D(CurrentObjectiveLocation, HomeLoc) >= HeroKeepSafeRadiusCm)
				? CurrentObjectiveLocation
				: HomeLoc;
			return ComputeNavProjectedRallyLocation(World, HomeLoc, DirTarget);
		}
		return DesiredGoal;
	};

	if (bCommanderRetreating && bKeepAlive)
	{
		const FVector RetreatSpot = ResolveSafeHeroGoal(FriendlyKeep->GetActorLocation());
		if (FVector::DistSquared2D(SelfLoc, RetreatSpot) > FMath::Square(260.f))
		{
			if (!bHasHeroMoveGoal || FVector::DistSquared2D(LastHeroMoveGoal, RetreatSpot) > FMath::Square(200.f) || GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				LastHeroMoveGoal = RetreatSpot;
				bHasHeroMoveGoal = true;
				MoveToLocation(RetreatSpot, 140.f, true, true, true, false);
			}
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			StopMovement();
		}
		return;
	}

	// Engage nearest hostile
	if (IsValid(Hostile))
	{
		const AIFStructure* const HostileStruct = Cast<AIFStructure>(Hostile);
		const FVector TargetPt = IsValid(HostileStruct) ? HostileStruct->GetClosestSurfacePoint2D(SelfLoc) : Hostile->GetActorLocation();
		const float Dist2D = FVector::Dist2D(SelfLoc, TargetPt);
		const FVector ToTarget = (TargetPt - SelfLoc).GetSafeNormal2D();
		UIFPlayerCombatComponent* const Combat = Commander->GetCommanderCombatComponent();

		if (Dist2D <= 205.f)
		{
			if (GetMoveStatus() == EPathFollowingStatus::Moving)
			{
				StopMovement();
			}
			bHasHeroMoveGoal = false;
			if (!ToTarget.IsNearlyZero())
			{
				const FRotator FaceRot(0.f, ToTarget.Rotation().Yaw, 0.f);
				SetControlRotation(FaceRot);
				Commander->SetActorRotation(FaceRot);
			}
			if (IsValid(Combat) && Combat->IsCombatReady() && !Combat->IsAttacking())
			{
				Combat->RequestAttack();
			}
			return;
		}

		if (Dist2D >= 260.f && Dist2D <= 540.f && IsValid(Combat) && Combat->IsCombatReady() && Combat->GetLeapSlamCooldownRemaining() <= 0.f)
		{
			if (!ToTarget.IsNearlyZero())
			{
				const FRotator FaceRot(0.f, ToTarget.Rotation().Yaw, 0.f);
				SetControlRotation(FaceRot);
				Commander->SetActorRotation(FaceRot);
			}
			if (Combat->RequestLeapSlam())
			{
				return;
			}
		}

		if (!bHasHeroMoveGoal || FVector::DistSquared2D(LastHeroMoveGoal, TargetPt) > FMath::Square(120.f) || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			LastHeroMoveGoal = TargetPt;
			bHasHeroMoveGoal = true;
			MoveToLocation(TargetPt, 110.f, true, true, true, false);
		}
		return;
	}

	// Advance to current macro objective
	if (bHasObjectiveLocation)
	{
		const FVector AdvanceGoal = ResolveSafeHeroGoal(CurrentObjectiveLocation);
		if (FVector::DistSquared2D(SelfLoc, AdvanceGoal) > FMath::Square(240.f))
		{
			if (!bHasHeroMoveGoal || FVector::DistSquared2D(LastHeroMoveGoal, AdvanceGoal) > FMath::Square(220.f) || GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				LastHeroMoveGoal = AdvanceGoal;
				bHasHeroMoveGoal = true;
				MoveToLocation(AdvanceGoal, 140.f, true, true, true, false);
			}
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			StopMovement();
			bHasHeroMoveGoal = false;
		}
	}
	else if (GetMoveStatus() == EPathFollowingStatus::Moving)
	{
		StopMovement();
		bHasHeroMoveGoal = false;
	}
}

void AIFCommanderAIController::UpdateDynamicGateControls()
{
	UWorld* const World = GetWorld();
	const UIFCombatantRegistrySubsystem* const Registry = IsValid(World) ? World->GetSubsystem<UIFCombatantRegistrySubsystem>() : nullptr;
	if (!IsValid(Registry))
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	constexpr double GateHysteresisSeconds = 1.75;
	const bool bSallyingOut = (LastDecision.ActiveIntent == EIFCommanderIntent::Expand
		|| LastDecision.ActiveIntent == EIFCommanderIntent::Assault
		|| LastDecision.ActiveIntent == EIFCommanderIntent::Siege);

	TArray<AIFStructure*> FriendlyStructs;
	TArray<AIFBaseCharacter*> AllChars;
	Registry->GetStructuresForTeam(GetGenericTeamId(), FriendlyStructs);
	Registry->GetAllCharacters(AllChars);

	for (AIFStructure* const Struct : FriendlyStructs)
	{
		AIFGateDoor* const Gate = Cast<AIFGateDoor>(Struct);
		if (!IsValid(Gate) || !Gate->IsStructureAlive())
		{
			continue;
		}

		const FVector GateLoc = Gate->GetActorLocation();
		bool bFriendlyNear = false;
		bool bHostileNear = false;
		for (const AIFBaseCharacter* const Char : AllChars)
		{
			if (!IsValid(Char) || Char->IsDead())
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(Char->GetActorLocation(), GateLoc);
			if (Char->GetGenericTeamId() == GetGenericTeamId() && DistSq <= FMath::Square(520.f))
			{
				bFriendlyNear = true;
			}
			else if (IFTeamUtils::SolveAttitude(GetGenericTeamId(), Char->GetGenericTeamId()) == ETeamAttitude::Hostile
				&& DistSq <= FMath::Square(720.f))
			{
				bHostileNear = true;
			}
		}

		const bool bShouldOpen = bFriendlyNear && (bSallyingOut || bCommanderRetreating || !bHostileNear);
		if (Gate->IsGateOpen() == bShouldOpen)
		{
			continue;
		}
		double& LastToggle = GateLastToggleTimes.FindOrAdd(Gate);
		if ((Now - LastToggle) < GateHysteresisSeconds)
		{
			continue;
		}
		Gate->SetGateOpen(bShouldOpen);
		LastToggle = Now;
	}
}
