#include "AI/Commander/IFCommanderEconomyPlanner.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
#include "Stats/IFHealthComponent.h"

namespace
{
	constexpr float RepairCombatClearRadiusCm = 900.f;
	constexpr float RepairOutOfCombatSeconds = 4.0f;

	bool CanAffordAfterEscrow(const FIFResourceBundle& Balance, const FIFResourceBundle& Escrow, const FIFResourceBundle& Cost)
	{
		return (Balance.Supplies - Escrow.Supplies) >= Cost.Supplies
			&& (Balance.Power - Escrow.Power) >= Cost.Power
			&& (Balance.Food - Escrow.Food) >= Cost.Food;
	}

	int32 GetRepairPriority(EIFStructureType Type)
	{
		switch (Type)
		{
		case EIFStructureType::Keep:           return 100;
		case EIFStructureType::Barracks:       return 80;
		case EIFStructureType::GuardTower:     return 65;
		case EIFStructureType::Gate:           return 60;
		case EIFStructureType::Farm:           return 55;
		case EIFStructureType::GoldMine:       return 50;
		case EIFStructureType::PowerExtractor: return 50;
		case EIFStructureType::WallSegment:
		case EIFStructureType::WallCorner:
		case EIFStructureType::WallStairs:     return 30;
		default:                               return 10;
		}
	}

	bool SelectLowestNetEconomyStructure(
		const UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const FIFBasePlacementPlanner& Planner,
		int32 MaxEcoPerType,
		EIFStructureType& OutBestType)
	{
		// Prefer unoccupied bonus zones matching the lowest net rate first
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		bool bHasSupplyPad = false;
		bool bHasPowerPad = false;
		bool bHasFoodPad = false;

		if (IsValid(Registry))
		{
			TArray<AIFEconomyBonusZone*> Zones;
			Registry->GetBonusZones(Zones);
			for (const AIFEconomyBonusZone* const Zone : Zones)
			{
				if (!IsValid(Zone) || Zone->IsOccupiedByEconomyStructure(World))
				{
					continue;
				}
				bool bInOwnedKeepTerr = false;
				for (const FIFCommanderTerritoryInfo& Owned : Snapshot.OwnedTerritories)
				{
					const AIFTerritory* const Terr = Owned.Territory.Get();
					if (IsValid(Terr) && Terr->HasActiveKeep() && Terr->ContainsPoint2D(Zone->GetActorLocation()))
					{
						bInOwnedKeepTerr = true;
						break;
					}
				}
				if (!bInOwnedKeepTerr)
				{
					continue;
				}
				switch (Zone->GetResourceType())
				{
				case EIFResourceType::Supplies: bHasSupplyPad = true; break;
				case EIFResourceType::Power:    bHasPowerPad = true; break;
				case EIFResourceType::Food:     bHasFoodPad = true; break;
				default: break;
				}
			}
		}

		struct FEcoCandidate
		{
			EIFStructureType Type;
			int32 NetRate;
			int32 Count;
			bool bHasPad;
		};

		const FEcoCandidate Candidates[3] = {
			{ EIFStructureType::GoldMine,       Snapshot.NetSuppliesPerCycle, Snapshot.SupplyBayCount,      bHasSupplyPad },
			{ EIFStructureType::PowerExtractor, Snapshot.NetPowerPerCycle,    Snapshot.PowerExtractorCount, bHasPowerPad  },
			{ EIFStructureType::Farm,           Snapshot.NetFoodPerCycle,     Snapshot.FarmCount,           bHasFoodPad   }
		};

		bool bFound = false;
		int32 BestScore = INT32_MAX;
		for (const FEcoCandidate& Cand : Candidates)
		{
			if (Cand.Count >= MaxEcoPerType
				|| Planner.IsOnBackoff(Cand.Type, Snapshot.WorldTimeSeconds)
				|| !IsValid(FIFBasePlacementPlanner::ResolveStructureData(World, Cand.Type)))
			{
				continue;
			}
			// Bonus pads receive a strong priority offset so unoccupied pads are claimed first
			const int32 EffectiveScore = Cand.NetRate - (Cand.bHasPad ? 1000 : 0);
			if (EffectiveScore < BestScore)
			{
				BestScore = EffectiveScore;
				OutBestType = Cand.Type;
				bFound = true;
			}
		}
		return bFound;
	}
}

