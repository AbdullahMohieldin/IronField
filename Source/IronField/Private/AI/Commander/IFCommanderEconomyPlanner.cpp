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

	EIFStructureType SelectLowestNetEconomyStructure(
		const UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const FIFBasePlacementPlanner& Planner)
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
			bool bHasPad;
		};

		const FEcoCandidate Candidates[3] = {
			{ EIFStructureType::GoldMine,       Snapshot.NetSuppliesPerCycle, bHasSupplyPad },
			{ EIFStructureType::PowerExtractor, Snapshot.NetPowerPerCycle,    bHasPowerPad  },
			{ EIFStructureType::Farm,           Snapshot.NetFoodPerCycle,     bHasFoodPad   }
		};

		EIFStructureType BestType = EIFStructureType::GoldMine;
		int32 BestScore = INT32_MAX;
		for (const FEcoCandidate& Cand : Candidates)
		{
			if (Planner.IsOnBackoff(Cand.Type, Snapshot.WorldTimeSeconds))
			{
				continue;
			}
			// Bonus pads receive a strong priority offset so unoccupied pads are claimed first
			const int32 EffectiveScore = Cand.NetRate - (Cand.bHasPad ? 1000 : 0);
			if (EffectiveScore < BestScore)
			{
				BestScore = EffectiveScore;
				BestType = Cand.Type;
			}
		}
		return BestType;
	}
}

void FIFCommanderEconomyPlanner::Reset()
{
	PlacementPlanner.Reset();
	ClearBuildGoal();
	bFoodGuardActive = false;
}

void FIFCommanderEconomyPlanner::PinBuildGoal(
	const UWorld* World,
	EIFStructureType GoalType,
	double NowSeconds,
	AIFTerritory* PreferredTerritory)
{
	if (bHasActiveBuildGoal && ActiveBuildGoalType == GoalType && ActiveBuildGoalTerritory.Get() == PreferredTerritory)
	{
		return;
	}

	bHasActiveBuildGoal = true;
	ActiveBuildGoalType = GoalType;
	ActiveBuildGoalTerritory = PreferredTerritory;
	EscrowStartTimeSeconds = NowSeconds;

	ActiveEscrowCost = FIFResourceBundle();
	if (const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr; IsValid(Economy))
	{
		const UIFStructureDataAsset* const Data = FIFBasePlacementPlanner::ResolveStructureData(World, GoalType);
		ActiveEscrowCost = Economy->ResolveStructureCost(GoalType, Data);
	}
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
	const int32 ProjectedNetFood = Snapshot.NetFoodPerCycle - (Snapshot.QueuedCombatUnits * Snapshot.UnitFoodUpkeepPerCycle);
	bFoodGuardActive = Snapshot.bIsTeamStarving || (ProjectedNetFood < MinProjectedNetFood);
	if (bFoodGuardActive && !PlacementPlanner.IsOnBackoff(EIFStructureType::Farm, Now))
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

	// 1. First Barracks
	if (Snapshot.BarracksCount == 0 && Snapshot.ActiveKeepCount > 0 && !PlacementPlanner.IsOnBackoff(EIFStructureType::Barracks, Now))
	{
		OutGoalType = EIFStructureType::Barracks;
		return true;
	}

	// 2. Keep on captured neutral territory needing a Keep (requires friendly presence)
	if (Snapshot.bHasCapturedTerritoryNeedingKeep && !PlacementPlanner.IsOnBackoff(EIFStructureType::Keep, Now))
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

	// 3. Unoccupied BonusZone / economy structure for lowest net rate up to preset cap
	const int32 TotalEco = Snapshot.FarmCount + Snapshot.SupplyBayCount + Snapshot.PowerExtractorCount;
	if (Snapshot.ActiveKeepCount > 0 && (Snapshot.UnoccupiedOwnedBonusZoneCount > 0 || TotalEco < Preset.TargetEconomyStructureCount))
	{
		const EIFStructureType BestEco = SelectLowestNetEconomyStructure(World, Snapshot, PlacementPlanner);
		if (!PlacementPlanner.IsOnBackoff(BestEco, Now))
		{
			OutGoalType = BestEco;
			return true;
		}
	}

	// 4. Field BatteringRam / SiegeTower when intent is Siege
	if (ActiveIntent == EIFCommanderIntent::Siege && Snapshot.ActiveKeepCount > 0)
	{
		const int32 TotalRams = Snapshot.ActiveRamCount + Snapshot.PendingRamBuildCount;
		const int32 TotalTowers = Snapshot.ActiveSiegeTowerCount + Snapshot.PendingSiegeTowerBuildCount;
		if ((TotalRams + TotalTowers) < Preset.MaxActiveSiegeEngines)
		{
			if (TotalRams == 0 && !PlacementPlanner.IsOnBackoff(EIFStructureType::BatteringRam, Now))
			{
				OutGoalType = EIFStructureType::BatteringRam;
				return true;
			}
			if (TotalTowers == 0 && !PlacementPlanner.IsOnBackoff(EIFStructureType::SiegeTower, Now))
			{
				OutGoalType = EIFStructureType::SiegeTower;
				return true;
			}
		}
	}

	// 5. Second Barracks once army is underway
	if (Snapshot.BarracksCount < Preset.MaxBarracksCount
		&& Snapshot.ActiveKeepCount > 0
		&& Snapshot.FriendlyCombatUnits >= 6
		&& !PlacementPlanner.IsOnBackoff(EIFStructureType::Barracks, Now))
	{
		OutGoalType = EIFStructureType::Barracks;
		return true;
	}

	// 6. Perimeter defense (Gate -> GuardTowers -> Walls -> WallStairs) up to preset cap
	if (Snapshot.ActiveKeepCount > 0 && Snapshot.DefenseStructureCount < Preset.TargetDefenseStructureCount)
	{
		if (Snapshot.GateCount == 0 && !PlacementPlanner.IsOnBackoff(EIFStructureType::Gate, Now))
		{
			OutGoalType = EIFStructureType::Gate;
			return true;
		}
		if (Snapshot.GuardTowerCount < 2 && !PlacementPlanner.IsOnBackoff(EIFStructureType::GuardTower, Now))
		{
			OutGoalType = EIFStructureType::GuardTower;
			return true;
		}
		if (Snapshot.WallCount < FMath::Max(2, Preset.TargetDefenseStructureCount - 4)
			&& !PlacementPlanner.IsOnBackoff(EIFStructureType::WallSegment, Now))
		{
			OutGoalType = EIFStructureType::WallSegment;
			return true;
		}
		if (Snapshot.WallCount > 0 && Snapshot.WallStairsCount == 0
			&& !PlacementPlanner.IsOnBackoff(EIFStructureType::WallStairs, Now))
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
	if (Snapshot.ActiveBarracksCount <= 0)
	{
		return;
	}

	const bool bIsDefenseEmergency = (Snapshot.LocalAttackerCount > 0 && Snapshot.FriendlyCombatUnits < 3);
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

	UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>();
	if (!IsValid(Recruit))
	{
		return;
	}

	const uint8 TeamRaw = Snapshot.TeamId.GetId();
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

	const FIFResourceBundle Balances = Snapshot.GetBalances();
	const FIFResourceBundle Escrow = bIsDefenseEmergency ? FIFResourceBundle() : GetActiveEscrowCost();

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
