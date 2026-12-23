#include "AI/IFCommanderAIController.h"

#include "AI/Commander/IFArmyFormationTemplateDataAsset.h"
#include "AI/Commander/IFCommanderBaseBuilder.h"
#include "AI/Commander/IFCommanderPersonalityDataAsset.h"
#include "AI/Commander/IFFortressTemplateDataAsset.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "Algo/Sort.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFCommanderCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomyStructure.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"

namespace
{
	bool IsTerritoryContestedByHostile(const AIFTerritory& Territory)
	{
		const EIFTerritoryCaptureState State = Territory.GetCaptureState();
		return State == EIFTerritoryCaptureState::Capturing || State == EIFTerritoryCaptureState::Contested;
	}

	bool IsCriticalFriendlyStructure(const AIFStructure* Structure)
	{
		if (!IsValid(Structure))
		{
			return false;
		}
		const EIFStructureType Type = Structure->GetStructureType();
		return Type == EIFStructureType::Keep || Type == EIFStructureType::Barracks;
	}

	bool IsDefensiveStructure(EIFStructureType Type)
	{
		return Type == EIFStructureType::GuardTower
			|| Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::WallCorner
			|| Type == EIFStructureType::Gate;
	}

	bool IsBonusZoneOccupied(const UWorld* World, const AIFEconomyBonusZone* Zone)
	{
		if (!IsValid(World) || !IsValid(Zone))
		{
			return true;
		}
		const FVector ZoneLoc = Zone->GetActorLocation();
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return true;
		}
		TArray<AIFStructure*> Structures;
		Registry->GetAllStructures(Structures);
		for (const AIFStructure* const Struct : Structures)
		{
			const AIFEconomyStructure* const EcoStruct = Cast<AIFEconomyStructure>(Struct);
			if (!IsValid(EcoStruct) || !EcoStruct->IsStructureAlive())
			{
				continue;
			}
			if (EcoStruct->GetGeneratedResource() == Zone->GetResourceType()
				&& Zone->ContainsPoint2D(EcoStruct->GetActorLocation()))
			{
				return true;
			}
			if (FVector::DistSquared2D(EcoStruct->GetActorLocation(), ZoneLoc) <= FMath::Square(180.f))
			{
				return true;
			}
		}
		return false;
	}

	const TCHAR* FormationToLabel(EIFTacticalFormationType Formation)
	{
		switch (Formation)
		{
		case EIFTacticalFormationType::Square: return TEXT("Square");
		case EIFTacticalFormationType::Circle: return TEXT("Circle");
		case EIFTacticalFormationType::Line:
		default:                               return TEXT("Line");
		}
	}

	FVector ComputeForwardDirFromKeep(const FVector& KeepLoc)
	{
		FVector Dir = (FVector::ZeroVector - KeepLoc).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector(-1.f, 0.f, 0.f);
		}
		return Dir;
	}

	const AIFStructure* FindTeamKeep(const UWorld* World, uint8 TeamId)
	{
		if (!IsValid(World))
		{
			return nullptr;
		}
		const AIFStructure* FallbackKeep = nullptr;
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return nullptr;
		}
		TArray<AIFStructure*> TeamStructures;
		Registry->GetStructuresForTeam(FGenericTeamId(TeamId), TeamStructures);
		for (const AIFStructure* const Struct : TeamStructures)
		{
			if (IsValid(Struct)
				&& Struct->IsStructureAlive()
				&& Struct->GetGenericTeamId().GetId() == TeamId
				&& Struct->IsKeep())
			{
				const AIFTerritory* const OwningTerr = Struct->GetOwningTerritory();
				if (!IsValid(OwningTerr) || !OwningTerr->IsInitiallyNeutralTerritory())
				{
					return Struct;
				}
				if (!IsValid(FallbackKeep))
				{
					FallbackKeep = Struct;
				}
			}
		}
		return FallbackKeep;
	}

	float EstimateLocalHostilePower(const UWorld* World, FGenericTeamId SourceTeamId, const FVector& Center, float RadiusCm = 950.f)
	{
		if (!IsValid(World) || SourceTeamId == FGenericTeamId::NoTeam)
		{
			return 0.f;
		}
		const float RadiusSq = FMath::Square(FMath::Max(RadiusCm, 100.f));
		float Power = 0.f;

		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return 0.f;
		}

		TArray<AIFBaseCharacter*> AllCharacters;
		Registry->GetAllCharacters(AllCharacters);
		for (const AIFBaseCharacter* const Char : AllCharacters)
		{
			if (!IsValid(Char) || Char->IsDead()
				|| IFTeamUtils::SolveAttitude(SourceTeamId, Char->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			if (FVector::DistSquared2D(Char->GetActorLocation(), Center) <= RadiusSq)
			{
				Power += Char->IsCommanderHero() ? 4.5f : 1.0f;
			}
		}

		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);
		for (const AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive()
				|| IFTeamUtils::SolveAttitude(SourceTeamId, Struct->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const EIFStructureType Type = Struct->GetStructureType();
			const float DistSq = FVector::DistSquared2D(Struct->GetActorLocation(), Center);
			if (Type == EIFStructureType::GuardTower && Struct->IsStructureActive() && DistSq <= RadiusSq)
			{
				Power += 4.0f;
			}
			else if ((Type == EIFStructureType::Gate || Type == EIFStructureType::WallSegment) && DistSq <= FMath::Square(550.f))
			{
				Power += 1.0f;
			}
		}
		return Power;
	}

	float EstimateFriendlyForcePower(int32 UnitCount, bool bIncludeCommander)
	{
		return static_cast<float>(FMath::Max(0, UnitCount)) + (bIncludeCommander ? 3.0f : 0.f);
	}

	FVector ResolveStructureApproachLocation(const AIFStructure* Struct, const FVector& FromLocation)
	{
		if (!IsValid(Struct))
		{
			return FromLocation;
		}
		const FVector SurfacePt = Struct->GetClosestSurfacePoint2D(FromLocation);
		FVector OutwardDir = (FromLocation - Struct->GetActorLocation()).GetSafeNormal2D();
		if (OutwardDir.IsNearlyZero())
		{
			OutwardDir = FVector(1.f, 0.f, 0.f);
		}
		return SurfacePt + OutwardDir * 140.f;
	}

	AIFStructure* FindCoveringHostileTower(const UWorld* World, FGenericTeamId SourceTeamId, const FVector& TargetLoc, float RadiusCm = 950.f)
	{
		if (!IsValid(World))
		{
			return nullptr;
		}
		const float RadiusSq = FMath::Square(RadiusCm);
		AIFStructure* BestTower = nullptr;
		float BestDistSq = TNumericLimits<float>::Max();
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return nullptr;
		}
		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);
		for (AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct)
				|| !Struct->IsStructureAlive()
				|| !Struct->IsStructureActive()
				|| IFTeamUtils::SolveAttitude(SourceTeamId, Struct->GetGenericTeamId()) != ETeamAttitude::Hostile
				|| Struct->GetStructureType() != EIFStructureType::GuardTower)
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(Struct->GetActorLocation(), TargetLoc);
			if (DistSq <= RadiusSq && DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestTower = Struct;
			}
		}
		return BestTower;
	}

	bool HasClearNavPathToPoint(const UWorld* World, const FVector& StartLoc, const FVector& GoalLoc)
	{
		if (!IsValid(World))
		{
			return false;
		}
		UNavigationPath* const NavPath = UNavigationSystemV1::FindPathToLocationSynchronously(
			const_cast<UWorld*>(World),
			StartLoc,
			GoalLoc);
		if (!IsValid(NavPath) || !NavPath->IsValid() || NavPath->IsPartial() || NavPath->PathPoints.Num() < 2)
		{
			return false;
		}
		const float StraightDist = FVector::Dist2D(StartLoc, GoalLoc);
		return NavPath->GetPathLength() <= (StraightDist + 1600.f);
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

	if (const AIFCommanderCharacter* const CommanderChar = Cast<AIFCommanderCharacter>(InPawn))
	{
		FGenericTeamId PawnTeam = CommanderChar->GetGenericTeamId();
		if (PawnTeam == FGenericTeamId::NoTeam)
		{
			PawnTeam = CommanderChar->GetDefaultTeamId();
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
	}

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(bEnableCommanderAI);
	}

	CurrentDecision.Reset();
	RecentCriticalDamageSamples.Reset();
	LastEscortUnits.Reset();
	LastDispatchedIntent = EIFCommanderIntent::None;
	LastDispatchedObjectiveLoc = FVector::ZeroVector;
	LastDispatchedTargetActor.Reset();
	LastDispatchedPurpose = EObjectivePurpose::March;
	LastDispatchedRaidLoc = FVector::ZeroVector;
	LastDispatchedRaidActor.Reset();
	LastDispatchedRaidCount = -1;
	LastDispatchedMainCount = -1;
	bForceEscortRefresh = true;
	bHasObjectiveLocation = false;
	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	bHasHeroMoveGoal = false;

	LastDamageEvalTimeSeconds = -1000.0;
	LastBuildFailureLogTimeSeconds = -1000.0;
	ExpandBackoffUntilSeconds = -1000.0;
	FortifyBackoffUntilSeconds = -1000.0;
	ConsecutiveFailedAssaults = 0;
	ActiveAssaultWavePeakUnits = 0;
	ActiveAssaultEnemyDefenseCount = 0;
	bActiveAssaultWaveCommitted = false;
	LastAssaultWaveStartSeconds = -1000.0;
	LastAssaultFailureTimeSeconds = -1000.0;

	if (MatchStartTimeSeconds < 0.0)
	{
		if (const UWorld* const World = GetWorld())
		{
			MatchStartTimeSeconds = World->GetTimeSeconds();
		}
		DecisionRandomStream.Initialize(static_cast<int32>(GetTypeHash(FGuid::NewGuid())));
		ActivePersonalityPreset = DefaultPersonalityPreset;
		if (IsValid(PersonalityAsset))
		{
			ActivePersonalityPreset = PersonalityAsset->PersonalityPreset;
		}
		else if (bRandomizePersonalityPerMatch)
		{
			constexpr EIFCommanderPersonalityPreset Presets[] = {
				EIFCommanderPersonalityPreset::Balanced,
				EIFCommanderPersonalityPreset::Aggressive,
				EIFCommanderPersonalityPreset::Defensive
			};
			ActivePersonalityPreset = Presets[DecisionRandomStream.RandRange(0, UE_ARRAY_COUNT(Presets) - 1)];
		}
		const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
		if (Config.bUseFixedRandomSeed)
		{
			DecisionRandomStream.Initialize(Config.RandomSeed);
		}
		// Keep close calls varied between matches without rerolling them every decision tick.
		FieldOpportunityBias = DecisionRandomStream.FRandRange(-0.14f, 0.14f);
		UE_LOG(LogIFCommander, Log, TEXT("[IF-Opening] Selected personality: %s"), *Config.PersonalityLabel);
	}

	if (!bEnableCommanderAI)
	{
		return;
	}

	if (!BuilderPreloadHandle.IsValid())
	{
		TArray<FSoftObjectPath> BuilderAssetPaths;
		FIFCommanderBaseBuilder::GatherPreloadAssetPaths(GetWorld(), BuilderAssetPaths);
		if (!BuilderAssetPaths.IsEmpty())
		{
			BuilderPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(BuilderAssetPaths);
		}
	}

	BindStrategicEvents();
	StartStrategicTimer();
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
	StopStrategicTimer();
	StopHeroCombatTimer();
	UnbindStrategicEvents();
	StopMovement();

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}

	Super::OnUnPossess();
}

void AIFCommanderAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BuilderPreloadHandle.IsValid())
	{
		BuilderPreloadHandle->CancelHandle();
		BuilderPreloadHandle.Reset();
	}
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCommanderController(this);
		}
	}
	StopStrategicTimer();
	StopHeroCombatTimer();
	UnbindStrategicEvents();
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
	bHasHeroMoveGoal = false;
	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	LastRetreatStartTimeSeconds = -1000.0;
	LastResumeTimeSeconds = -1000.0;
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
}