void FIFCommanderEconomyPlanner::Reset()
{
	PlacementPlanner.Reset();
	ClearBuildGoal();
	bFoodGuardActive = false;
}

bool FIFCommanderEconomyPlanner::PinBuildGoal(
	const UWorld* World,
	EIFStructureType GoalType,
	double NowSeconds,
	AIFTerritory* PreferredTerritory)
{
	if (bHasActiveBuildGoal && ActiveBuildGoalType == GoalType && ActiveBuildGoalTerritory.Get() == PreferredTerritory)
	{
		return true;
	}

	const UIFStructureDataAsset* const StructureData = FIFBasePlacementPlanner::ResolveStructureData(World, GoalType);
	if (!IsValid(StructureData))
	{
		PlacementPlanner.SetBackoff(GoalType, NowSeconds);
		return false;
	}

	bHasActiveBuildGoal = true;
	ActiveBuildGoalType = GoalType;
	ActiveBuildGoalTerritory = PreferredTerritory;
	EscrowStartTimeSeconds = NowSeconds;

	ActiveEscrowCost = FIFResourceBundle();
	if (const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr; IsValid(Economy))
	{
		ActiveEscrowCost = Economy->ResolveStructureCost(GoalType, StructureData);
	}
	return true;
}

void FIFCommanderEconomyPlanner::ClearBuildGoal()
{
	bHasActiveBuildGoal = false;
	ActiveBuildGoalTerritory.Reset();
	ActiveEscrowCost = FIFResourceBundle();
	EscrowStartTimeSeconds = -1000.0;
}

FString FIFCommanderEconomyPlanner::GetActiveBuildGoalSummary(double NowSeconds) const
{
	if (!bHasActiveBuildGoal)
	{
		return TEXT("None");
	}
	const float Remaining = FMath::Max(0.f, static_cast<float>(EscrowTimeoutSeconds - (NowSeconds - EscrowStartTimeSeconds)));
	return FString::Printf(TEXT("%s (Escrow S:%d P:%d F:%d, %.1fs left)%s"),
		FIFBasePlacementPlanner::StructureTypeToLabel(ActiveBuildGoalType),
		ActiveEscrowCost.Supplies,
		ActiveEscrowCost.Power,
		ActiveEscrowCost.Food,
		Remaining,
		bFoodGuardActive ? TEXT(" [FOOD GUARD]") : TEXT(""));
}

