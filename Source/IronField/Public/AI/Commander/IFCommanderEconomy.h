#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"

class AIFBaseCharacter;
class AIFStructure;
class AIFTerritory;
class AIFWorker;
class UIFGatherNodeComponent;

struct FIFCommanderNodeOpportunity
{
	TWeakObjectPtr<UIFGatherNodeComponent> Node;
	EIFResourceType ResourceType = EIFResourceType::Wood;
	FVector Location = FVector::ZeroVector;
	int32 RemainingAmount = 0;
	int32 EffectiveYield = 10;
	int32 FreeSlots = 0;
	int32 AssignedWorkers = 0;
	float TravelDistCm = 0.f;
	bool bIsStructureNode = false;
	bool bInFriendlyTerritory = false;
	bool bInNeutralTerritory = false;
	bool bReachable = false;
	bool bUnsafe = false;
	float Score = -1.f;
};

struct FIFCommanderEconomyConfig
{
	int32 TargetWorkerCount = 5;
	int32 TargetCombatUnitCount = 8;
	int32 WoodLowThreshold = 80;
	int32 WoodAbundantThreshold = 180;
	int32 StoneLowThreshold = 80;
	int32 StoneAbundantThreshold = 180;
	int32 GoldLowThreshold = 150;
	int32 GoldAbundantThreshold = 340;
	int32 WoodReserveForGoldMine = 20;
	float WorkerDangerRadiusCm = 1100.f;
	float WorkerSafetyHysteresisCm = 250.f;
	float MaxReasonableGatherDistCm = 4500.f;
};

struct FIFCommanderEconomySnapshot
{
	FIFResourceBundle Balances;
	int32 AliveFriendlyUnits = 0;
	int32 AliveEnemyCombatants = 0;
	bool bUnderMilitaryEmergency = false;
	bool bHasStandingKeep = false;

	TWeakObjectPtr<AIFTerritory> PrimaryKeepTerritory;
	TWeakObjectPtr<AIFStructure> PrimaryKeep;
	FVector KeepLocation = FVector::ZeroVector;
	FVector KeepRallyPoint = FVector::ZeroVector;

	TArray<AIFWorker*> AliveFriendlyWorkers;
	TArray<AIFWorker*> IdleWorkers;
	TArray<AIFWorker*> UnsafeAssignedWorkers;
	int32 AssignedCountByType[4] = { 0, 0, 0, 0 };

	int32 FriendlyGoldMineCount = 0;
	int32 FriendlyFarmCount = 0;
	int32 FriendlyBarracksCount = 0;
	TWeakObjectPtr<AIFStructure> PrimaryBarracks;
	FIFResourceBundle GoldMineCost;
	FIFResourceBundle BarracksCost;
	int32 GoldMineWoodCost = 50;
	bool bFoodHasActiveDependency = false;

	int32 QueuedWorkers = 0;
	int32 QueuedCombatUnits = 0;
	int32 WorkerRecruitGoldCost = 50;
	int32 CombatUnitRecruitGoldCost = 75;

	int32 SafeFriendlyWoodRemaining = 0;
	int32 SafeFriendlyStoneRemaining = 0;
	int32 SafeNeutralWoodRemaining = 0;
	int32 SafeNeutralStoneRemaining = 0;
	bool bNeutralAreaHasSafeResources = false;

	TArray<FIFCommanderNodeOpportunity> NodeOpportunities;
};

struct FIFCommanderWorkerAssignmentOrder
{
	TWeakObjectPtr<AIFWorker> Worker;
	TWeakObjectPtr<UIFGatherNodeComponent> TargetNode;
};

struct FIFCommanderEconomyPlan
{
	float ResourcePriorities[4] = { 0.f, 0.f, 0.f, 0.f };
	TArray<FIFCommanderWorkerAssignmentOrder> WorkerAssignments;
	TArray<TWeakObjectPtr<AIFWorker>> WorkersToRetreat;
	bool bShouldBuildBarracks = false;
	bool bShouldBuildGoldMine = false;
	bool bShouldRecruitCombatUnit = false;
	bool bShouldRecruitWorker = false;
	float EconomicExpansionBonus = 0.f;
};

class IRONFIELD_API FIFCommanderEconomyEvaluator
{
public:
	static int32 ResourceTypeToIndex(EIFResourceType Type);
	static const TCHAR* ResourceTypeToString(EIFResourceType Type);

	static FIFCommanderEconomyPlan Evaluate(
		const FIFCommanderEconomySnapshot& Snapshot,
		const FIFCommanderEconomyConfig& Config);
};