void AIFCommanderAIController::NotifyFriendlyUnitUnderRangedFire(AActor* DamagedActor, AActor* AttackerActor)
{
	UWorld* const World = GetWorld();
	if (!bEnableCommanderAI || !IsValid(World) || !IsValid(AttackerActor))
	{
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetMyTeamId(), AttackerActor))
	{
		return;
	}

	const double NowSeconds = World->GetTimeSeconds();
	if (NowSeconds - LastHarassmentResponseTimeSeconds < 2.5)
	{
		return;
	}
	LastHarassmentResponseTimeSeconds = NowSeconds;

	const FVector PivotLoc = IsValid(DamagedActor) ? DamagedActor->GetActorLocation() : AttackerActor->GetActorLocation();
	const FVector AttackerLoc = AttackerActor->GetActorLocation();
	const float EngagementDist = FVector::Dist2D(PivotLoc, AttackerLoc);

	TArray<AIFUnitCharacter*> FreeMeleeFlankers;
	TArray<AIFUnitCharacter*> FreeInRangeSupport;
	int32 NearbyCommittedCount = 0;

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	TArray<AIFBaseCharacter*> FriendlyCharacters;
	if (IsValid(Registry))
	{
		Registry->GetCharactersForTeam(GetMyTeamId(), FriendlyCharacters);
	}
	for (AIFBaseCharacter* const Char : FriendlyCharacters)
	{
		AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
		if (!IsValid(Unit) || Unit->IsDead() || Unit->GetGenericTeamId().GetId() != GetMyTeamIdRaw())
		{
			continue;
		}
		if (FVector::DistSquared2D(Unit->GetActorLocation(), PivotLoc) > FMath::Square(1450.f))
		{
			continue;
		}
		const AIFUnitAIController* const UnitAI = Unit->GetUnitController();
		if (!IsValid(UnitAI))
		{
			continue;
		}

		const EIFUnitAIState State = UnitAI->GetUnitAIState();
		if (State == EIFUnitAIState::Engaging || State == EIFUnitAIState::Moving)
		{
			++NearbyCommittedCount;
			continue;
		}

		if (State == EIFUnitAIState::Idle || State == EIFUnitAIState::Returning)
		{
			if (!Unit->IsRangedUnit())
			{
				FreeMeleeFlankers.Add(Unit);
			}
			else if (FVector::Dist2D(Unit->GetActorLocation(), AttackerLoc) <= Unit->GetBaseAttackRange()
				&& !Unit->IsTargetTooCloseForAttack(AttackerActor))
			{
				FreeInRangeSupport.Add(Unit);
			}
		}
	}

	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();

	// Decision 1: Counter-charge ranged harassers with a bounded melee detachment (up to 4 closest)
	// so Team B's ranged/siege backline stays protected in position.
	if (IsValid(SquadCmd) && !FreeMeleeFlankers.IsEmpty())
	{
		FreeMeleeFlankers.Sort([&AttackerLoc](const AIFUnitCharacter& A, const AIFUnitCharacter& B)
		{
			return FVector::DistSquared2D(A.GetActorLocation(), AttackerLoc)
				< FVector::DistSquared2D(B.GetActorLocation(), AttackerLoc);
		});
		const int32 DetachCount = FMath::Min(FreeMeleeFlankers.Num(), 4);
		TArray<AIFUnitCharacter*> Detachment;
		Detachment.Append(FreeMeleeFlankers.GetData(), DetachCount);
		SquadCmd->IssueAttackTargetOrder(GetMyTeamId(), Detachment, AttackerActor);

		UE_LOG(LogIronField, Log,
			TEXT("[IF-Commander] Response=CounterCharge (%d melee flankers vs %s at %.0fcm; reason: free melee available to flush harasser)."),
			DetachCount, *GetNameSafe(AttackerActor), EngagementDist);
		RequestThrottledDamageEvaluation();
		return;
	}

	// Decision 2: No melee flankers free -> focus-fire with in-range Marksman/Siege units.
	if (IsValid(SquadCmd) && !FreeInRangeSupport.IsEmpty())
	{
		SquadCmd->IssueAttackTargetOrder(GetMyTeamId(), FreeInRangeSupport, AttackerActor);
		UE_LOG(LogIronField, Log,
			TEXT("[IF-Commander] Response=FocusFire (%d ranged/siege units vs %s at %.0fcm; reason: no free melee flankers)."),
			FreeInRangeSupport.Num(), *GetNameSafe(AttackerActor), EngagementDist);
		RequestThrottledDamageEvaluation();
		return;
	}

	// Decision 3: Commander Hero personally intercepts when healthy, not retreating, and within reach.
	if (AIFCommanderCharacter* const CmdChar = Cast<AIFCommanderCharacter>(GetPawn());
		IsValid(CmdChar) && CmdChar->IsAlive() && !bCommanderRetreating
		&& FVector::DistSquared2D(CmdChar->GetActorLocation(), AttackerLoc) <= FMath::Square(1500.f))
	{
		const UIFHealthComponent* const Health = CmdChar->GetHealthComponent();
		const float HealthRatio = (IsValid(Health) && Health->GetMaxHealth() > KINDA_SMALL_NUMBER)
			? (Health->GetCurrentHealth() / Health->GetMaxHealth())
			: 1.f;
		const bool bHealthy = (HealthRatio >= 0.45f);
		if (bHealthy)
		{
			MoveToActor(AttackerActor, 110.f, true, true, false);
			UE_LOG(LogIronField, Log,
				TEXT("[IF-Commander] Response=PersonalIntercept (Commander vs %s at %.0fcm; reason: nearby squads busy=%d, Commander healthy)."),
				*GetNameSafe(AttackerActor), EngagementDist, NearbyCommittedCount);
			RequestThrottledDamageEvaluation();
			return;
		}
	}

	// Decision 4: Hold committed — do not pull units off an active fight or overextend a wounded Commander.
	UE_LOG(LogIronField, Log,
		TEXT("[IF-Commander] Response=HoldCommitted (vs %s at %.0fcm; reason: %d nearby units already committed, scheduling strategic re-eval)."),
		*GetNameSafe(AttackerActor), EngagementDist, NearbyCommittedCount);
	RequestThrottledDamageEvaluation();
}

void AIFCommanderAIController::StartStrategicTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(StrategicDecisionTimerHandle))
	{
		return;
	}

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	const float Interval = FMath::Max(Config.DecisionIntervalSeconds, 0.5f);

	World->GetTimerManager().SetTimer(
		StrategicDecisionTimerHandle,
		this,
		&AIFCommanderAIController::TickStrategicDecision,
		Interval,
		true,
		0.5f);
}

void AIFCommanderAIController::StopStrategicTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StrategicDecisionTimerHandle);
		World->GetTimerManager().ClearTimer(DamageReevalTimerHandle);
	}
}

void AIFCommanderAIController::StartHeroCombatTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(HeroCombatTimerHandle))
	{
		return;
	}

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	const float Interval = FMath::Clamp(Config.HeroCombatTickIntervalSeconds, 0.20f, 1.5f);

	World->GetTimerManager().SetTimer(
		HeroCombatTimerHandle,
		this,
		&AIFCommanderAIController::TickHeroTactics,
		Interval,
		true,
		0.65f);
}

void AIFCommanderAIController::StopHeroCombatTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HeroCombatTimerHandle);
	}
}

void AIFCommanderAIController::BindStrategicEvents()
{
	UnbindStrategicEvents();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			StructureDamagedDelegateHandle = Registry->OnAnyStructureDamaged.AddUObject(
				this, &AIFCommanderAIController::HandleStructureDamaged);
		}
	}

	if (AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn()))
	{
		BoundCommanderCharacter = Commander;
		CommanderRespawnedDelegateHandle = Commander->OnCommanderRespawned.AddUObject(
			this, &AIFCommanderAIController::HandleCommanderRespawned);
	}
}

void AIFCommanderAIController::UnbindStrategicEvents()
{
	if (StructureDamagedDelegateHandle.IsValid())
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->OnAnyStructureDamaged.Remove(StructureDamagedDelegateHandle);
			}
		}
		StructureDamagedDelegateHandle.Reset();
	}

	if (CommanderRespawnedDelegateHandle.IsValid())
	{
		if (AIFCommanderCharacter* const Commander = BoundCommanderCharacter.Get())
		{
			Commander->OnCommanderRespawned.Remove(CommanderRespawnedDelegateHandle);
		}
		CommanderRespawnedDelegateHandle.Reset();
	}
	BoundCommanderCharacter.Reset();
}

void AIFCommanderAIController::HandleStructureDamaged(
	AIFStructure* Structure,
	AActor*,
	float DamageAmount)
{
	if (!bEnableCommanderAI || !IsValid(Structure) || DamageAmount <= 0.f)
	{
		return;
	}

	const UWorld* const World = GetWorld();
	if (!IsValid(World) || Structure->GetWorld() != World || Structure->GetGenericTeamId().GetId() != GetMyTeamIdRaw())
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();

	if (IsCriticalFriendlyStructure(Structure))
	{
		if (const UIFHealthComponent* const Health = Structure->GetHealthComponent())
		{
			const float MaxHp = FMath::Max(Health->GetMaxHealth(), 1.f);
			FCriticalDamageSample Sample;
			Sample.TimeSeconds = Now;
			Sample.DamageRatio = DamageAmount / MaxHp;
			RecentCriticalDamageSamples.Add(Sample);
			PruneDamageSamples(Now, Config.RapidDamageWindowSeconds);
		}
	}

	if (const AIFTerritory* const Terr = Structure->GetOwningTerritory(); IsValid(Terr))
	{
		const FVector TerrLoc = Terr->GetActorLocation();
		const FVector TerrFwd = Terr->IsInitiallyNeutralTerritory()
			? FVector(-1.f, 0.f, 0.f)
			: (FVector::ZeroVector - TerrLoc).GetSafeNormal2D();
		const FVector SafeFwd = TerrFwd.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : TerrFwd;
		const FVector SafeRight(-SafeFwd.Y, SafeFwd.X, 0.f);
		const FVector Delta = Structure->GetActorLocation() - TerrLoc;
		const FVector CanonicalOffset(
			FVector::DotProduct(Delta, SafeFwd),
			FVector::DotProduct(Delta, SafeRight),
			0.f);
		const float MaxHp = Structure->GetHealthComponent() ? FMath::Max(Structure->GetHealthComponent()->GetMaxHealth(), 1.f) : 500.f;

		FDefensiveSectorSample SectorSample;
		SectorSample.TimeSeconds = Now;
		SectorSample.bIsMidfield = Terr->IsInitiallyNeutralTerritory();
		SectorSample.Sector = UIFFortressTemplateDataAsset::InferSectorFromCanonicalOffset(CanonicalOffset, Structure->GetStructureType());
		SectorSample.Heat = FMath::Clamp((DamageAmount / MaxHp) * 4.0f, 0.20f, 1.50f);
		RecentSectorDamageSamples.Add(SectorSample);
	}

	RequestThrottledDamageEvaluation();
}

void AIFCommanderAIController::HandleCommanderRespawned(AIFCommanderCharacter*)
{
	if (!bEnableCommanderAI)
	{
		return;
	}

	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	bHasHeroMoveGoal = false;
	bForceEscortRefresh = true;
	LastDispatchedMainCount = -1;

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}

	StartHeroCombatTimer();
	EvaluateAndExecuteStrategy(true);
}

void AIFCommanderAIController::RequestThrottledDamageEvaluation()
{
	if (!bEnableCommanderAI)
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	const float Cooldown = FMath::Max(Config.StructureDamageCooldownSeconds, 0.25f);
	const double Now = World->GetTimeSeconds();
	const double Elapsed = Now - LastDamageEvalTimeSeconds;

	if (Elapsed >= static_cast<double>(Cooldown))
	{
		World->GetTimerManager().ClearTimer(DamageReevalTimerHandle);
		LastDamageEvalTimeSeconds = Now;
		EvaluateAndExecuteStrategy(true);
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(DamageReevalTimerHandle))
	{
		const float Delay = FMath::Max(0.10f, static_cast<float>(Cooldown - Elapsed));
		World->GetTimerManager().SetTimer(
			DamageReevalTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (const UWorld* const W = GetWorld())
				{
					LastDamageEvalTimeSeconds = W->GetTimeSeconds();
				}
				EvaluateAndExecuteStrategy(true);
			}),
			Delay,
			false);
	}
}

void AIFCommanderAIController::PruneDamageSamples(double NowSeconds, float WindowSeconds)
{
	const double Cutoff = NowSeconds - static_cast<double>(FMath::Max(WindowSeconds, 0.5f));
	const double SectorCutoff = NowSeconds - 25.0;
	RecentCriticalDamageSamples.RemoveAll([Cutoff](const FCriticalDamageSample& Sample)
	{
		return Sample.TimeSeconds < Cutoff;
	});
	RecentSectorDamageSamples.RemoveAll([SectorCutoff](const FDefensiveSectorSample& Sample)
	{
		return Sample.TimeSeconds < SectorCutoff;
	});
}

float AIFCommanderAIController::ComputeRecentCriticalDamageRatio(double NowSeconds, float WindowSeconds) const
{
	const double Cutoff = NowSeconds - static_cast<double>(FMath::Max(WindowSeconds, 0.5f));
	float TotalRatio = 0.f;
	for (const FCriticalDamageSample& Sample : RecentCriticalDamageSamples)
	{
		if (Sample.TimeSeconds >= Cutoff)
		{
			TotalRatio += Sample.DamageRatio;
		}
	}
	return TotalRatio;
}

FIFCommanderStrategyConfig AIFCommanderAIController::BuildStrategyConfig() const
{
	const AIFCommanderCharacter* const CommanderChar = Cast<AIFCommanderCharacter>(GetPawn());
	if (IsValid(CommanderChar) && IsValid(CommanderChar->GetPersonalityAsset()))
	{
		FIFCommanderStrategyConfig CharacterConfig = FIFCommanderStrategyConfig::FromPersonality(CommanderChar->GetPersonalityAsset());
		if (!CommanderChar->GetPreferredFortressTemplates().IsEmpty())
		{
			CharacterConfig.FortressTemplates = CommanderChar->GetPreferredFortressTemplates();
		}
		return CharacterConfig;
	}
	if (IsValid(PersonalityAsset))
	{
		return FIFCommanderStrategyConfig::FromPersonality(PersonalityAsset.Get());
	}
	return FIFCommanderStrategyConfig::FromPreset(ActivePersonalityPreset);
}

void AIFCommanderAIController::DeactivateCommanderAI()
{
	bEnableCommanderAI = false;
	StopStrategicTimer();
	StopHeroCombatTimer();
	UnbindStrategicEvents();
	StopMovement();
	bHasHeroMoveGoal = false;
	bCommanderRetreating = false;
	bCommanderInLastStand = false;
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCommanderController(this);
		}
	}
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}
}