void FIFCommanderEconomyPlanner::ExecuteMacroTick(
	UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	const FIFCommanderPresetProfile& Preset,
	EIFCommanderIntent ActiveIntent)
{
	if (!IsValid(World) || Snapshot.TeamId == FGenericTeamId::NoTeam)
	{
		return;
	}

	const double Now = Snapshot.WorldTimeSeconds;
	UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(Economy))
	{
		return;
	}

	// =========================================================================
	// Tier 0: Food Upkeep Guard
	// =========================================================================
	const int32 EffectiveMaxUC = FMath::Clamp(Preset.MaxConcurrentUnderConstruction + FMath::Max(0, Snapshot.KeepCount - 1), 2, 4);
	const int32 MaxEcoPerTypePerKeep = FMath::Max(1, Preset.MaxEcoStructuresPerTypePerKeep);
	const int32 ProjectedNetFood = Snapshot.NetFoodPerCycle - (Snapshot.QueuedCombatUnits * Snapshot.UnitFoodUpkeepPerCycle);
	const int32 MaxFarmsAllowed = FMath::Max(1, Snapshot.ActiveKeepCount) * MaxEcoPerTypePerKeep;
	bFoodGuardActive = Snapshot.bIsTeamStarving || (ProjectedNetFood < MinProjectedNetFood);
	if (bFoodGuardActive
		&& Snapshot.UnderConstructionCount < EffectiveMaxUC
		&& Snapshot.FarmCount < MaxFarmsAllowed
		&& !PlacementPlanner.IsOnBackoff(EIFStructureType::Farm, Now))
	{
		PinBuildGoal(World, EIFStructureType::Farm, Now, Snapshot.HomeTerritory.Get());
	}

	// =========================================================================
	// Tier 1: Single Active Build Goal with Virtual Resource Escrow (15s timeout)
	// =========================================================================
	if (bHasActiveBuildGoal)
	{
		const bool bTimedOut = (Now - EscrowStartTimeSeconds) >= EscrowTimeoutSeconds;
		const bool bBackedOff = PlacementPlanner.IsOnBackoff(ActiveBuildGoalType, Now);
		if (bTimedOut || bBackedOff)
		{
			if (bTimedOut)
			{
				PlacementPlanner.SetBackoff(ActiveBuildGoalType, Now, FIFBasePlacementPlanner::PlacementFailureBackoffSeconds);
			}
			ClearBuildGoal();
		}
	}

	if (!bHasActiveBuildGoal)
	{
		EIFStructureType NextGoal = EIFStructureType::Barracks;
		AIFTerritory* PreferredTerr = nullptr;
		if (SelectNextBuildGoal(World, Snapshot, Preset, ActiveIntent, NextGoal, PreferredTerr))
		{
			PinBuildGoal(World, NextGoal, Now, PreferredTerr);
		}
	}

	if (bHasActiveBuildGoal && Economy->CanAffordBundle(Snapshot.TeamId.GetId(), ActiveEscrowCost))
	{
		EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
		AIFStructure* const Built = PlacementPlanner.TryPlaceStructure(
			World,
			Snapshot,
			ActiveBuildGoalType,
			InvalidReason,
			ActiveBuildGoalTerritory.Get());

		if (IsValid(Built))
		{
			UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Team %u built %s"),
				Now,
				Snapshot.TeamId.GetId(),
				FIFBasePlacementPlanner::StructureTypeToLabel(ActiveBuildGoalType));
			ClearBuildGoal();
		}
		else if (InvalidReason != EIFPlacementInvalidReason::InsufficientResources)
		{
			// Backoff already recorded by PlacementPlanner; release escrow immediately
			ClearBuildGoal();
		}
	}

	// =========================================================================
	// Tier 2: Role-Deficit Recruitment
	// =========================================================================
	const bool bEmergencyRecruitOnly = bFoodGuardActive;
	ExecuteTier2Recruitment(World, Snapshot, Preset, bEmergencyRecruitOnly);

	// =========================================================================
	// Tier 3: Reactive Out-of-Combat Repair
	// =========================================================================
	ExecuteTier3ReactiveRepair(World, Snapshot);
}

