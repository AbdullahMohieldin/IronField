#include "AI/Commander/IFCommanderEconomy.h"

#include "Economy/IFGatherNodeComponent.h"
#include "Economy/IFWorker.h"

int32 FIFCommanderEconomyEvaluator::ResourceTypeToIndex(EIFResourceType Type)
{
	switch (Type)
	{
	case EIFResourceType::Wood:  return 0;
	case EIFResourceType::Stone: return 1;
	case EIFResourceType::Gold:  return 2;
	case EIFResourceType::Food:  return 3;
	default:                     return 0;
	}
}

const TCHAR* FIFCommanderEconomyEvaluator::ResourceTypeToString(EIFResourceType Type)
{
	switch (Type)
	{
	case EIFResourceType::Wood:  return TEXT("Wood");
	case EIFResourceType::Stone: return TEXT("Stone");
	case EIFResourceType::Gold:  return TEXT("Gold");
	case EIFResourceType::Food:  return TEXT("Food");
	default:                     return TEXT("Unknown");
	}
}

FIFCommanderEconomyPlan FIFCommanderEconomyEvaluator::Evaluate(
	const FIFCommanderEconomySnapshot& Snapshot,
	const FIFCommanderEconomyConfig& Config)
{
	FIFCommanderEconomyPlan Plan;

	if (!Snapshot.bHasStandingKeep)
	{
		return Plan;
	}

	// 1. Compute dynamic resource priorities based on actual reserves, planned building costs, and active demand.
	const int32 Wood = Snapshot.Balances.Wood;
	const int32 Stone = Snapshot.Balances.Stone;
	const int32 Gold = Snapshot.Balances.Gold;

	const bool bNeedsBarracks = (Snapshot.FriendlyBarracksCount == 0);
	const bool bWantsGoldMine = (Snapshot.FriendlyGoldMineCount == 0);
	const int32 PlannedWoodNeed = (bNeedsBarracks ? Snapshot.BarracksCost.Wood : 0)
		+ (bWantsGoldMine ? (Snapshot.GoldMineCost.Wood + Config.WoodReserveForGoldMine) : 0);
	const int32 PlannedStoneNeed = bNeedsBarracks ? Snapshot.BarracksCost.Stone : 0;

	float WoodPriority = 0.50f;
	if (Wood < Config.WoodLowThreshold)
	{
		WoodPriority = 0.90f;
	}
	else if (Wood >= Config.WoodAbundantThreshold && Wood >= PlannedWoodNeed + 40)
	{
		// Abundant Wood with no planned shortfall: stop sending extra idle workers unnecessarily.
		WoodPriority = 0.05f;
	}
	if (bNeedsBarracks && Wood < Snapshot.BarracksCost.Wood)
	{
		WoodPriority = FMath::Max(WoodPriority, 0.95f);
	}
	else if (bWantsGoldMine && Wood < Snapshot.GoldMineCost.Wood + Config.WoodReserveForGoldMine)
	{
		WoodPriority = FMath::Max(WoodPriority, 0.85f);
	}

	float StonePriority = 0.50f;
	if (Stone < Config.StoneLowThreshold)
	{
		StonePriority = 0.90f;
	}
	else if (Stone >= Config.StoneAbundantThreshold && Stone >= PlannedStoneNeed + 40)
	{
		// Abundant Stone with no planned shortfall: reduce unnecessary gathering.
		StonePriority = 0.05f;
	}
	if (bNeedsBarracks && Stone < Snapshot.BarracksCost.Stone)
	{
		StonePriority = FMath::Max(StonePriority, 0.98f);
	}

	float GoldPriority = 0.65f;
	if (Gold < Snapshot.CombatUnitRecruitGoldCost)
	{
		GoldPriority = 1.05f;
	}
	else if (Gold < Config.GoldLowThreshold)
	{
		GoldPriority = 0.92f;
	}
	else if (Gold >= Config.GoldAbundantThreshold)
	{
		GoldPriority = 0.08f;
	}
	else if (Gold >= Config.GoldLowThreshold * 2)
	{
		GoldPriority = 0.35f;
	}

	// Only prioritize Food if an actual Food upkeep/consumption dependency is active.
	const float FoodPriority = Snapshot.bFoodHasActiveDependency ? 0.55f : 0.0f;

	Plan.ResourcePriorities[ResourceTypeToIndex(EIFResourceType::Wood)] = WoodPriority;
	Plan.ResourcePriorities[ResourceTypeToIndex(EIFResourceType::Stone)] = StonePriority;
	Plan.ResourcePriorities[ResourceTypeToIndex(EIFResourceType::Gold)] = GoldPriority;
	Plan.ResourcePriorities[ResourceTypeToIndex(EIFResourceType::Food)] = FoodPriority;

	// 2. Pull back any workers currently assigned to unsafe nodes or routes.
	for (AIFWorker* const UnsafeWorker : Snapshot.UnsafeAssignedWorkers)
	{
		if (IsValid(UnsafeWorker))
		{
			Plan.WorkersToRetreat.Add(UnsafeWorker);
		}
	}

	// 3. Score every safe, reachable candidate node opportunity (not nearest-node).
	TArray<FIFCommanderNodeOpportunity> ScoredNodes = Snapshot.NodeOpportunities;
	int32 UsefulSafeFreeSlots = 0;

	for (FIFCommanderNodeOpportunity& Opp : ScoredNodes)
	{
		if (!Opp.Node.IsValid() || Opp.bUnsafe || !Opp.bReachable || Opp.FreeSlots <= 0)
		{
			Opp.Score = -1.f;
			continue;
		}

		if (Opp.TravelDistCm > Config.MaxReasonableGatherDistCm && !Opp.bInFriendlyTerritory)
		{
			Opp.Score = -1.f;
			continue;
		}

		const int32 ResIdx = ResourceTypeToIndex(Opp.ResourceType);
		const float BasePriority = Plan.ResourcePriorities[ResIdx];
		if (BasePriority <= 0.10f)
		{
			Opp.Score = -1.f;
			continue;
		}

		const float YieldFactor = FMath::Clamp(static_cast<float>(Opp.EffectiveYield) / 10.f, 0.5f, 2.0f);
		const float QuantityBonus = Opp.bIsStructureNode
			? 0.20f
			: FMath::Clamp(static_cast<float>(Opp.RemainingAmount) / 200.f, 0.05f, 0.25f);
		const float TerritoryBonus = Opp.bInFriendlyTerritory ? 0.15f : (Opp.bInNeutralTerritory ? 0.0f : -0.05f);
		const float TravelPenalty = FMath::Clamp(Opp.TravelDistCm / 5000.f, 0.f, 0.45f);
		const float CrowdPenalty = static_cast<float>(Opp.AssignedWorkers) * 0.08f;

		Opp.Score = (BasePriority * YieldFactor) + QuantityBonus + TerritoryBonus - TravelPenalty - CrowdPenalty;
		if (Opp.Score > 0.15f)
		{
			UsefulSafeFreeSlots += Opp.FreeSlots;
		}
	}

	// 4. Allocate idle workers to the highest-scoring safe opportunities while balancing across needed resources.
	int32 SimulatedAssignedByType[4];
	for (int32 i = 0; i < 4; ++i)
	{
		SimulatedAssignedByType[i] = Snapshot.AssignedCountByType[i];
	}

	for (AIFWorker* const IdleWorker : Snapshot.IdleWorkers)
	{
		if (!IsValid(IdleWorker))
		{
			continue;
		}

		int32 BestIdx = INDEX_NONE;
		float BestEffectiveScore = 0.15f;

		for (int32 NodeIdx = 0; NodeIdx < ScoredNodes.Num(); ++NodeIdx)
		{
			const FIFCommanderNodeOpportunity& Opp = ScoredNodes[NodeIdx];
			if (Opp.Score <= 0.15f || Opp.FreeSlots <= 0)
			{
				continue;
			}

			const int32 ResIdx = ResourceTypeToIndex(Opp.ResourceType);
			// Diminishing return penalty so workers spread across needed resources instead of stacking on one type.
			const float AllocationSpreadPenalty = static_cast<float>(SimulatedAssignedByType[ResIdx]) * 0.14f;
			const float EffectiveScore = Opp.Score - AllocationSpreadPenalty;
			if (EffectiveScore > BestEffectiveScore)
			{
				BestEffectiveScore = EffectiveScore;
				BestIdx = NodeIdx;
			}
		}

		if (BestIdx != INDEX_NONE)
		{
			FIFCommanderNodeOpportunity& Chosen = ScoredNodes[BestIdx];
			FIFCommanderWorkerAssignmentOrder Order;
			Order.Worker = IdleWorker;
			Order.TargetNode = Chosen.Node;
			Plan.WorkerAssignments.Add(Order);

			--Chosen.FreeSlots;
			++Chosen.AssignedWorkers;
			++SimulatedAssignedByType[ResourceTypeToIndex(Chosen.ResourceType)];
		}
	}

	// 5. Building Decisions:
	// 5a. Barracks is the prerequisite for military recruitment. Build one when Commander has none and can afford it.
	if (!Snapshot.bUnderMilitaryEmergency
		&& bNeedsBarracks
		&& Snapshot.PrimaryKeepTerritory.IsValid()
		&& Snapshot.Balances.Wood >= Snapshot.BarracksCost.Wood
		&& Snapshot.Balances.Stone >= Snapshot.BarracksCost.Stone
		&& Snapshot.Balances.Gold >= Snapshot.BarracksCost.Gold)
	{
		Plan.bShouldBuildBarracks = true;
	}

	// 5b. GoldMine provides ongoing Gold income; reserve Wood for Barracks first if Barracks is still needed.
	const int32 WoodReservedForBarracks = (bNeedsBarracks && !Plan.bShouldBuildBarracks)
		? Snapshot.BarracksCost.Wood
		: (Plan.bShouldBuildBarracks ? Snapshot.BarracksCost.Wood : 0);
	const int32 WoodAvailableForGoldMine = Snapshot.Balances.Wood - WoodReservedForBarracks;

	if (!Snapshot.bUnderMilitaryEmergency
		&& Snapshot.FriendlyGoldMineCount < 1
		&& Snapshot.AliveFriendlyWorkers.Num() >= 2
		&& WoodAvailableForGoldMine >= (Snapshot.GoldMineCost.Wood + Config.WoodReserveForGoldMine)
		&& Snapshot.PrimaryKeepTerritory.IsValid())
	{
		Plan.bShouldBuildGoldMine = true;
	}

	// 6. Recruitment Decisions (shared recruitment subsystem; Keep -> Worker, Barracks -> CombatUnit).
	const int32 TotalCombatUnits = Snapshot.AliveFriendlyUnits + Snapshot.QueuedCombatUnits;
	const int32 TotalWorkers = Snapshot.AliveFriendlyWorkers.Num() + Snapshot.QueuedWorkers;
	const bool bHasValidBarracks = Snapshot.FriendlyBarracksCount > 0 && Snapshot.PrimaryBarracks.IsValid();
	const bool bNeedCombatUnitsUrgently = Snapshot.bUnderMilitaryEmergency
		|| TotalCombatUnits < FMath::Max(6, Snapshot.AliveEnemyCombatants);

	if (bHasValidBarracks
		&& TotalCombatUnits < Config.TargetCombatUnitCount
		&& Snapshot.QueuedCombatUnits < 2
		&& Snapshot.Balances.Gold >= Snapshot.CombatUnitRecruitGoldCost)
	{
		Plan.bShouldRecruitCombatUnit = true;
	}

	const int32 RemainingGoldAfterCombatUnit = Snapshot.Balances.Gold
		- (Plan.bShouldRecruitCombatUnit ? Snapshot.CombatUnitRecruitGoldCost : 0);

	// Only recruit additional workers when useful safe work exists and military emergencies don't require all Gold.
	if ((!bNeedCombatUnitsUrgently || !bHasValidBarracks)
		&& TotalWorkers < Config.TargetWorkerCount
		&& Snapshot.QueuedWorkers < 1
		&& UsefulSafeFreeSlots > Snapshot.IdleWorkers.Num()
		&& RemainingGoldAfterCombatUnit >= Snapshot.WorkerRecruitGoldCost)
	{
		Plan.bShouldRecruitWorker = true;
	}

	// 7. Expansion coupling: boost CaptureTerritory when accessing valuable neutral resources justifies military risk.
	const bool bLocalResourcesScarce = (Snapshot.SafeFriendlyWoodRemaining < 80 || Snapshot.SafeFriendlyStoneRemaining < 80);
	const bool bRichNeutralResources = (Snapshot.SafeNeutralWoodRemaining + Snapshot.SafeNeutralStoneRemaining) >= 120;
	const bool bMilitaryStrongEnough = Snapshot.AliveFriendlyUnits >= 3
		&& (Snapshot.AliveEnemyCombatants == 0
			|| static_cast<float>(Snapshot.AliveFriendlyUnits) >= static_cast<float>(Snapshot.AliveEnemyCombatants) * 0.70f);

	if (!Snapshot.bUnderMilitaryEmergency
		&& bMilitaryStrongEnough
		&& Snapshot.bNeutralAreaHasSafeResources
		&& (bLocalResourcesScarce || bRichNeutralResources))
	{
		Plan.EconomicExpansionBonus = bLocalResourcesScarce ? 0.18f : 0.10f;
	}

	return Plan;
}