void AIFCommanderAIController::BuildBoardSnapshot(
	FIFCommanderBoardSnapshot& OutSnapshot,
	const FIFCommanderStrategyConfig& Config) const
{
	OutSnapshot = FIFCommanderBoardSnapshot();

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	OutSnapshot.WorldTimeSeconds = World->GetTimeSeconds();
	OutSnapshot.TeamId = GetMyTeamId();
	OutSnapshot.MatchElapsedSeconds = (MatchStartTimeSeconds >= 0.0)
		? FMath::Max(0.0, OutSnapshot.WorldTimeSeconds - MatchStartTimeSeconds)
		: OutSnapshot.WorldTimeSeconds;

	if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
	{
		const FIFResourceBundle Balances = Economy->GetTeamBalances(GetMyTeamIdRaw());
		OutSnapshot.Supplies = Balances.Supplies;
		OutSnapshot.Power = Balances.Power;
		OutSnapshot.NetSuppliesPerCycle = Economy->GetNetPerCycle(GetMyTeamIdRaw(), EIFResourceType::Supplies);
		OutSnapshot.NetPowerPerCycle = Economy->GetNetPerCycle(GetMyTeamIdRaw(), EIFResourceType::Power);
		OutSnapshot.bIsTeamStarving = Economy->IsTeamStarving(GetMyTeamIdRaw());
		if (const UIFEconomyConfig* const EcoCfg = Economy->GetEconomyConfig(); IsValid(EcoCfg))
		{
			OutSnapshot.UnitSuppliesUpkeepPerCycle = FMath::Max(0, EcoCfg->CombatUnitSuppliesUpkeepPerCycle);
		}
	}
	OutSnapshot.ActivePersonalityPreset = Config.PersonalityPreset;

	if (const UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>())
	{
		OutSnapshot.QueuedMeleeUnits = RecruitSubsystem->GetQueuedCount(GetMyTeamIdRaw(), EIFRecruitUnitType::CombatUnit);
		OutSnapshot.QueuedMarksmanUnits = RecruitSubsystem->GetQueuedCount(GetMyTeamIdRaw(), EIFRecruitUnitType::RangedUnit);
		OutSnapshot.QueuedBruteUnits = RecruitSubsystem->GetQueuedCount(GetMyTeamIdRaw(), EIFRecruitUnitType::HeavyMeleeUnit);
		OutSnapshot.QueuedSiegeUnits = RecruitSubsystem->GetQueuedCount(GetMyTeamIdRaw(), EIFRecruitUnitType::SiegeUnit);
		OutSnapshot.QueuedCombatUnits = RecruitSubsystem->GetTotalQueuedCount(GetMyTeamIdRaw());
		OutSnapshot.CombatUnitRecruitCost = RecruitSubsystem->GetRecruitCost(EIFRecruitUnitType::CombatUnit);
	}

	const AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	OutSnapshot.bCommanderAlive = IsValid(Commander) && Commander->IsAlive();
	if (OutSnapshot.bCommanderAlive)
	{
		if (const UIFHealthComponent* const Health = Commander->GetHealthComponent())
		{
			OutSnapshot.CommanderHealthPercent = Health->GetHealthPercent();
		}
	}

	TArray<const AIFTerritory*> FriendlyTerritories;
	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
	{
		for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
		{
			const AIFTerritory* const Territory = TerrWeak.Get();
			if (!IsValid(Territory))
			{
				continue;
			}

			const uint8 OwnerId = Territory->GetGenericTeamId().GetId();
			if (OwnerId == GetMyTeamIdRaw())
			{
				++OutSnapshot.FriendlyOwnedTerritories;
				FriendlyTerritories.Add(Territory);
				if (Territory->IsInitiallyNeutralTerritory())
				{
					OutSnapshot.bHasCapturedMidTerritory = true;
					if (!Territory->HasActiveKeep())
					{
						OutSnapshot.bHasCapturedMidTerritoryNeedingKeep = true;
						OutSnapshot.bMidTerritoryNeedsBuildOrFortify = true;
					}
					if (Territory->HasFriendlyBuildPresence(GetMyTeamId(), GetPawn()))
					{
						OutSnapshot.bHasFriendlyPresenceInMidTerritory = true;
					}
					TArray<AIFStructure*> MidStructs;
					Territory->GetOwnedStructures(MidStructs);
					int32 MidDefCount = 0;
					for (const AIFStructure* const MidStruct : MidStructs)
					{
						if (IsValid(MidStruct) && IsDefensiveStructure(MidStruct->GetStructureType()))
						{
							++MidDefCount;
						}
					}
					if (MidDefCount < 8)
					{
						OutSnapshot.bMidTerritoryNeedsBuildOrFortify = true;
					}
				}
				if (IsTerritoryContestedByHostile(*Territory))
				{
					OutSnapshot.bAnyFriendlyTerritoryContested = true;
				}
			}
			else if (OwnerId == IFTeamIds::Neutral)
			{
				++OutSnapshot.NeutralTerritoryCount;
			}
			else if (IFTeamUtils::SolveAttitude(GetMyTeamId(), FGenericTeamId(OwnerId)) == ETeamAttitude::Hostile)
			{
				if (const AIFStructure* const EnemyKeep = Territory->GetActiveKeep();
					IsValid(EnemyKeep) && EnemyKeep->IsStructureAlive())
				{
					OutSnapshot.bHasEnemyKeep = true;
				}
			}
		}
	}

	TArray<FVector> FriendlyStructureAnchors;
	int32 EnemyDefenseCount = 0;
	bool bFoundKeep = false;
	const float RecentCriticalDamageRatio = ComputeRecentCriticalDamageRatio(
		OutSnapshot.WorldTimeSeconds, Config.RapidDamageWindowSeconds);
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	TArray<AIFStructure*> AllStructures;
	if (IsValid(Registry))
	{
		Registry->GetAllStructures(AllStructures);
	}
	for (const AIFStructure* const Struct : AllStructures)
	{
		if (!IsValid(Struct) || !Struct->IsStructureAlive())
		{
			continue;
		}

		const uint8 TeamId = Struct->GetGenericTeamId().GetId();
		if (TeamId != GetMyTeamIdRaw())
		{
			if (IFTeamUtils::SolveAttitude(GetMyTeamId(), FGenericTeamId(TeamId)) == ETeamAttitude::Hostile)
			{
				if (Struct->IsKeep())
				{
					OutSnapshot.bHasEnemyKeep = true;
				}
				if (IsDefensiveStructure(Struct->GetStructureType()))
				{
					++EnemyDefenseCount;
				}
			}
			continue;
		}

		FriendlyStructureAnchors.Add(Struct->GetActorLocation());
		const EIFStructureType StructType = Struct->GetStructureType();

		const bool bCriticalAlarmApplies = !Struct->IsUnderConstruction() || RecentCriticalDamageRatio > 0.f;
		if (StructType == EIFStructureType::Keep)
		{
			++OutSnapshot.FriendlyKeepCount;
			if (const UIFHealthComponent* const HP = Struct->GetHealthComponent())
			{
				const float Pct = HP->GetHealthPercent();
				if (bCriticalAlarmApplies)
				{
					OutSnapshot.FriendlyKeepHealthPercent = bFoundKeep
						? FMath::Min(OutSnapshot.FriendlyKeepHealthPercent, Pct)
						: Pct;
					OutSnapshot.LowestCriticalStructureHealthPercent = FMath::Min(
						OutSnapshot.LowestCriticalStructureHealthPercent, Pct);
					bFoundKeep = true;
				}
			}
		}
		else if (StructType == EIFStructureType::Barracks)
		{
			++OutSnapshot.FriendlyBarracksCount;
			if (Struct->IsStructureActive())
			{
				++OutSnapshot.FriendlyActiveBarracksCount;
			}
			const AIFTerritory* const Terr = Struct->GetOwningTerritory();
			if (IsValid(Terr) && Terr->IsInitiallyNeutralTerritory())
			{
				++OutSnapshot.FriendlyMidBarracksCount;
			}
			else
			{
				++OutSnapshot.FriendlyHomeBarracksCount;
			}
			if (bCriticalAlarmApplies)
			{
				if (const UIFHealthComponent* const HP = Struct->GetHealthComponent())
				{
					OutSnapshot.LowestCriticalStructureHealthPercent = FMath::Min(
						OutSnapshot.LowestCriticalStructureHealthPercent, HP->GetHealthPercent());
				}
			}
		}
		else if (StructType == EIFStructureType::GoldMine)
		{
			++OutSnapshot.FriendlySupplyBayCount;
		}
		else if (StructType == EIFStructureType::PowerExtractor)
		{
			++OutSnapshot.FriendlyPowerExtractorCount;
		}
		else if (IsDefensiveStructure(StructType))
		{
			++OutSnapshot.FriendlyDefenseStructureCount;
			if (StructType == EIFStructureType::GuardTower && Struct->IsStructureActive())
			{
				++OutSnapshot.FriendlyActiveGuardTowerCount;
			}
		}
	}

	TArray<AIFEconomyBonusZone*> BonusZones;
	if (IsValid(Registry))
	{
		Registry->GetBonusZones(BonusZones);
	}
	for (const AIFEconomyBonusZone* const Zone : BonusZones)
	{
		if (!IsValid(Zone) || IsBonusZoneOccupied(World, Zone))
		{
			continue;
		}

		const FVector ZoneLoc = Zone->GetActorLocation();
		for (const AIFTerritory* const FriendlyTerr : FriendlyTerritories)
		{
			if (FriendlyTerr->ContainsPoint2D(ZoneLoc) && FriendlyTerr->HasActiveKeep())
			{
				OutSnapshot.bHasAvailableEconomyPad = true;
				if (FriendlyTerr->IsInitiallyNeutralTerritory())
				{
					OutSnapshot.bMidTerritoryNeedsBuildOrFortify = true;
				}
				break;
			}
		}
		if (OutSnapshot.bHasAvailableEconomyPad)
		{
			break;
		}
	}

	const float ThreatRadiusSq = FMath::Square(Config.LocalThreatRadiusCm);
	auto IsNearFriendlyTerritory = [&FriendlyTerritories, &FriendlyStructureAnchors, ThreatRadiusSq](const FVector& Loc) -> bool
	{
		for (const AIFTerritory* const Terr : FriendlyTerritories)
		{
			if (Terr->ContainsPoint2D(Loc))
			{
				return true;
			}
		}
		for (const FVector& Anchor : FriendlyStructureAnchors)
		{
			if (FVector::DistSquared2D(Loc, Anchor) <= ThreatRadiusSq)
			{
				return true;
			}
		}
		return false;
	};

	TArray<AIFBaseCharacter*> AllCharacters;
	if (IsValid(Registry))
	{
		Registry->GetAllCharacters(AllCharacters);
	}
	for (const AIFBaseCharacter* const Char : AllCharacters)
	{
		if (!IsValid(Char) || Char->IsDead())
		{
			continue;
		}

		const uint8 TeamId = Char->GetGenericTeamId().GetId();
		const FVector CharLoc = Char->GetActorLocation();

		if (TeamId == GetMyTeamIdRaw())
		{
			if (const AIFUnitCharacter* const UnitChar = Cast<AIFUnitCharacter>(Char))
			{
				if (UnitChar->IsWorkerUnit())
				{
					continue;
				}
				++OutSnapshot.FriendlyCombatUnits;
				switch (UnitChar->GetUnitRole())
				{
				case EIFUnitRole::HeavyMelee: ++OutSnapshot.FriendlyBruteUnits; break;
				case EIFUnitRole::Ranged:     ++OutSnapshot.FriendlyMarksmanUnits; break;
				case EIFUnitRole::Siege:      ++OutSnapshot.FriendlySiegeUnits; break;
				case EIFUnitRole::Melee:
				default:                      ++OutSnapshot.FriendlyMeleeUnits; break;
				}
			}
			if (IsNearFriendlyTerritory(CharLoc))
			{
				++OutSnapshot.LocalDefenderCount;
			}
		}
		else if (IFTeamUtils::SolveAttitude(GetMyTeamId(), FGenericTeamId(TeamId)) == ETeamAttitude::Hostile)
		{
			++OutSnapshot.EnemyCombatants;
			if (const AIFUnitCharacter* const EnemyUnit = Cast<AIFUnitCharacter>(Char))
			{
				switch (EnemyUnit->GetUnitRole())
				{
				case EIFUnitRole::HeavyMelee: ++OutSnapshot.EnemyBruteUnits; break;
				case EIFUnitRole::Ranged:     ++OutSnapshot.EnemyMarksmanUnits; break;
				case EIFUnitRole::Siege:      ++OutSnapshot.EnemySiegeUnits; break;
				case EIFUnitRole::Melee:
				default:                      ++OutSnapshot.EnemyMeleeUnits; break;
				}
			}
			if (IsNearFriendlyTerritory(CharLoc))
			{
				++OutSnapshot.LocalAttackerCount;
			}
		}
	}

	OutSnapshot.CriticalStructureRecentDamageRatio = RecentCriticalDamageRatio;

	const double SectorWindowCutoff = OutSnapshot.WorldTimeSeconds - 25.0;
	for (const FDefensiveSectorSample& Sample : RecentSectorDamageSamples)
	{
		if (Sample.TimeSeconds < SectorWindowCutoff)
		{
			continue;
		}
		if (Sample.bIsMidfield)
		{
			OutSnapshot.MidThreatHeat += Sample.Heat;
			continue;
		}
		switch (Sample.Sector)
		{
		case EIFBaseSector::Front:
		case EIFBaseSector::Core:       OutSnapshot.HomeFrontThreatHeat += Sample.Heat; break;
		case EIFBaseSector::LeftFlank:  OutSnapshot.HomeLeftThreatHeat += Sample.Heat; break;
		case EIFBaseSector::RightFlank: OutSnapshot.HomeRightThreatHeat += Sample.Heat; break;
		case EIFBaseSector::Rear:       OutSnapshot.HomeRearThreatHeat += Sample.Heat; break;
		default: break;
		}
	}
	OutSnapshot.bExpandOnBackoff = OutSnapshot.WorldTimeSeconds < ExpandBackoffUntilSeconds;
	OutSnapshot.bFortifyOnBackoff = OutSnapshot.WorldTimeSeconds < FortifyBackoffUntilSeconds;
	OutSnapshot.bEnemyPerimeterFortified = (EnemyDefenseCount >= 3);
	OutSnapshot.ConsecutiveFailedAssaults = ConsecutiveFailedAssaults;
	OutSnapshot.EffectiveMinAssaultArmySize = FMath::Clamp(
		Config.MinAssaultArmySize + (ConsecutiveFailedAssaults * 3),
		Config.MinAssaultArmySize,
		FMath::Max(Config.MinAssaultArmySize, Config.MaxArmySize - 4));
	OutSnapshot.AdaptiveTargetArmySize = FMath::Min(
		Config.MaxArmySize - 2,
		FMath::Max(Config.TargetArmySize, OutSnapshot.EffectiveMinAssaultArmySize + 4));
}

int32 AIFCommanderAIController::CountAliveEnemyFortifications() const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return 0;
	}
	int32 Count = 0;
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return 0;
	}
	TArray<AIFStructure*> AllStructures;
	Registry->GetAllStructures(AllStructures);
	for (const AIFStructure* const Struct : AllStructures)
	{
		if (IsValid(Struct)
			&& Struct->IsStructureAlive()
			&& IFTeamUtils::SolveAttitude(GetMyTeamId(), Struct->GetGenericTeamId()) == ETeamAttitude::Hostile
			&& (Struct->IsKeep() || Struct->GetStructureType() == EIFStructureType::GuardTower || Struct->GetStructureType() == EIFStructureType::Gate))
		{
			++Count;
		}
	}
	return Count;
}