bool FIFCommanderEconomyPlanner::SelectNextBuildGoal(
	const UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	const FIFCommanderPresetProfile& Preset,
	EIFCommanderIntent ActiveIntent,
	EIFStructureType& OutGoalType,
	AIFTerritory*& OutPreferredTerritory) const
{
	const double Now = Snapshot.WorldTimeSeconds;
	OutPreferredTerritory = Snapshot.HomeTerritory.Get();

	auto CanBuildType = [this, World, Now](EIFStructureType Type) -> bool
	{
		return !PlacementPlanner.IsOnBackoff(Type, Now)
			&& IsValid(FIFBasePlacementPlanner::ResolveStructureData(World, Type));
	};

	// 2. Keep on captured neutral territory needing a Keep (emergency Keep bypasses UnderConstruction cap)
	if (Snapshot.bHasCapturedTerritoryNeedingKeep && CanBuildType(EIFStructureType::Keep))
	{
		for (const FIFCommanderTerritoryInfo& Owned : Snapshot.OwnedTerritories)
		{
			if (!Owned.bHasActiveKeep && Owned.bHasFriendlyPresence && Owned.Territory.IsValid())
			{
				OutGoalType = EIFStructureType::Keep;
				OutPreferredTerritory = Owned.Territory.Get();
				return true;
			}
		}
	}

	// Gate all non-emergency-Keep build goals while at/above EffectiveMaxUC.
	const int32 EffectiveMaxUC = FMath::Clamp(Preset.MaxConcurrentUnderConstruction + FMath::Max(0, Snapshot.KeepCount - 1), 2, 4);
	if (Snapshot.UnderConstructionCount >= EffectiveMaxUC)
	{
		return false;
	}

	// 1. First Barracks
	if (Snapshot.BarracksCount == 0 && Snapshot.ActiveKeepCount > 0 && CanBuildType(EIFStructureType::Barracks))
	{
		OutGoalType = EIFStructureType::Barracks;
		return true;
	}

	const int32 ActiveKeepScale = FMath::Max(1, Snapshot.ActiveKeepCount);
	const int32 MaxEcoPerType = ActiveKeepScale * FMath::Max(1, Preset.MaxEcoStructuresPerTypePerKeep);
	const int32 TotalEcoCap = Preset.TargetEconomyStructureCount * ActiveKeepScale;
	const int32 TotalEco = Snapshot.FarmCount + Snapshot.SupplyBayCount + Snapshot.PowerExtractorCount;

	// 3. Starter Economy (claim home bonus pads + 1 Farm before starting fortifications)
	if (Snapshot.ActiveKeepCount > 0 && TotalEco < FMath::Min(TotalEcoCap, 3))
	{
		EIFStructureType BestEco = EIFStructureType::GoldMine;
		if (SelectLowestNetEconomyStructure(World, Snapshot, PlacementPlanner, MaxEcoPerType, BestEco) && CanBuildType(BestEco))
		{
			OutGoalType = BestEco;
			return true;
		}
	}

	// 4. Early Core Fortifications (Gate -> 2 GuardTowers -> initial WallSegments)
	if (Snapshot.ActiveKeepCount > 0 && Snapshot.DefenseStructureCount < Preset.TargetDefenseStructureCount)
	{
		const int32 EarlyWallTarget = (Preset.Preset == EIFCommanderPersonalityPreset::Aggressive) ? 2 : 4;
		if (Snapshot.GateCount == 0 && CanBuildType(EIFStructureType::Gate))
		{
			OutGoalType = EIFStructureType::Gate;
			return true;
		}
		if (Snapshot.GuardTowerCount < 2 && CanBuildType(EIFStructureType::GuardTower))
		{
			OutGoalType = EIFStructureType::GuardTower;
			return true;
		}
		if (Snapshot.WallCount < EarlyWallTarget && CanBuildType(EIFStructureType::WallSegment))
		{
			OutGoalType = EIFStructureType::WallSegment;
			return true;
		}
	}

	// 5. Field BatteringRam / SiegeTower when intent is Siege
	if (ActiveIntent == EIFCommanderIntent::Siege && Snapshot.ActiveKeepCount > 0)
	{
		const int32 TotalRams = Snapshot.ActiveRamCount + Snapshot.PendingRamBuildCount;
		const int32 TotalTowers = Snapshot.ActiveSiegeTowerCount + Snapshot.PendingSiegeTowerBuildCount;
		if ((TotalRams + TotalTowers) < Preset.MaxActiveSiegeEngines)
		{
			if (TotalRams == 0 && CanBuildType(EIFStructureType::BatteringRam))
			{
				OutGoalType = EIFStructureType::BatteringRam;
				return true;
			}
			if (TotalTowers == 0 && CanBuildType(EIFStructureType::SiegeTower))
			{
				OutGoalType = EIFStructureType::SiegeTower;
				return true;
			}
		}
	}

	// 6. Second Barracks once army is underway
	if (Snapshot.BarracksCount < Preset.MaxBarracksCount
		&& Snapshot.ActiveKeepCount > 0
		&& Snapshot.FriendlyCombatUnits >= 6
		&& CanBuildType(EIFStructureType::Barracks))
	{
		OutGoalType = EIFStructureType::Barracks;
		return true;
	}

	// 7. Remaining Economy structures up to TotalEcoCap
	if (Snapshot.ActiveKeepCount > 0 && TotalEco < TotalEcoCap)
	{
		EIFStructureType BestEco = EIFStructureType::GoldMine;
		if (SelectLowestNetEconomyStructure(World, Snapshot, PlacementPlanner, MaxEcoPerType, BestEco) && CanBuildType(BestEco))
		{
			OutGoalType = BestEco;
			return true;
		}
	}

	// 8. Full Perimeter Expansion up to TargetDefenseStructureCount
	if (Snapshot.ActiveKeepCount > 0 && Snapshot.DefenseStructureCount < Preset.TargetDefenseStructureCount)
	{
		const int32 MaxGuardTowers = FMath::Min(4, Preset.TargetDefenseStructureCount / 3);
		if (Snapshot.GuardTowerCount < MaxGuardTowers && CanBuildType(EIFStructureType::GuardTower))
		{
			OutGoalType = EIFStructureType::GuardTower;
			return true;
		}
		if (Snapshot.WallCount < FMath::Max(2, Preset.TargetDefenseStructureCount - 4)
			&& CanBuildType(EIFStructureType::WallSegment))
		{
			OutGoalType = EIFStructureType::WallSegment;
			return true;
		}
		if (Snapshot.WallCount >= 2 && Snapshot.WallStairsCount == 0
			&& CanBuildType(EIFStructureType::WallStairs))
		{
			OutGoalType = EIFStructureType::WallStairs;
			return true;
		}
	}

	return false;
}