void AIFCommanderAIController::UpdateAssaultOutcomeTracking(
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config)
{
	const int32 CurrentEnemyForts = CountAliveEnemyFortifications();
	if (CurrentDecision.Intent == EIFCommanderIntent::Assault)
	{
		if (!bActiveAssaultWaveCommitted)
		{
			bActiveAssaultWaveCommitted = true;
			ActiveAssaultWavePeakUnits = Snapshot.FriendlyCombatUnits;
			ActiveAssaultEnemyDefenseCount = CurrentEnemyForts;
			LastAssaultWaveStartSeconds = Snapshot.WorldTimeSeconds;
		}
		else
		{
			ActiveAssaultWavePeakUnits = FMath::Max(ActiveAssaultWavePeakUnits, Snapshot.FriendlyCombatUnits);
			if (CurrentEnemyForts < ActiveAssaultEnemyDefenseCount)
			{
				ActiveAssaultEnemyDefenseCount = CurrentEnemyForts;
				ConsecutiveFailedAssaults = FMath::Max(0, ConsecutiveFailedAssaults - 1);
			}
		}

		// Heavy mid-wave attrition without breaking enemy towers/gates counts as a repelled assault.
		if (bActiveAssaultWaveCommitted
			&& ActiveAssaultWavePeakUnits >= 5
			&& Snapshot.FriendlyCombatUnits <= FMath::Max(2, ActiveAssaultWavePeakUnits / 2)
			&& CurrentEnemyForts >= ActiveAssaultEnemyDefenseCount
			&& (Snapshot.WorldTimeSeconds - LastAssaultFailureTimeSeconds) > 12.0)
		{
			ConsecutiveFailedAssaults = FMath::Clamp(ConsecutiveFailedAssaults + 1, 0, 5);
			LastAssaultFailureTimeSeconds = Snapshot.WorldTimeSeconds;
			bActiveAssaultWaveCommitted = false;
			const int32 NextReq = FMath::Clamp(Config.MinAssaultArmySize + (ConsecutiveFailedAssaults * 3), Config.MinAssaultArmySize, FMath::Max(Config.MinAssaultArmySize, Config.MaxArmySize - 4));
			UE_LOG(LogIFCommander, Log,
				TEXT("[%.1fs] AdaptiveLearning: Assault repelled (Peak=%d -> Left=%d, Failures=%d) -> Next siege requires >= %d units."),
				Snapshot.WorldTimeSeconds, ActiveAssaultWavePeakUnits, Snapshot.FriendlyCombatUnits, ConsecutiveFailedAssaults, NextReq);
		}
	}
	else if (bActiveAssaultWaveCommitted)
	{
		if (CurrentEnemyForts >= ActiveAssaultEnemyDefenseCount
			&& ActiveAssaultWavePeakUnits >= 5
			&& Snapshot.FriendlyCombatUnits < ActiveAssaultWavePeakUnits
			&& (Snapshot.WorldTimeSeconds - LastAssaultFailureTimeSeconds) > 12.0)
		{
			ConsecutiveFailedAssaults = FMath::Clamp(ConsecutiveFailedAssaults + 1, 0, 5);
			LastAssaultFailureTimeSeconds = Snapshot.WorldTimeSeconds;
			const int32 NextReq = FMath::Clamp(Config.MinAssaultArmySize + (ConsecutiveFailedAssaults * 3), Config.MinAssaultArmySize, FMath::Max(Config.MinAssaultArmySize, Config.MaxArmySize - 4));
			UE_LOG(LogIFCommander, Log,
				TEXT("[%.1fs] AdaptiveLearning: Assault aborted/defended (Peak=%d -> Left=%d, Failures=%d) -> Escalating siege force >= %d units."),
				Snapshot.WorldTimeSeconds, ActiveAssaultWavePeakUnits, Snapshot.FriendlyCombatUnits, ConsecutiveFailedAssaults, NextReq);
		}
		bActiveAssaultWaveCommitted = false;
		ActiveAssaultWavePeakUnits = 0;
	}
}

void AIFCommanderAIController::LogBuildFailureThrottled(
	double NowSeconds,
	const TCHAR* IntentLabel,
	const FString& FailureReason)
{
	if (FailureReason.IsEmpty() || (NowSeconds - LastBuildFailureLogTimeSeconds) < 10.0)
	{
		return;
	}
	LastBuildFailureLogTimeSeconds = NowSeconds;
	UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] BuildRejected (%s): %s"), NowSeconds, IntentLabel, *FailureReason);
}

bool AIFCommanderAIController::TryExecuteRecruitment(
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	if (Snapshot.FriendlyKeepCount <= 0 || Snapshot.FriendlyBarracksCount <= 0 || Snapshot.bIsTeamStarving)
	{
		return false;
	}

	UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>();
	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(RecruitSubsystem) || !IsValid(Economy))
	{
		return false;
	}

	const int32 EffectiveArmy = Snapshot.FriendlyCombatUnits + Snapshot.QueuedCombatUnits;
	const int32 MaxQueueTotal = Config.MaxSimultaneousRecruitQueue * FMath::Max(1, Snapshot.FriendlyBarracksCount);
	if (EffectiveArmy >= Config.MaxArmySize || Snapshot.QueuedCombatUnits >= MaxQueueTotal)
	{
		return false;
	}

	const int32 MaxQueuesThisTick = FMath::Max(1, Snapshot.FriendlyBarracksCount);
	int32 QueuedThisTick = 0;

	// Running counts updated as we queue within this tick.
	int32 CurMelee = Snapshot.FriendlyMeleeUnits + Snapshot.QueuedMeleeUnits;
	int32 CurBrute = Snapshot.FriendlyBruteUnits + Snapshot.QueuedBruteUnits;
	int32 CurMarksman = Snapshot.FriendlyMarksmanUnits + Snapshot.QueuedMarksmanUnits;
	int32 CurSiege = Snapshot.FriendlySiegeUnits + Snapshot.QueuedSiegeUnits;
	int32 ProjectedUpkeepAdded = 0;

	// Compute personality base ratios + bounded reactive counter-bias against player's army & fortifications.
	float TargetSoldier = FMath::Max(0.05f, Config.SoldierTargetRatio);
	float TargetBrute = FMath::Max(0.f, Config.BruteTargetRatio);
	float TargetMarksman = FMath::Max(0.f, Config.MarksmanTargetRatio);
	float TargetSiege = FMath::Max(0.f, Config.SiegeTargetRatio);

	if (Snapshot.bEnemyPerimeterFortified || Snapshot.ConsecutiveFailedAssaults > 0)
	{
		TargetSiege += 0.12f;
	}
	const int32 EnemyTotalUnits = Snapshot.EnemyMeleeUnits + Snapshot.EnemyBruteUnits + Snapshot.EnemyMarksmanUnits + Snapshot.EnemySiegeUnits;
	if (EnemyTotalUnits >= 4)
	{
		const float EnemyHeavyRatio = static_cast<float>(Snapshot.EnemyMeleeUnits + Snapshot.EnemyBruteUnits) / static_cast<float>(EnemyTotalUnits);
		const float EnemyRangedRatio = static_cast<float>(Snapshot.EnemyMarksmanUnits + Snapshot.EnemySiegeUnits) / static_cast<float>(EnemyTotalUnits);
		if (EnemyHeavyRatio >= 0.65f)
		{
			TargetMarksman += 0.10f;
		}
		if (EnemyRangedRatio >= 0.45f)
		{
			TargetBrute += 0.10f;
		}
	}

	const float RatioSum = FMath::Max(0.01f, TargetSoldier + TargetBrute + TargetMarksman + TargetSiege);
	TargetSoldier /= RatioSum;
	TargetBrute /= RatioSum;
	TargetMarksman /= RatioSum;
	TargetSiege /= RatioSum;

	const int32 EffectiveSuppliesReserve = (Snapshot.bHasCapturedMidTerritoryNeedingKeep && Snapshot.FriendlyCombatUnits >= 6)
		? FMath::Max(Config.SuppliesReserve, 160)
		: Config.SuppliesReserve;

	for (int32 Attempt = 0; Attempt < MaxQueuesThisTick; ++Attempt)
	{
		const int32 TotalEffective = EffectiveArmy + QueuedThisTick;
		if (TotalEffective >= Config.MaxArmySize
			|| (Snapshot.QueuedCombatUnits + QueuedThisTick) >= MaxQueueTotal)
		{
			break;
		}

		const FIFResourceBundle Balances = Economy->GetTeamBalances(GetMyTeamIdRaw());
		const float Denom = static_cast<float>(FMath::Max(1, TotalEffective + 1));

		struct FRoleCandidate
		{
			EIFRecruitUnitType Type;
			FName UnitId;
			float Deficit;
			bool bUnlocked;
		};

		const int32 FrontlineCount = CurMelee + CurBrute;
		const bool bUnlockSupport = (FrontlineCount >= 2);
		const bool bUnlockSiege = (TotalEffective >= 4) && (Snapshot.bEnemyPerimeterFortified || Snapshot.ConsecutiveFailedAssaults > 0 || TotalEffective >= 6);

		FRoleCandidate Candidates[4] = {
			{ EIFRecruitUnitType::CombatUnit,     UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::CombatUnit),     TargetSoldier - (static_cast<float>(CurMelee) / Denom),    true },
			{ EIFRecruitUnitType::HeavyMeleeUnit, UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::HeavyMeleeUnit), TargetBrute - (static_cast<float>(CurBrute) / Denom),      TotalEffective >= 2 },
			{ EIFRecruitUnitType::RangedUnit,     UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::RangedUnit),     TargetMarksman - (static_cast<float>(CurMarksman) / Denom), bUnlockSupport },
			{ EIFRecruitUnitType::SiegeUnit,      UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::SiegeUnit),      TargetSiege - (static_cast<float>(CurSiege) / Denom),       bUnlockSiege }
		};

		// Sort candidates by highest composition deficit first.
		Algo::Sort(Candidates, [](const FRoleCandidate& A, const FRoleCandidate& B)
		{
			return A.Deficit > B.Deficit;
		});

		bool bQueuedAny = false;
		for (const FRoleCandidate& Cand : Candidates)
		{
			if (!Cand.bUnlocked || Cand.UnitId.IsNone())
			{
				continue;
			}

			FIFUnitProductionDefinition Def;
			if (!RecruitSubsystem->ResolveUnitDefinition(Cand.UnitId, Def))
			{
				continue;
			}

			if ((Balances.Supplies - Def.Cost.Supplies) < EffectiveSuppliesReserve
				|| (Balances.Power - Def.Cost.Power) < Config.PowerReserve)
			{
				continue;
			}

			// Respect this specific unit's actual upkeep strictly so Commander never starves itself.
			const int32 UnitUpkeep = FMath::Max(0, Def.SuppliesUpkeepPerCycle);
			const int32 ProjectedNetSupplies = Snapshot.NetSuppliesPerCycle - ProjectedUpkeepAdded - UnitUpkeep;
			if (ProjectedNetSupplies < 0)
			{
				const int32 WarChestNeeded = (FMath::Abs(ProjectedNetSupplies) * 7) + Def.Cost.Supplies + EffectiveSuppliesReserve;
				const bool bCombatPushOrDefense = (CurrentDecision.Intent == EIFCommanderIntent::Assault
					|| CurrentDecision.Intent == EIFCommanderIntent::Defend);
				const bool bAllowRareWarChest = (Snapshot.Supplies >= WarChestNeeded)
					&& bCombatPushOrDefense
					&& ((Snapshot.QueuedCombatUnits + QueuedThisTick) == 0);
				if (!bAllowRareWarChest)
				{
					continue;
				}
			}

			AIFStructure* const Barracks = RecruitSubsystem->FindBestProducerForTeam(
				GetMyTeamIdRaw(), EIFProductionCapability::Military);
			if (!IsValid(Barracks) || !RecruitSubsystem->RequestRecruitById(GetMyTeamIdRaw(), Cand.UnitId, Barracks))
			{
				continue;
			}

			++QueuedThisTick;
			ProjectedUpkeepAdded += UnitUpkeep;
			switch (Cand.Type)
			{
			case EIFRecruitUnitType::HeavyMeleeUnit: ++CurBrute; break;
			case EIFRecruitUnitType::RangedUnit:     ++CurMarksman; break;
			case EIFRecruitUnitType::SiegeUnit:      ++CurSiege; break;
			case EIFRecruitUnitType::CombatUnit:
			default:                                 ++CurMelee; break;
			}

			const FIFResourceBundle PostBalances = Economy->GetTeamBalances(GetMyTeamIdRaw());
			UE_LOG(LogIFCommander, Log,
				TEXT("[%.1fs] Action: Queued %s at %s (Army: %d+%d/%d | S:%d B:%d M:%d Sg:%d | Supplies:%d Power:%d)"),
				Snapshot.WorldTimeSeconds,
				*Cand.UnitId.ToString(),
				*GetNameSafe(Barracks),
				Snapshot.FriendlyCombatUnits,
				Snapshot.QueuedCombatUnits + QueuedThisTick,
				Config.MaxArmySize,
				CurMelee, CurBrute, CurMarksman, CurSiege,
				PostBalances.Supplies,
				PostBalances.Power);
			bQueuedAny = true;
			break;
		}

		if (!bQueuedAny)
		{
			break;
		}
	}

	return QueuedThisTick > 0;
}

AIFCommanderAIController::FIFCommanderTacticalPlan AIFCommanderAIController::ResolveTacticalPlan(
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	int32 AvailableUnitCount,
	bool bHasAliveCommander) const
{
	FIFCommanderTacticalPlan Plan;
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return Plan;
	}
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();

	const AIFStructure* const FriendlyKeep = FindTeamKeep(World, GetMyTeamIdRaw());
	const FVector KeepLoc = IsValid(FriendlyKeep) ? FriendlyKeep->GetActorLocation()
		: (IsValid(GetPawn()) ? GetPawn()->GetActorLocation() : FVector::ZeroVector);
	const FVector ForwardDir = ComputeForwardDirFromKeep(KeepLoc);
	const FVector StagingLoc = KeepLoc + ForwardDir * 440.f;

	// 1. Defend: protect friendly base & territories from local attackers.
	if (CurrentDecision.Intent == EIFCommanderIntent::Defend)
	{
		TArray<const AIFTerritory*> FriendlyTerritories;
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
			{
				if (const AIFTerritory* const Terr = TerrWeak.Get();
					IsValid(Terr) && Terr->GetGenericTeamId().GetId() == GetMyTeamIdRaw())
				{
					FriendlyTerritories.Add(Terr);
				}
			}
		}

		AActor* BestThreat = nullptr;
		float BestDistSq = TNumericLimits<float>::Max();
		const float ThreatRadiusSq = FMath::Square(Config.LocalThreatRadiusCm + 400.f);

		TArray<AIFBaseCharacter*> AllCharacters;
		if (IsValid(Registry))
		{
			Registry->GetAllCharacters(AllCharacters);
		}
		for (AIFBaseCharacter* const Char : AllCharacters)
		{
			if (!IsValid(Char) || Char->IsDead()
				|| IFTeamUtils::SolveAttitude(GetMyTeamId(), Char->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const FVector Loc = Char->GetActorLocation();
			const float DistToKeepSq = FVector::DistSquared2D(Loc, KeepLoc);
			bool bInFriendlyZone = DistToKeepSq <= ThreatRadiusSq;
			if (!bInFriendlyZone)
			{
				for (const AIFTerritory* const Terr : FriendlyTerritories)
				{
					if (Terr->ContainsPoint2D(Loc))
					{
						bInFriendlyZone = true;
						break;
					}
				}
			}
			if (bInFriendlyZone && DistToKeepSq < BestDistSq)
			{
				BestDistSq = DistToKeepSq;
				BestThreat = Char;
			}
		}

		if (IsValid(BestThreat))
		{
			// Utility-driven HoldInsideWalls vs SallyOut (continuous scores with hysteresis + tower/health awareness).
			int32 StandingDefenseTowers = 0;
			const AIFGateDoor* NearestGate = nullptr;
			float NearestGateToThreatSq = TNumericLimits<float>::Max();
			TArray<AIFStructure*> FriendlyStructures;
			if (IsValid(Registry))
			{
				Registry->GetStructuresForTeam(GetMyTeamId(), FriendlyStructures);
			}
			for (const AIFStructure* const Struct : FriendlyStructures)
			{
				if (!IsValid(Struct) || !Struct->IsStructureAlive() || Struct->GetGenericTeamId().GetId() != GetMyTeamIdRaw())
				{
					continue;
				}
				if (Struct->GetStructureType() == EIFStructureType::GuardTower
					&& Struct->IsStructureActive()
					&& FVector::DistSquared2D(Struct->GetActorLocation(), KeepLoc) <= FMath::Square(1500.f))
				{
					++StandingDefenseTowers;
				}
				else if (const AIFGateDoor* const Gate = Cast<AIFGateDoor>(Struct))
				{
					if (FVector::DistSquared2D(Gate->GetActorLocation(), KeepLoc) <= FMath::Square(1350.f))
					{
						const float DistToThreatSq = FVector::DistSquared2D(Gate->GetActorLocation(), BestThreat->GetActorLocation());
						if (DistToThreatSq < NearestGateToThreatSq)
						{
							NearestGateToThreatSq = DistToThreatSq;
							NearestGate = Gate;
						}
					}
				}
			}

			float SumDefenderHp = 0.f;
			int32 AliveDefenders = 0;
			TArray<AIFBaseCharacter*> FriendlyCharacters;
			if (IsValid(Registry))
			{
				Registry->GetCharactersForTeam(GetMyTeamId(), FriendlyCharacters);
			}
			for (const AIFBaseCharacter* const Char : FriendlyCharacters)
			{
				const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
				if (IsValid(Unit) && Unit->IsAlive() && Unit->GetGenericTeamId().GetId() == GetMyTeamIdRaw())
				{
					if (const UIFHealthComponent* const UHP = Unit->GetHealthComponent())
					{
						SumDefenderHp += UHP->GetHealthPercent();
						++AliveDefenders;
					}
				}
			}
			const float AvgUnitHp = (AliveDefenders > 0) ? (SumDefenderHp / static_cast<float>(AliveDefenders)) : 1.f;
			const bool bHealthyDefenders = (AvgUnitHp >= 0.78f) && (!bHasAliveCommander || Snapshot.CommanderHealthPercent >= 0.72f);

			const float UnitForcePower = EstimateFriendlyForcePower(AvailableUnitCount, bHasAliveCommander && !bCommanderRetreating);
			const float TowerSupportPower = static_cast<float>(StandingDefenseTowers) * 2.5f;
			const float FriendlyDefPower = UnitForcePower + TowerSupportPower;
			const float AttackerPower = EstimateLocalHostilePower(World, GetMyTeamId(), KeepLoc, 1650.f);
			const bool bEnemyOutsideCourtyard = (FVector::DistSquared2D(BestThreat->GetActorLocation(), KeepLoc) > FMath::Square(580.f));

			float HoldInsideScore = 0.f;
			if (IsValid(NearestGate) && StandingDefenseTowers > 0)
			{
				HoldInsideScore += FMath::Min(0.85f, 0.25f * static_cast<float>(StandingDefenseTowers));
				HoldInsideScore += 0.30f;
			}
			else if (StandingDefenseTowers > 0)
			{
				HoldInsideScore += FMath::Min(0.45f, 0.15f * static_cast<float>(StandingDefenseTowers));
			}
			if (!bHealthyDefenders)
			{
				HoldInsideScore += 0.38f;
			}
			HoldInsideScore += FMath::Clamp((AttackerPower - UnitForcePower) * 0.08f, -0.25f, 0.55f);
			HoldInsideScore += bEnemyOutsideCourtyard ? 0.20f : -0.60f;
			if (bHoldingInsideWalls)
			{
				HoldInsideScore += 0.18f;
			}

			float SallyOutScore = 0.30f;
			SallyOutScore += FMath::Clamp((FriendlyDefPower - AttackerPower) * 0.10f, -0.30f, 0.65f);
			if (bHealthyDefenders)
			{
				SallyOutScore += 0.25f;
			}
			if (!bEnemyOutsideCourtyard)
			{
				SallyOutScore += 0.65f;
			}
			if (StandingDefenseTowers == 0 && Snapshot.CriticalStructureRecentDamageRatio > 0.04f)
			{
				// Without standing tower cover, sally out to stop attackers from unopposed wall/structure chipping.
				SallyOutScore += 0.35f;
			}
			if (Snapshot.bIsTeamStarving)
			{
				SallyOutScore += 0.50f;
			}
			if (!bHoldingInsideWalls)
			{
				SallyOutScore += 0.18f;
			}

			if (HoldInsideScore > SallyOutScore && StandingDefenseTowers > 0 && IsValid(NearestGate))
			{
				const FVector TowardKeepDir = (KeepLoc - NearestGate->GetActorLocation()).GetSafeNormal2D();
				const FVector SafeDir = !TowardKeepDir.IsNearlyZero() ? TowardKeepDir : -ForwardDir;
				Plan.Primary.Location = NearestGate->GetActorLocation() + SafeDir * 270.f;
				Plan.Primary.TargetLabel = TEXT("InsideWallsHold");
				Plan.Primary.ReasonTag = TEXT("DefendInsideWalls");
				Plan.Primary.Purpose = EObjectivePurpose::DefendInsideWalls;
				Plan.Primary.bValid = true;
				return Plan;
			}

			Plan.Primary.TargetActor = BestThreat;
			Plan.Primary.Location = BestThreat->GetActorLocation();
			Plan.Primary.TargetLabel = GetNameSafe(BestThreat);
			Plan.Primary.ReasonTag = TEXT("DefendBase");
			Plan.Primary.Purpose = EObjectivePurpose::InterceptBaseThreat;
			Plan.Primary.bValid = true;
			return Plan;
		}

		Plan.Primary.Location = KeepLoc + ForwardDir * 440.f;
		Plan.Primary.TargetLabel = TEXT("KeepDefenseRally");
		Plan.Primary.ReasonTag = TEXT("DefendRally");
		Plan.Primary.bValid = true;
		return Plan;
	}

	// 2. Scan safe/unguarded opportunities (UnguardedMidStructure & CaptureNeutralFlag) for Raid detachment or Main Force.
	AIFStructure* BestUnguardedStruct = nullptr;
	float BestUnguardedDistSq = TNumericLimits<float>::Max();
	int32 UnguardedReqUnits = 3;

	TArray<AIFStructure*> AllStructures;
	if (IsValid(Registry))
	{
		Registry->GetAllStructures(AllStructures);
	}
	for (AIFStructure* const Struct : AllStructures)
	{
		if (!IsValid(Struct)
			|| !Struct->IsStructureAlive()
			|| IFTeamUtils::SolveAttitude(GetMyTeamId(), Struct->GetGenericTeamId()) != ETeamAttitude::Hostile
			|| Struct->IsKeep())
		{
			continue;
		}
		const FVector Loc = Struct->GetActorLocation();
		const float LocalDefPower = EstimateLocalHostilePower(World, GetMyTeamId(), Loc, 950.f);
		if (LocalDefPower <= 1.0f)
		{
			const float DistSq = FVector::DistSquared2D(KeepLoc, Loc);
			if (DistSq < BestUnguardedDistSq)
			{
				BestUnguardedDistSq = DistSq;
				BestUnguardedStruct = Struct;
				UnguardedReqUnits = FMath::Clamp(FMath::CeilToInt(LocalDefPower * 1.25f), 2, 4);
			}
		}
	}

	const AIFTerritory* BestNeutralFlag = nullptr;
	const AIFTerritory* AnyNeutralFlag = nullptr;
	const AIFTerritory* HeldMidTerritory = nullptr;
	float BestFlagDistSq = TNumericLimits<float>::Max();
	float AnyFlagDistSq = TNumericLimits<float>::Max();
	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
	{
		for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
		{
			const AIFTerritory* const Terr = TerrWeak.Get();
			if (!IsValid(Terr))
			{
				continue;
			}
			const uint8 OwnerId = Terr->GetGenericTeamId().GetId();
			if (OwnerId == IFTeamIds::Neutral)
			{
				const FVector FlagLoc = Terr->GetFlagWorldLocation();
				const float DistSq = FVector::DistSquared2D(KeepLoc, FlagLoc);
				if (DistSq < AnyFlagDistSq)
				{
					AnyFlagDistSq = DistSq;
					AnyNeutralFlag = Terr;
				}
				const float LocalDefPower = EstimateLocalHostilePower(World, GetMyTeamId(), FlagLoc, 950.f);
				if (LocalDefPower <= 1.0f && DistSq < BestFlagDistSq)
				{
					BestFlagDistSq = DistSq;
					BestNeutralFlag = Terr;
				}
			}
			else if (OwnerId == GetMyTeamIdRaw() && Terr->IsInitiallyNeutralTerritory())
			{
				HeldMidTerritory = Terr;
			}
		}
	}

	const bool bCanSendCaptureForce = IsValid(AnyNeutralFlag) && AvailableUnitCount >= Config.MinEscortArmySize
		&& HasClearNavPathToPoint(World, StagingLoc, AnyNeutralFlag->GetFlagWorldLocation());
	const float HomeThreat = FMath::Max(0.f, static_cast<float>(Snapshot.LocalAttackerCount - Snapshot.LocalDefenderCount));
	Plan.HomeUtility = 0.34f + 0.20f * Config.FortifyWeight + 0.045f * FMath::Min(HomeThreat, 6.f);
	Plan.HomeUtility += Snapshot.FriendlyBarracksCount == 0 ? 0.18f : 0.f;
	Plan.HomeUtility += Snapshot.bIsTeamStarving || Snapshot.NetSuppliesPerCycle < 8 ? 0.12f : 0.f;
	Plan.HomeUtility += (1.f - Snapshot.FriendlyKeepHealthPercent) * 0.25f;
	if (bCanSendCaptureForce)
	{
		const FVector FlagLocation = AnyNeutralFlag->GetFlagWorldLocation();
		const float FriendlyPower = EstimateFriendlyForcePower(AvailableUnitCount, bHasAliveCommander && !bCommanderRetreating);
		const float OpposingPower = EstimateLocalHostilePower(World, GetMyTeamId(), FlagLocation, 950.f);
		const float ForceAdvantage = (FriendlyPower - OpposingPower) / (1.f + FriendlyPower + OpposingPower);
		const float Exposure = FMath::Clamp(FVector::Dist2D(KeepLoc, FlagLocation) / 4000.f, 0.f, 1.5f);
		Plan.MidfieldUtility = 0.26f + 0.20f * Config.ExpandWeight + 0.18f * Config.EscortWeight + 0.18f * Config.AssaultWeight;
		Plan.MidfieldUtility += 0.22f * ForceAdvantage - 0.20f * Exposure + FieldOpportunityBias;
		if (LastDispatchedPurpose == EObjectivePurpose::CaptureNeutral)
		{
			Plan.MidfieldUtility += 0.10f;
		}
	}
	const bool bContestMidfield = bCanSendCaptureForce && Plan.MidfieldUtility > Plan.HomeUtility;

	auto PopulateRaidOpportunity = [&]()
	{
		if (IsValid(BestUnguardedStruct))
		{
			Plan.Raid.Location = ResolveStructureApproachLocation(BestUnguardedStruct, KeepLoc);
			Plan.Raid.TargetActor = BestUnguardedStruct;
			Plan.Raid.TargetLabel = GetNameSafe(BestUnguardedStruct);
			Plan.Raid.ReasonTag = TEXT("UnguardedMidStructure");
			Plan.Raid.bValid = true;
			Plan.RaidDesiredUnits = UnguardedReqUnits;
		}
		else if (IsValid(BestNeutralFlag) && bContestMidfield)
		{
			Plan.Raid.Location = BestNeutralFlag->GetFlagWorldLocation();
			Plan.Raid.TargetLabel = TEXT("NeutralFlag");
			Plan.Raid.ReasonTag = TEXT("CaptureNeutralFlag");
			Plan.Raid.bValid = true;
			Plan.RaidDesiredUnits = 2;
		}
	};

	// 3. Assault: Capture unclaimed Natural Territory first, then combat-power & learning-gated push.
	if (CurrentDecision.Intent == EIFCommanderIntent::Assault)
	{
		if (bContestMidfield)
		{
			Plan.Primary.Location = AnyNeutralFlag->GetFlagWorldLocation();
			Plan.Primary.TargetLabel = TEXT("NaturalTerritory");
			Plan.Primary.ReasonTag = TEXT("CaptureNaturalTerritory");
			Plan.Primary.Purpose = EObjectivePurpose::CaptureNeutral;
			Plan.Primary.bValid = true;
			Plan.Raid.bValid = false;
			return Plan;
		}

		const bool bCommanderReady = bHasAliveCommander && !bCommanderRetreating;
		const float AvailablePower = EstimateFriendlyForcePower(AvailableUnitCount, bCommanderReady);

		// Prefer capturing reachable / Keep-less hostile territories directly via their Flag (bypassing open doors or exposed flanks).
		const AIFTerritory* BestCapturableEnemyTerr = nullptr;
		float BestCapturableDistSq = TNumericLimits<float>::Max();
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
			{
				const AIFTerritory* const Terr = TerrWeak.Get();
				if (!IsValid(Terr)
					|| IFTeamUtils::SolveAttitude(GetMyTeamId(), Terr->GetGenericTeamId()) != ETeamAttitude::Hostile)
				{
					continue;
				}
				const FVector FlagLoc = Terr->GetFlagWorldLocation();
				if (!HasClearNavPathToPoint(World, StagingLoc, FlagLoc))
				{
					continue;
				}
				const bool bKeepLess = !Terr->HasActiveKeep();
				const float ScoreDistSq = FVector::DistSquared2D(KeepLoc, FlagLoc) * (bKeepLess ? 0.25f : 1.0f);
				if (ScoreDistSq < BestCapturableDistSq)
				{
					BestCapturableDistSq = ScoreDistSq;
					BestCapturableEnemyTerr = Terr;
				}
			}
		}

		if (IsValid(BestCapturableEnemyTerr))
		{
			const FVector FlagLoc = BestCapturableEnemyTerr->GetFlagWorldLocation();
			const float LocalDefPower = EstimateLocalHostilePower(World, GetMyTeamId(), FlagLoc, 950.f);
			const float RequiredAdvantageRatio = 0.95f + (0.12f * static_cast<float>(Snapshot.ConsecutiveFailedAssaults));
			const bool bMaxForcePush = (AvailableUnitCount >= FMath::Max(Config.TargetArmySize, Config.MaxArmySize - 4));
			const bool bEnoughForCapture = (AvailableUnitCount >= Snapshot.EffectiveMinAssaultArmySize)
				&& (bMaxForcePush || AvailablePower >= (LocalDefPower * RequiredAdvantageRatio));
			if (bEnoughForCapture)
			{
				Plan.Primary.Location = FlagLoc;
				Plan.Primary.TargetLabel = BestCapturableEnemyTerr->GetName();
				Plan.Primary.ReasonTag = TEXT("CaptureEnemyTerritory");
				Plan.Primary.bValid = true;
				Plan.Raid.bValid = false;
				return Plan;
			}
		}

		AIFStructure* BestForwardStruct = nullptr;
		float BestStructDistSq = TNumericLimits<float>::Max();
		AIFStructure* EnemyKeep = nullptr;

		TArray<AIFStructure*> HostileStructures;
		if (IsValid(Registry))
		{
			Registry->GetAllStructures(HostileStructures);
		}
		for (AIFStructure* const Struct : HostileStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive()
				|| IFTeamUtils::SolveAttitude(GetMyTeamId(), Struct->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			if (Struct->IsKeep())
			{
				EnemyKeep = Struct;
				continue;
			}
			const EIFStructureType Type = Struct->GetStructureType();
			if (Type == EIFStructureType::Barracks || Type == EIFStructureType::GuardTower || Type == EIFStructureType::Gate)
			{
				const float DistSq = FVector::DistSquared2D(KeepLoc, Struct->GetActorLocation());
				if (DistSq < BestStructDistSq)
				{
					BestStructDistSq = DistSq;
					BestForwardStruct = Struct;
				}
			}
		}

		// Only consider enemy units/Hero if they are forward or contesting near the friendly push (never chase Hero across map when structures/flags exist).
		AIFBaseCharacter* BestForwardEnemy = nullptr;
		float BestEnemyDistSq = TNumericLimits<float>::Max();
		TArray<AIFBaseCharacter*> HostileCharacters;
		if (IsValid(Registry))
		{
			Registry->GetAllCharacters(HostileCharacters);
		}
		for (AIFBaseCharacter* const Char : HostileCharacters)
		{
			if (!IsValid(Char) || Char->IsDead()
				|| IFTeamUtils::SolveAttitude(GetMyTeamId(), Char->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const FVector CharLoc = Char->GetActorLocation();
			const float DistToKeepSq = FVector::DistSquared2D(KeepLoc, CharLoc);
			if (Char->IsCommanderHero() && (IsValid(BestUnguardedStruct) || IsValid(BestNeutralFlag)))
			{
				// Do not chase Hero across the map when unguarded structures or neutral flags are open.
				if (DistToKeepSq > FMath::Square(2400.f))
				{
					continue;
				}
			}
			if (DistToKeepSq < BestEnemyDistSq)
			{
				BestEnemyDistSq = DistToKeepSq;
				BestForwardEnemy = Char;
			}
		}

		AIFStructure* PrimaryStruct = IsValid(BestForwardStruct) ? BestForwardStruct : EnemyKeep;
		if (IsValid(PrimaryStruct))
		{
			// If a GuardTower covers this target within 950 cm, prioritize destroying the covering GuardTower first.
			if (PrimaryStruct->GetStructureType() != EIFStructureType::GuardTower)
			{
				if (AIFStructure* const CoveringTower = FindCoveringHostileTower(World, GetMyTeamId(), PrimaryStruct->GetActorLocation(), 950.f))
				{
					PrimaryStruct = CoveringTower;
				}
			}

			const FVector TargetLoc = PrimaryStruct->GetActorLocation();
			const float LocalDefPower = EstimateLocalHostilePower(World, GetMyTeamId(), TargetLoc, 950.f);
			const float RequiredAdvantageRatio = 1.05f + (0.15f * static_cast<float>(Snapshot.ConsecutiveFailedAssaults));
			const bool bMaxForcePush = (AvailableUnitCount >= FMath::Max(Config.TargetArmySize, Config.MaxArmySize - 4));
			const bool bEnoughForSiege = (AvailableUnitCount >= Snapshot.EffectiveMinAssaultArmySize)
				&& (bMaxForcePush || AvailablePower >= (LocalDefPower * RequiredAdvantageRatio));
			if (bEnoughForSiege)
			{
				Plan.Primary.TargetActor = PrimaryStruct;
				Plan.Primary.Location = ResolveStructureApproachLocation(PrimaryStruct, KeepLoc);
				Plan.Primary.TargetLabel = GetNameSafe(PrimaryStruct);
				Plan.Primary.ReasonTag = (PrimaryStruct->GetStructureType() == EIFStructureType::GuardTower)
					? TEXT("DestroyCoveringTower")
					: TEXT("ConcentratedPush");
				Plan.Primary.bValid = true;

				// Suppress small SplitRaid trickle detachments whenever enemy is fortified or previous assaults failed.
				if (Snapshot.ConsecutiveFailedAssaults == 0
					&& !Snapshot.bEnemyPerimeterFortified
					&& AvailableUnitCount >= (Snapshot.EffectiveMinAssaultArmySize + 4))
				{
					PopulateRaidOpportunity();
					if (Plan.Raid.bValid && Plan.Raid.TargetActor.Get() == PrimaryStruct)
					{
						Plan.Raid.bValid = false;
					}
				}
				return Plan;
			}

			// Outmatched at heavily defended target: take unguarded targets/neutral flags or regroup for a bigger siege army.
			PopulateRaidOpportunity();
			if (Plan.Raid.bValid && AvailableUnitCount >= Snapshot.EffectiveMinAssaultArmySize)
			{
				Plan.Primary = Plan.Raid;
				Plan.Raid.bValid = false;
				return Plan;
			}

			Plan.Primary.Location = IsValid(HeldMidTerritory) ? HeldMidTerritory->GetFlagWorldLocation() : StagingLoc;
			Plan.Primary.TargetLabel = IsValid(HeldMidTerritory) ? TEXT("MidTerritoryStaging") : TEXT("BaseFrontStaging");
			Plan.Primary.ReasonTag = TEXT("InsufficientPower_Regroup");
			Plan.Primary.bValid = true;
			Plan.Raid.bValid = false;
			return Plan;
		}

		if (IsValid(BestForwardEnemy))
		{
			Plan.Primary.TargetActor = BestForwardEnemy;
			Plan.Primary.Location = BestForwardEnemy->GetActorLocation();
			Plan.Primary.TargetLabel = GetNameSafe(BestForwardEnemy);
			Plan.Primary.ReasonTag = TEXT("ConcentratedPush");
			Plan.Primary.bValid = true;
			return Plan;
		}
	}

	// 4. Non-Assault / Non-Defend intents: prioritize capturing Natural Territory & keeping presence in held Midfield.
	if (bContestMidfield)
	{
		Plan.Primary.Location = AnyNeutralFlag->GetFlagWorldLocation();
		Plan.Primary.TargetLabel = TEXT("NaturalTerritory");
		Plan.Primary.ReasonTag = TEXT("CaptureNaturalTerritory");
		Plan.Primary.Purpose = EObjectivePurpose::CaptureNeutral;
		Plan.Primary.bValid = true;
		Plan.Raid.bValid = false;
		return Plan;
	}

	if (IsValid(HeldMidTerritory) && Snapshot.bMidTerritoryNeedsBuildOrFortify)
	{
		Plan.Primary.Location = HeldMidTerritory->GetFlagWorldLocation();
		Plan.Primary.TargetLabel = TEXT("HoldMidTerritory");
		Plan.Primary.ReasonTag = TEXT("HoldNaturalTerritory");
		Plan.Primary.bValid = true;
		Plan.Raid.bValid = false;
		return Plan;
	}

	if (AvailableUnitCount >= Snapshot.EffectiveMinAssaultArmySize + 2
		&& Snapshot.ConsecutiveFailedAssaults == 0
		&& !Snapshot.bEnemyPerimeterFortified)
	{
		PopulateRaidOpportunity();
		if (Plan.Raid.bValid)
		{
			Plan.RaidDesiredUnits = FMath::Clamp(AvailableUnitCount / 3, 3, 5);
		}
	}

	Plan.Primary.Location = StagingLoc;
	Plan.Primary.TargetLabel = TEXT("BaseFrontStaging");
	Plan.Primary.ReasonTag = TEXT("BaseFrontStaging");
	Plan.Primary.bValid = true;
	return Plan;
}

void AIFCommanderAIController::DispatchSquadTactics(
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	const FIFCommanderTacticalPlan& Plan)
{
	UWorld* const World = GetWorld();
	UIFSquadCommandSubsystem* const SquadCmd = IsValid(World) ? World->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr;
	if (!IsValid(World) || !IsValid(SquadCmd) || !Plan.Primary.bValid)
	{
		return;
	}

	const FIFCommanderTacticalObjective& Objective = Plan.Primary;
	CurrentObjectiveLocation = Objective.Location;
	bHasObjectiveLocation = true;

	TArray<AIFUnitCharacter*> AliveUnits;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
	{
		TArray<AIFBaseCharacter*> FriendlyCharacters;
		Registry->GetCharactersForTeam(GetMyTeamId(), FriendlyCharacters);
		AliveUnits.Reserve(FriendlyCharacters.Num());
		for (AIFBaseCharacter* const Char : FriendlyCharacters)
		{
			if (AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char); IsValid(Unit) && Unit->IsAlive())
			{
				AliveUnits.Add(Unit);
			}
		}
	}

	if (AliveUnits.IsEmpty())
	{
		LastEscortUnits.Reset();
		LastDispatchedMainCount = 0;
		LastDispatchedRaidCount = 0;
		return;
	}

	const AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	const bool bHasAliveCommander = IsValid(Commander) && Commander->IsAlive();
	const FVector SortAnchor = bHasAliveCommander ? Commander->GetActorLocation() : Objective.Location;

	Algo::Sort(AliveUnits, [&SortAnchor](const AIFUnitCharacter* A, const AIFUnitCharacter* B)
	{
		return FVector::DistSquared2D(A->GetActorLocation(), SortAnchor)
			< FVector::DistSquared2D(B->GetActorLocation(), SortAnchor);
	});

	// 1. Escort group (closest to Commander, up to EscortUnitCount, capped at half the army when >= 3 units).
	int32 DesiredEscort = 0;
	if (bHasAliveCommander && !bCommanderRetreating && Config.EscortUnitCount > 0 && AliveUnits.Num() >= 3)
	{
		DesiredEscort = FMath::Min(Config.EscortUnitCount, AliveUnits.Num() / 2);
	}

	TArray<AIFUnitCharacter*> EscortUnits;
	TArray<AIFUnitCharacter*> RemainingUnits;
	EscortUnits.Reserve(DesiredEscort);
	RemainingUnits.Reserve(AliveUnits.Num() - DesiredEscort);

	for (int32 i = 0; i < AliveUnits.Num(); ++i)
	{
		if (i < DesiredEscort)
		{
			EscortUnits.Add(AliveUnits[i]);
		}
		else
		{
			RemainingUnits.Add(AliveUnits[i]);
		}
	}

	// 2. Optional Raid / Capture detachment when surplus units exist and a safe opportunity is active.
	TArray<AIFUnitCharacter*> RaidUnits;
	TArray<AIFUnitCharacter*> MainUnits;
	if (Plan.Raid.bValid && Plan.RaidDesiredUnits > 0 && RemainingUnits.Num() >= Plan.RaidDesiredUnits + 2)
	{
		const FVector RaidLoc = Plan.Raid.Location;
		Algo::Sort(RemainingUnits, [&RaidLoc](const AIFUnitCharacter* A, const AIFUnitCharacter* B)
		{
			return FVector::DistSquared2D(A->GetActorLocation(), RaidLoc)
				< FVector::DistSquared2D(B->GetActorLocation(), RaidLoc);
		});
		for (int32 i = 0; i < RemainingUnits.Num(); ++i)
		{
			if (i < Plan.RaidDesiredUnits)
			{
				RaidUnits.Add(RemainingUnits[i]);
			}
			else
			{
				MainUnits.Add(RemainingUnits[i]);
			}
		}
	}
	else
	{
		MainUnits = MoveTemp(RemainingUnits);
	}

	// Dispatch Escort
	bool bEscortChanged = bForceEscortRefresh || (EscortUnits.Num() != LastEscortUnits.Num());
	if (!bEscortChanged)
	{
		for (int32 i = 0; i < EscortUnits.Num(); ++i)
		{
			if (LastEscortUnits[i].Get() != EscortUnits[i])
			{
				bEscortChanged = true;
				break;
			}
		}
	}

	const FGenericTeamId MyTeamId = GetMyTeamId();
	if (bEscortChanged && !EscortUnits.IsEmpty() && bHasAliveCommander)
	{
		SquadCmd->IssueFollowOrder(
			MyTeamId,
			EscortUnits,
			const_cast<AIFCommanderCharacter*>(Commander),
			Config.PreferredEscortFormation,
			105.f);

		LastEscortUnits.Reset(EscortUnits.Num());
		for (AIFUnitCharacter* const Unit : EscortUnits)
		{
			LastEscortUnits.Add(Unit);
		}
		bForceEscortRefresh = false;
	}
	else if (EscortUnits.IsEmpty())
	{
		LastEscortUnits.Reset();
		bForceEscortRefresh = false;
	}

	// Anti-spam throttle + clean reinforcement dispatch so newly recruited squads never sit idle at Keep.
	const bool bIntentChanged = (CurrentDecision.Intent != LastDispatchedIntent);
	const bool bObjectiveShifted = FVector::DistSquared2D(Objective.Location, LastDispatchedObjectiveLoc) > FMath::Square(400.f);
	const bool bTargetChanged = (Objective.TargetActor.Get() != LastDispatchedTargetActor.Get());
	const bool bPurposeChanged = (Objective.Purpose != LastDispatchedPurpose);
	const bool bRaidChanged = (RaidUnits.Num() != LastDispatchedRaidCount)
		|| (Plan.Raid.TargetActor.Get() != LastDispatchedRaidActor.Get())
		|| FVector::DistSquared2D(Plan.Raid.Location, LastDispatchedRaidLoc) > FMath::Square(400.f);

	TArray<AIFUnitCharacter*> IdleMainUnits;
	for (AIFUnitCharacter* const Unit : MainUnits)
	{
		if (const AIFUnitAIController* const UnitAI = Unit->GetUnitController();
			IsValid(UnitAI)
			&& UnitAI->GetUnitAIState() == EIFUnitAIState::Idle
			&& FVector::DistSquared2D(Unit->GetActorLocation(), Objective.Location) > FMath::Square(420.f))
		{
			IdleMainUnits.Add(Unit);
		}
	}

	const bool bAllMainIdle = (!MainUnits.IsEmpty() && IdleMainUnits.Num() == MainUnits.Num());
	const bool bNeedFullMainDispatch = bIntentChanged || bObjectiveShifted || bTargetChanged || bPurposeChanged || bAllMainIdle;
	const int32 MinIdleBatch = (CurrentDecision.Intent == EIFCommanderIntent::Assault) ? 2 : 1;
	const bool bNeedReinforceDispatch = (!bNeedFullMainDispatch && IdleMainUnits.Num() >= MinIdleBatch);

	if (!bNeedFullMainDispatch && !bNeedReinforceDispatch && !bRaidChanged)
	{
		return;
	}

	if (!RaidUnits.IsEmpty() && Plan.Raid.bValid && (bRaidChanged || bNeedFullMainDispatch))
	{
		AActor* const RaidActor = Plan.Raid.TargetActor.Get();
		if (IsValid(RaidActor))
		{
			SquadCmd->IssueAttackTargetOrder(MyTeamId, RaidUnits, RaidActor);
		}
		else
		{
			const FVector RaidFwd = (Plan.Raid.Location - SortAnchor).GetSafeNormal2D();
			const float RaidYaw = !RaidFwd.IsNearlyZero() ? RaidFwd.Rotation().Yaw : 180.f;
			SquadCmd->IssueMoveOrder(
				MyTeamId, RaidUnits, Plan.Raid.Location, RaidYaw, Config.PreferredMainFormation, 105.f);
		}
	}

	if (MainUnits.IsEmpty())
	{
		LastDispatchedIntent = CurrentDecision.Intent;
		LastDispatchedObjectiveLoc = Objective.Location;
		LastDispatchedTargetActor = Objective.TargetActor;
		LastDispatchedPurpose = Objective.Purpose;
		LastDispatchedRaidLoc = Plan.Raid.Location;
		LastDispatchedRaidActor = Plan.Raid.TargetActor;
		LastDispatchedRaidCount = RaidUnits.Num();
		LastDispatchedMainCount = 0;
		return;
	}

	TArray<AIFUnitCharacter*>& UnitsToOrder = bNeedReinforceDispatch ? IdleMainUnits : MainUnits;
	const TCHAR* OrderTypeLabel = TEXT("Move");
	const FVector ForwardDir = (Objective.Location - SortAnchor).GetSafeNormal2D();
	const float FacingYaw = !ForwardDir.IsNearlyZero() ? ForwardDir.Rotation().Yaw : 180.f;

	AActor* const TargetActor = Objective.TargetActor.Get();
	if (IsValid(TargetActor))
	{
		OrderTypeLabel = TEXT("AttackTarget");
		SquadCmd->IssueAttackTargetOrder(MyTeamId, UnitsToOrder, TargetActor);
	}
	else if (Objective.Purpose == EObjectivePurpose::DefendInsideWalls)
	{
		// Leashed defensive hold inside the gate/tower umbrella; defenders hold position rather than chasing attackers outside.
		OrderTypeLabel = TEXT("Move(DefensiveHold)");
		SquadCmd->IssueTemplatedFormationOrder(
			MyTeamId, UnitsToOrder, Objective.Location, FacingYaw,
			Config.DefensiveHoldFormationTemplate.Get(), EIFArmyFormationArchetype::DefensiveHold);
	}
	else if (CurrentDecision.Intent == EIFCommanderIntent::Assault
		|| CurrentDecision.Intent == EIFCommanderIntent::Defend
		|| CurrentDecision.Intent == EIFCommanderIntent::Escort)
	{
		EIFArmyFormationArchetype ChosenArchetype = EIFArmyFormationArchetype::SiegeLine;
		const UIFArmyFormationTemplateDataAsset* ChosenTemplate = Config.SiegeLineFormationTemplate.Get();

		if (CurrentDecision.Intent == EIFCommanderIntent::Defend)
		{
			ChosenArchetype = EIFArmyFormationArchetype::DefensiveHold;
			ChosenTemplate = Config.DefensiveHoldFormationTemplate.Get();
		}
		else if (Snapshot.ActivePersonalityPreset == EIFCommanderPersonalityPreset::Aggressive
			&& !Snapshot.bEnemyPerimeterFortified
			&& Snapshot.FriendlySiegeUnits == 0)
		{
			ChosenArchetype = EIFArmyFormationArchetype::VanguardPush;
			ChosenTemplate = Config.VanguardPushFormationTemplate.Get();
		}

		OrderTypeLabel = TEXT("Move(Templated)");
		SquadCmd->IssueTemplatedFormationOrder(
			MyTeamId, UnitsToOrder, Objective.Location, FacingYaw,
			ChosenTemplate, ChosenArchetype);
	}
	else
	{
		OrderTypeLabel = TEXT("Move(DefensiveHold)");
		SquadCmd->IssueTemplatedFormationOrder(
			MyTeamId, UnitsToOrder, Objective.Location, FacingYaw,
			Config.DefensiveHoldFormationTemplate.Get(), EIFArmyFormationArchetype::DefensiveHold);
	}

	LastDispatchedIntent = CurrentDecision.Intent;
	LastDispatchedObjectiveLoc = Objective.Location;
	LastDispatchedTargetActor = TargetActor;
	LastDispatchedPurpose = Objective.Purpose;
	LastDispatchedRaidLoc = Plan.Raid.Location;
	LastDispatchedRaidActor = Plan.Raid.TargetActor;
	LastDispatchedRaidCount = RaidUnits.Num();
	LastDispatchedMainCount = MainUnits.Num();

	if (!RaidUnits.IsEmpty())
	{
		UE_LOG(LogIFCommander, Log,
			TEXT("[%.1fs] Order: %s -> Main(%d %s/%s -> %s [%s]), SplitRaid(%d -> %s [%s]), Escort(%d)"),
			Snapshot.WorldTimeSeconds,
			FIFCommanderStrategicEvaluator::IntentToString(CurrentDecision.Intent),
			UnitsToOrder.Num(),
			OrderTypeLabel,
			FormationToLabel(Config.PreferredMainFormation),
			*Objective.TargetLabel,
			*Objective.ReasonTag,
			RaidUnits.Num(),
			*Plan.Raid.TargetLabel,
			*Plan.Raid.ReasonTag,
			EscortUnits.Num());
	}
	else
	{
		UE_LOG(LogIFCommander, Log,
			TEXT("[%.1fs] Order: %s -> Main(%d %s/%s), Escort(%d) -> Target: %s [%s]"),
			Snapshot.WorldTimeSeconds,
			FIFCommanderStrategicEvaluator::IntentToString(CurrentDecision.Intent),
			UnitsToOrder.Num(),
			OrderTypeLabel,
			FormationToLabel(Config.PreferredMainFormation),
			EscortUnits.Num(),
			*Objective.TargetLabel,
			*Objective.ReasonTag);
	}
}

void AIFCommanderAIController::TickHeroTactics()
{
	if (!bEnableCommanderAI)
	{
		return;
	}

	UWorld* const World = GetWorld();
	AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	if (!IsValid(World) || !IsValid(Commander) || Commander->IsDead())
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

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	const UIFHealthComponent* const HeroHP = Commander->GetHealthComponent();
	const float HpPct = IsValid(HeroHP) ? HeroHP->GetHealthPercent() : 1.f;
	const double Now = World->GetTimeSeconds();

	const AIFStructure* const FriendlyKeep = FindTeamKeep(World, GetMyTeamIdRaw());
	const bool bKeepAlive = IsValid(FriendlyKeep) && FriendlyKeep->IsStructureAlive();
	float KeepHpPct = 1.f;
	if (bKeepAlive)
	{
		if (const UIFHealthComponent* const KeepHP = FriendlyKeep->GetHealthComponent())
		{
			KeepHpPct = KeepHP->GetHealthPercent();
		}
	}

	const FVector SelfLoc = Commander->GetActorLocation();
	const FVector AnchorLoc = bHasObjectiveLocation ? CurrentObjectiveLocation : SelfLoc;
	AActor* Hostile = nullptr;
	int32 NearbyHostileCount = 0;
	int32 NearbyFriendlyCount = 0;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->FindNearestHostileBounded(
			SelfLoc,
			Config.HeroEngageRadiusCm,
			GetGenericTeamId(),
			Hostile,
			AnchorLoc,
			1600.f,
			true,
			Commander);

		TArray<AIFBaseCharacter*> AllCharacters;
		Registry->GetAllCharacters(AllCharacters);
		for (const AIFBaseCharacter* const Char : AllCharacters)
		{
			if (!IsValid(Char) || Char->IsDead() || Char == Commander)
			{
				continue;
			}
			if (FVector::Dist2D(Char->GetActorLocation(), SelfLoc) > Config.HeroEngageRadiusCm)
			{
				continue;
			}
			const ETeamAttitude::Type Attitude = IFTeamUtils::SolveAttitude(GetMyTeamId(), Char->GetGenericTeamId());
			if (Attitude == ETeamAttitude::Hostile)
			{
				++NearbyHostileCount;
			}
			else if (Attitude == ETeamAttitude::Friendly)
			{
				++NearbyFriendlyCount;
			}
		}
	}

	float NearestHostileHpPct = 1.f;
	if (IsValid(Hostile))
	{
		if (const AIFBaseCharacter* const HostileChar = Cast<AIFBaseCharacter>(Hostile))
		{
			if (const UIFHealthComponent* const HostileHP = HostileChar->GetHealthComponent(); IsValid(HostileHP))
			{
				NearestHostileHpPct = HostileHP->GetHealthPercent();
			}
		}
		else if (const AIFStructure* const HostileStruct = Cast<AIFStructure>(Hostile))
		{
			if (const UIFHealthComponent* const HostileHP = HostileStruct->GetHealthComponent(); IsValid(HostileHP))
			{
				NearestHostileHpPct = HostileHP->GetHealthPercent();
			}
		}
	}

	const bool bRecentlyDamaged = IsValid(HeroHP)
		&& HeroHP->GetTimeSinceLastDamage() < Config.RecentDamageWindowSeconds;
	const bool bOutnumbered = NearbyHostileCount > NearbyFriendlyCount + 1;
	const bool bFriendlySuperiority = NearbyFriendlyCount >= NearbyHostileCount;
	const bool bEndangered = bOutnumbered || (bRecentlyDamaged && NearbyFriendlyCount == 0);
	const bool bTargetFinishable = IsValid(Hostile)
		&& (NearestHostileHpPct < Config.FinishableTargetHealthPercent || NearestHostileHpPct < HpPct);

	const bool bLastStand = !bKeepAlive
		|| (KeepHpPct < Config.LastStandKeepHealthPercent && CurrentDecision.Intent == EIFCommanderIntent::Defend);

	if (bLastStand)
	{
		if (!bCommanderInLastStand)
		{
			bCommanderInLastStand = true;
			bCommanderRetreating = false;
			UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Hero: LastStand (KeepHP %.0f%%)"), Now, KeepHpPct * 100.f);
		}
	}
	else
	{
		bCommanderInLastStand = false;
		const bool bEmergencyRetreat = bKeepAlive
			&& HpPct <= Config.EmergencyRetreatHealthPercent
			&& NearbyHostileCount > 0;
		const bool bStandardRetreat = bKeepAlive
			&& !bEmergencyRetreat
			&& HpPct < Config.RetreatHealthPercent
			&& bEndangered
			&& !bTargetFinishable
			&& !bFriendlySuperiority;
		const bool bStandardBlockedByCooldown = bStandardRetreat
			&& (Now - LastResumeTimeSeconds) < static_cast<double>(Config.RetreatCooldownSeconds);
		if (!bCommanderRetreating && (bEmergencyRetreat || (bStandardRetreat && !bStandardBlockedByCooldown)))
		{
			bCommanderRetreating = true;
			LastRetreatStartTimeSeconds = Now;
			bHasHeroMoveGoal = false;
			UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Hero: Retreating (%s, HP %.0f%%, Hostiles:%d Friendlies:%d TargetHP %.0f%%) -> Keep"),
				Now,
				bEmergencyRetreat ? TEXT("Emergency") : TEXT("Outmatched"),
				HpPct * 100.f,
				NearbyHostileCount,
				NearbyFriendlyCount,
				NearestHostileHpPct * 100.f);
		}
		else if (bCommanderRetreating
			&& HpPct >= Config.ResumeHealthPercent
			&& (Now - LastRetreatStartTimeSeconds) >= static_cast<double>(Config.RetreatCooldownSeconds))
		{
			bCommanderRetreating = false;
			LastResumeTimeSeconds = Now;
			bHasHeroMoveGoal = false;
			UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Hero: Resuming combat (HP %.0f%%)"), Now, HpPct * 100.f);
		}
	}

	if (bCommanderRetreating && bKeepAlive)
	{
		const FVector KeepLoc = FriendlyKeep->GetActorLocation();
		const FVector RetreatSpot = KeepLoc - ComputeForwardDirFromKeep(KeepLoc) * 260.f;
		if (FVector::DistSquared2D(Commander->GetActorLocation(), RetreatSpot) > FMath::Square(180.f))
		{
			if (!bHasHeroMoveGoal || FVector::DistSquared2D(LastHeroMoveGoal, RetreatSpot) > FMath::Square(220.f) || GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				LastHeroMoveGoal = RetreatSpot;
				bHasHeroMoveGoal = true;
				MoveToLocation(RetreatSpot, 90.f, true, true, false, false);
			}
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			StopMovement();
		}
		return;
	}

	// Healthy or Last Stand: engage nearest bounded hostile around objective / Commander.
	UIFPlayerCombatComponent* const Combat = Commander->GetCommanderCombatComponent();
	if (IsValid(Hostile))
	{
		const AIFStructure* const HostileStruct = Cast<AIFStructure>(Hostile);
		const FVector TargetPt = IsValid(HostileStruct)
			? HostileStruct->GetClosestSurfacePoint2D(SelfLoc)
			: Hostile->GetActorLocation();
		const float Dist2D = FVector::Dist2D(SelfLoc, TargetPt);
		const FVector ToTarget = (TargetPt - SelfLoc).GetSafeNormal2D();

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

		if (Dist2D >= 260.f && Dist2D <= 540.f
			&& IsValid(Combat)
			&& Combat->IsCombatReady()
			&& Combat->GetLeapSlamCooldownRemaining() <= 0.f)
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
			MoveToLocation(TargetPt, 110.f, true, true, false, false);
		}
		return;
	}

	// No immediate hostile: advance to shared tactical objective.
	if (bHasObjectiveLocation)
	{
		if (FVector::DistSquared2D(SelfLoc, CurrentObjectiveLocation) > FMath::Square(240.f))
		{
			if (!bHasHeroMoveGoal || FVector::DistSquared2D(LastHeroMoveGoal, CurrentObjectiveLocation) > FMath::Square(220.f) || GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				LastHeroMoveGoal = CurrentObjectiveLocation;
				bHasHeroMoveGoal = true;
				MoveToLocation(CurrentObjectiveLocation, 140.f, true, true, false, false);
			}
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			StopMovement();
			bHasHeroMoveGoal = false;
		}
	}
}