void FIFCommanderEconomyPlanner::ExecuteTier2Recruitment(
	UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	const FIFCommanderPresetProfile& Preset,
	bool bEmergencyOnly)
{
	UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>();
	if (!IsValid(Recruit))
	{
		return;
	}

	const uint8 TeamRaw = Snapshot.TeamId.GetId();
	const bool bIsDefenseEmergency = (Snapshot.LocalAttackerCount > 0 && Snapshot.FriendlyCombatUnits < 3);
	const FIFResourceBundle Balances = Snapshot.GetBalances();
	const FIFResourceBundle Escrow = bIsDefenseEmergency ? FIFResourceBundle() : GetActiveEscrowCost();

	// Prioritize replacing a lost Worker and scaling workforce for active construction or expansions.
	const int32 TotalWorkers = Snapshot.FriendlyWorkerCount + Snapshot.QueuedWorkerCount;
	const int32 EffectiveKeepCount = FMath::Max(Snapshot.ActiveKeepCount, Snapshot.KeepCount);
	const int32 TargetWorkers = FMath::Clamp(EffectiveKeepCount * 2, 1, 4);
	const bool bNeedFirstWorker = (TotalWorkers < 1);
	const bool bNeedAdditionalWorker = (TotalWorkers < TargetWorkers)
		&& (Snapshot.UnderConstructionCount > 0 || EffectiveKeepCount >= 2)
		&& (Balances.Supplies - Escrow.Supplies) >= 120;
	if ((Snapshot.ActiveKeepCount > 0 || Snapshot.ActiveBarracksCount > 0) && (bNeedFirstWorker || bNeedAdditionalWorker))
	{
		const FName WorkerId = UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::WorkerUnit);
		if (!WorkerId.IsNone())
		{
			const FIFResourceBundle WorkerCost = Recruit->GetRecruitCostById(WorkerId);
			if (CanAffordAfterEscrow(Balances, Escrow, WorkerCost)
				&& Recruit->CanRecruitById(TeamRaw, WorkerId)
				&& Recruit->RequestRecruitById(TeamRaw, WorkerId))
			{
				return;
			}
		}
	}

	if (Snapshot.ActiveBarracksCount <= 0)
	{
		return;
	}

	if (bEmergencyOnly && !bIsDefenseEmergency)
	{
		return;
	}

	const int32 TotalMilitary = Snapshot.FriendlyCombatUnits + Snapshot.QueuedCombatUnits;
	if (TotalMilitary >= Preset.MaxArmySize)
	{
		return;
	}

	const int32 MaxQueueDepth = FMath::Max(2, Snapshot.ActiveBarracksCount * 2);
	if (Snapshot.QueuedCombatUnits >= MaxQueueDepth)
	{
		return;
	}

	const int32 TargetTotal = FMath::Max(Preset.TargetArmySize, TotalMilitary + 1);

	struct FRoleDeficit
	{
		EIFRecruitUnitType RecruitType;
		float Deficit;
	};

	const int32 CurrentMelee = Snapshot.FriendlyMeleeUnits + Snapshot.QueuedMeleeUnits;
	const int32 CurrentBrute = Snapshot.FriendlyBruteUnits + Snapshot.QueuedBruteUnits;
	const int32 CurrentMarksman = Snapshot.FriendlyMarksmanUnits + Snapshot.QueuedMarksmanUnits;
	const int32 CurrentSiege = Snapshot.FriendlySiegeUnits + Snapshot.QueuedSiegeUnits;

	// Ensure enough Melee units to crew active siege engines
	const float SiegeCrewBias = ((Snapshot.ActiveRamCount + Snapshot.ActiveSiegeTowerCount) > 0 && CurrentMelee < 4) ? 4.f : 0.f;

	FRoleDeficit Roles[4] = {
		{ EIFRecruitUnitType::CombatUnit,     (Preset.MeleeRatio * TargetTotal) - CurrentMelee + SiegeCrewBias },
		{ EIFRecruitUnitType::HeavyMeleeUnit, (Preset.BruteRatio * TargetTotal) - CurrentBrute },
		{ EIFRecruitUnitType::RangedUnit,     (Preset.MarksmanRatio * TargetTotal) - CurrentMarksman },
		{ EIFRecruitUnitType::SiegeUnit,      (Preset.SiegeRatio * TargetTotal) - CurrentSiege }
	};

	Algo::Sort(Roles, [](const FRoleDeficit& A, const FRoleDeficit& B)
	{
		return A.Deficit > B.Deficit;
	});

	for (const FRoleDeficit& Role : Roles)
	{
		const FName UnitId = UIFEconomyConfig::UnitTypeToId(Role.RecruitType);
		if (UnitId.IsNone())
		{
			continue;
		}
		const FIFResourceBundle Cost = Recruit->GetRecruitCostById(UnitId);
		if (!CanAffordAfterEscrow(Balances, Escrow, Cost))
		{
			continue;
		}
		if (Recruit->CanRecruitById(TeamRaw, UnitId) && Recruit->RequestRecruitById(TeamRaw, UnitId))
		{
			return;
		}
	}
}

void FIFCommanderEconomyPlanner::ExecuteTier3ReactiveRepair(
	UWorld* World,
	const FIFCommanderSnapshot& Snapshot) const
{
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return;
	}

	TArray<AIFStructure*> FriendlyStructures;
	TArray<AIFBaseCharacter*> AllCharacters;
	Registry->GetStructuresForTeam(Snapshot.TeamId, FriendlyStructures);
	Registry->GetAllCharacters(AllCharacters);

	AIFStructure* BestCandidate = nullptr;
	int32 BestPriority = -1;
	float LowestHpPct = 1.f;

	for (AIFStructure* const Struct : FriendlyStructures)
	{
		if (!IsValid(Struct)
			|| !Struct->IsStructureAlive()
			|| !Struct->IsStructureActive()
			|| Struct->IsRepairing()
			|| !Struct->CanStartRepair())
		{
			continue;
		}

		const UIFHealthComponent* const HP = Struct->GetHealthComponent();
		if (!IsValid(HP) || HP->GetHealthPercent() >= 0.95f || HP->GetTimeSinceLastDamage() < RepairOutOfCombatSeconds)
		{
			continue;
		}

		// Confirm out of active combat (no nearby hostile characters)
		bool bHostileNear = false;
		const FVector StructLoc = Struct->GetActorLocation();
		const float ClearRadiusSq = FMath::Square(RepairCombatClearRadiusCm);
		for (const AIFBaseCharacter* const Char : AllCharacters)
		{
			if (!IsValid(Char) || Char->IsDead())
			{
				continue;
			}
			if (IFTeamUtils::SolveAttitude(Snapshot.TeamId, Char->GetGenericTeamId()) == ETeamAttitude::Hostile
				&& FVector::DistSquared2D(Char->GetActorLocation(), StructLoc) <= ClearRadiusSq)
			{
				bHostileNear = true;
				break;
			}
		}
		if (bHostileNear)
		{
			continue;
		}

		const int32 Priority = GetRepairPriority(Struct->GetStructureType());
		const float HpPct = HP->GetHealthPercent();
		if (Priority > BestPriority || (Priority == BestPriority && HpPct < LowestHpPct))
		{
			BestPriority = Priority;
			LowestHpPct = HpPct;
			BestCandidate = Struct;
		}
	}

	if (IsValid(BestCandidate))
	{
		BestCandidate->StartRepair();
	}
}