void AIFCommanderAIController::TickStrategicDecision()
{
	if (!bEnableCommanderAI)
	{
		return;
	}
	EvaluateAndExecuteStrategy(false);
}

void AIFCommanderAIController::EvaluateAndExecuteStrategy(bool bEventTriggered)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	PruneDamageSamples(World->GetTimeSeconds(), Config.RapidDamageWindowSeconds);

	FIFCommanderBoardSnapshot Snapshot;
	BuildBoardSnapshot(Snapshot, Config);

	const EIFCommanderIntent PreviousIntent = CurrentDecision.Intent;
	CurrentDecision = FIFCommanderStrategicEvaluator::Evaluate(
		Snapshot, CurrentDecision, Config, DecisionRandomStream, bEventTriggered);

	UpdateAssaultOutcomeTracking(Snapshot, Config);

	if (CurrentDecision.IsValid() && (CurrentDecision.bIntentChanged || CurrentDecision.bWasUrgentOverride))
	{
		UE_LOG(LogIFCommander, Log,
			TEXT("[%.1fs] Intent: %s -> %s (Score: %.2f | Supplies: %d, Power: %d | Friendly Units: %d | Reason: %s)"),
			Snapshot.WorldTimeSeconds,
			FIFCommanderStrategicEvaluator::IntentToString(PreviousIntent),
			FIFCommanderStrategicEvaluator::IntentToString(CurrentDecision.Intent),
			CurrentDecision.Score,
			Snapshot.Supplies,
			Snapshot.Power,
			Snapshot.FriendlyCombatUnits,
			*CurrentDecision.Reason);
	}

	// Tactical dispatch (Escort + Main Force + optional SplitRaid + shared Hero objective).
	if (CurrentDecision.IsValid())
	{
		const FIFCommanderTacticalPlan Plan = ResolveTacticalPlan(
			Snapshot, Config, Snapshot.FriendlyCombatUnits, Snapshot.bCommanderAlive);
		if (!bLoggedOpeningDecision && Plan.Primary.bValid)
		{
			bLoggedOpeningDecision = true;
			UE_LOG(LogIFCommander, Log, TEXT("[IF-Opening] %.1fs %s: %s -> %s (%s; strategic: %s %.2f; midfield %.2f vs home %.2f)"),
				Snapshot.MatchElapsedSeconds, *Config.PersonalityLabel,
				FIFCommanderStrategicEvaluator::IntentToString(CurrentDecision.Intent), *Plan.Primary.TargetLabel,
				*Plan.Primary.ReasonTag, *CurrentDecision.Reason, CurrentDecision.Score, Plan.MidfieldUtility, Plan.HomeUtility);
		}
		bHoldingInsideWalls = Plan.Primary.Purpose == EObjectivePurpose::DefendInsideWalls;
		DispatchSquadTactics(Snapshot, Config, Plan);
		UpdateDynamicGateControls();
	}

	// Decoupled Base Management (runs concurrently alongside tactical commanding).
	if (Snapshot.FriendlyKeepCount > 0 && Snapshot.FriendlyBarracksCount == 0)
	{
		FIFCommanderBuildFailure FailureReason;
		if (!IsValid(FIFCommanderBaseBuilder::TryBuildBarracks(World, Snapshot, Config, false, &FailureReason)))
		{
			LogBuildFailureThrottled(Snapshot.WorldTimeSeconds, TEXT("FirstBarracks"), FailureReason.Message);
		}
		return;
	}

	if (!CurrentDecision.IsValid())
	{
		return;
	}

	const bool bUnderAttack = (Snapshot.LocalAttackerCount > 0 || CurrentDecision.Intent == EIFCommanderIntent::Defend);
	if (!bUnderAttack)
	{
		FIFCommanderBaseBuilder::TryRepairDamagedStructure(World, Snapshot, Config);
	}

	bool bDidMacroBuild = false;
	if (!bUnderAttack
		&& Snapshot.bHasCapturedMidTerritoryNeedingKeep
		&& !Snapshot.bExpandOnBackoff
		&& !Snapshot.bIsTeamStarving
		&& Snapshot.Supplies >= 200
		&& Snapshot.Power >= 50)
	{
		FIFCommanderBuildFailure MidKeepReason;
		if (IsValid(FIFCommanderBaseBuilder::TryBuildMidfieldKeep(World, Snapshot, Config, &MidKeepReason)))
		{
			ExpandBackoffUntilSeconds = -1000.0;
			bDidMacroBuild = true;
		}
		else if (MidKeepReason.ShouldBackOff())
		{
			LogBuildFailureThrottled(Snapshot.WorldTimeSeconds, TEXT("MidfieldKeep"), MidKeepReason.Message);
		}
	}

	if (!bDidMacroBuild && CurrentDecision.Intent == EIFCommanderIntent::Fortify)
	{
		FIFCommanderBuildFailure FailureReason;
		if (IsValid(FIFCommanderBaseBuilder::TryExecuteFortify(World, Snapshot, Config, &FailureReason)))
		{
			FortifyBackoffUntilSeconds = -1000.0;
			bDidMacroBuild = true;
		}
		else if (FailureReason.ShouldBackOff())
		{
			LogBuildFailureThrottled(Snapshot.WorldTimeSeconds, TEXT("Fortify"), FailureReason.Message);
			FortifyBackoffUntilSeconds = Snapshot.WorldTimeSeconds + 4.0;
		}
	}

	if (!bDidMacroBuild && CurrentDecision.Intent == EIFCommanderIntent::Expand)
	{
		FIFCommanderBuildFailure FailureReason;
		if (IsValid(FIFCommanderBaseBuilder::TryExecuteExpand(World, Snapshot, Config, &FailureReason)))
		{
			ExpandBackoffUntilSeconds = -1000.0;
			bDidMacroBuild = true;
		}
		else if (FailureReason.ShouldBackOff())
		{
			LogBuildFailureThrottled(Snapshot.WorldTimeSeconds, TEXT("Expand"), FailureReason.Message);
			ExpandBackoffUntilSeconds = Snapshot.WorldTimeSeconds + 4.0;
		}
	}

	// Parallel base management: keep expanding Bonus Pads / Barracks / Fortifications even while Assaulting or Escorting.
	const bool bArmyReadyOrSurplus = (Snapshot.FriendlyCombatUnits >= Snapshot.EffectiveMinAssaultArmySize) || (Snapshot.Supplies >= 140);
	if (!bDidMacroBuild && !bUnderAttack && bArmyReadyOrSurplus && !Snapshot.bIsTeamStarving)
	{
		const bool bNeedMidKeepOrPad = Snapshot.bHasAvailableEconomyPad
			|| Snapshot.bHasCapturedMidTerritoryNeedingKeep
			|| (Snapshot.bHasCapturedMidTerritory && Snapshot.FriendlyMidBarracksCount == 0 && Snapshot.Supplies >= 180);
		if (!Snapshot.bExpandOnBackoff && bNeedMidKeepOrPad)
		{
			FIFCommanderBuildFailure ExpandReason;
			if (IsValid(FIFCommanderBaseBuilder::TryExecuteExpand(World, Snapshot, Config, &ExpandReason)))
			{
				ExpandBackoffUntilSeconds = -1000.0;
				bDidMacroBuild = true;
			}
			else if (ExpandReason.ShouldBackOff())
			{
				ExpandBackoffUntilSeconds = Snapshot.WorldTimeSeconds + 4.0;
			}
		}
		if (!bDidMacroBuild && !Snapshot.bFortifyOnBackoff && Snapshot.FriendlyDefenseStructureCount < Config.TargetDefenseStructureCount && Snapshot.Supplies >= 90)
		{
			const bool bSavingForMidKeep = Snapshot.bHasCapturedMidTerritoryNeedingKeep
				&& Snapshot.FriendlyDefenseStructureCount >= 3
				&& Snapshot.Supplies < 260;
			if (!bSavingForMidKeep)
			{
				FIFCommanderBuildFailure FortifyReason;
				if (IsValid(FIFCommanderBaseBuilder::TryExecuteFortify(World, Snapshot, Config, &FortifyReason)))
				{
					FortifyBackoffUntilSeconds = -1000.0;
				}
				else if (FortifyReason.ShouldBackOff())
				{
					FortifyBackoffUntilSeconds = Snapshot.WorldTimeSeconds + 4.0;
				}
			}
		}
	}

	TryExecuteRecruitment(Snapshot, Config);
}

void AIFCommanderAIController::UpdateDynamicGateControls()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const double NowSeconds = World->GetTimeSeconds();
	constexpr double GateToggleHysteresisSeconds = 1.75;

	const bool bSallyingOut = (CurrentDecision.Intent == EIFCommanderIntent::Assault
		|| CurrentDecision.Intent == EIFCommanderIntent::Escort
		|| (LastDispatchedPurpose == EObjectivePurpose::InterceptBaseThreat));

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	TArray<AIFStructure*> FriendlyGates;
	TArray<AIFBaseCharacter*> AllCharacters;
	if (IsValid(Registry))
	{
		Registry->GetStructuresForTeam(GetMyTeamId(), FriendlyGates);
		Registry->GetAllCharacters(AllCharacters);
	}
	for (AIFStructure* const Struct : FriendlyGates)
	{
		AIFGateDoor* const Gate = Cast<AIFGateDoor>(Struct);
		if (!IsValid(Gate) || !Gate->IsStructureAlive() || Gate->GetGenericTeamId().GetId() != GetMyTeamIdRaw())
		{
			continue;
		}

		const FVector GateLoc = Gate->GetActorLocation();
		const AIFTerritory* const GateTerr = Gate->GetOwningTerritory();
		const FVector TerrCenter = IsValid(GateTerr) ? GateTerr->GetActorLocation() : FVector(3350.f, 0.f, 140.f);
		const FVector WallAxis = Gate->GetActorForwardVector().GetSafeNormal2D();
		FVector OutwardNormal = !WallAxis.IsNearlyZero() ? FVector(-WallAxis.Y, WallAxis.X, 0.f) : (GateLoc - TerrCenter).GetSafeNormal2D();
		if (FVector::DotProduct(OutwardNormal, GateLoc - TerrCenter) < 0.f)
		{
			OutwardNormal = -OutwardNormal;
		}

		bool bRetreatingInbound = false;
		bool bFriendlyCrossingOutward = false;
		bool bBlockingDoorway = false;
		bool bHostileNearby = false;

		for (const AIFBaseCharacter* const Char : AllCharacters)
		{
			if (!IsValid(Char) || Char->IsDead())
			{
				continue;
			}
			const FVector CharLoc = Char->GetActorLocation();
			const float DistSq = FVector::DistSquared2D(CharLoc, GateLoc);
			const uint8 CharTeam = Char->GetGenericTeamId().GetId();

			if (IFTeamUtils::SolveAttitude(GetMyTeamId(), FGenericTeamId(CharTeam)) == ETeamAttitude::Hostile)
			{
				if (DistSq <= FMath::Square(720.f))
				{
					bHostileNearby = true;
				}
				continue;
			}
			if (CharTeam != GetMyTeamIdRaw() || DistSq > FMath::Square(680.f))
			{
				continue;
			}

			const float CharSide = FVector::DotProduct(CharLoc - GateLoc, OutwardNormal);

			// Determine active destination/target intent (prevents stopped-unit deadlock against a closed gate).
			FVector IntendedDest = FVector::ZeroVector;
			bool bHasIntendedDest = false;
			if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char))
			{
				if (const AIFUnitAIController* const UnitAI = Unit->GetUnitController(); IsValid(UnitAI))
				{
					const EIFUnitAIState State = UnitAI->GetUnitAIState();
					if (const AActor* const Target = UnitAI->GetCurrentCombatTarget(); IsValid(Target))
					{
						IntendedDest = Target->GetActorLocation();
						bHasIntendedDest = true;
					}
					else if (State == EIFUnitAIState::Moving
						|| State == EIFUnitAIState::Returning)
					{
						IntendedDest = UnitAI->GetAssignedSlot();
						bHasIntendedDest = true;
					}
				}
			}
			else if (Char->IsCommanderHero())
			{
				if (bHasHeroMoveGoal)
				{
					IntendedDest = LastHeroMoveGoal;
					bHasIntendedDest = true;
				}
				else if (bHasObjectiveLocation)
				{
					IntendedDest = CurrentObjectiveLocation;
					bHasIntendedDest = true;
				}
			}

			const float DestSide = bHasIntendedDest
				? FVector::DotProduct(IntendedDest - GateLoc, OutwardNormal)
				: CharSide;
			const bool bCrossingPlane = bHasIntendedDest && ((CharSide * DestSide) < -2500.f);
			const bool bMovingTowardGate = Char->GetVelocity().SizeSquared2D() > 900.f
				&& FVector::DotProduct(Char->GetVelocity().GetSafeNormal2D(), (GateLoc - CharLoc).GetSafeNormal2D()) > 0.20f;

			if (DistSq <= FMath::Square(150.f) && (!bHoldingInsideWalls || CharSide > -20.f))
			{
				bBlockingDoorway = true;
			}
			if (CharSide > 20.f && ((bHasIntendedDest && DestSide < -40.f) || bMovingTowardGate || bCommanderRetreating))
			{
				bRetreatingInbound = true;
			}
			else if (bCrossingPlane || (bMovingTowardGate && DistSq <= FMath::Square(460.f)))
			{
				bFriendlyCrossingOutward = true;
			}
		}

		const bool bShouldOpen = bRetreatingInbound
			|| bBlockingDoorway
			|| (!bHoldingInsideWalls && bFriendlyCrossingOutward && (bSallyingOut || !bHostileNearby));

		if (Gate->IsGateOpen() == bShouldOpen)
		{
			continue;
		}

		double& LastToggleTime = GateLastToggleTimeSeconds.FindOrAdd(Gate);
		if (!bRetreatingInbound && (NowSeconds - LastToggleTime) < GateToggleHysteresisSeconds)
		{
			continue;
		}

		Gate->SetGateOpen(bShouldOpen);
		LastToggleTime = NowSeconds;
	}
}
