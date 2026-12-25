#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "GenericTeamAgentInterface.h"

class AActor;
class AIFCommanderCharacter;
class AIFStructure;
class AIFTerritory;
class UWorld;

struct IRONFIELD_API FIFCommanderTerritoryInfo
{
	TWeakObjectPtr<AIFTerritory> Territory;
	FVector Location = FVector::ZeroVector;
	FVector FlagLocation = FVector::ZeroVector;
	FVector2D HalfExtent = FVector2D(1500.f, 1500.f);
	uint8 OwnerTeamId = 255;
	bool bHasActiveKeep = false;
	bool bContested = false;
	bool bHasFriendlyPresence = false;
	bool bHasUnoccupiedBonusZone = false;
	int32 NeutralGarrisonStrength = 0;
	int32 EnemyDefenderCount = 0;
	float DistToHomeCm = 0.f;
};

/**
 * Read-only board state snapshot consumed by FIFCommanderUtilityBrain,
 * FIFCommanderEconomyPlanner, and AIFCommanderAIController.
 */
struct IRONFIELD_API FIFCommanderSnapshot
{
	double WorldTimeSeconds = 0.0;
	double MatchElapsedSeconds = 0.0;
	FGenericTeamId TeamId = FGenericTeamId::NoTeam;

	// Economy (all 3 resources)
	int32 Supplies = 0;
	int32 Power = 0;
	int32 Food = 0;
	int32 NetSuppliesPerCycle = 0;
	int32 NetPowerPerCycle = 0;
	int32 NetFoodPerCycle = 0;
	int32 UnitFoodUpkeepPerCycle = 3;
	bool bIsTeamStarving = false;

	FIFResourceBundle GetBalances() const
	{
		FIFResourceBundle Bundle;
		Bundle.Supplies = Supplies;
		Bundle.Power = Power;
		Bundle.Food = Food;
		return Bundle;
	}

	// Friendly structure counts (includes UnderConstruction for build goals unless marked Active)
	int32 KeepCount = 0;
	int32 ActiveKeepCount = 0;
	int32 BarracksCount = 0;
	int32 ActiveBarracksCount = 0;
	int32 FarmCount = 0;
	int32 SupplyBayCount = 0;
	int32 PowerExtractorCount = 0;
	int32 GuardTowerCount = 0;
	int32 GateCount = 0;
	int32 WallCount = 0;
	int32 WallStairsCount = 0;
	int32 DefenseStructureCount = 0;
	int32 UnderConstructionCount = 0;

	// Active & pending field siege engines
	int32 ActiveRamCount = 0;
	int32 ActiveSiegeTowerCount = 0;
	int32 PendingRamBuildCount = 0;
	int32 PendingSiegeTowerBuildCount = 0;

	// Living & queued forces
	int32 FriendlyCombatUnits = 0;
	int32 FriendlyMeleeUnits = 0;
	int32 FriendlyBruteUnits = 0;
	int32 FriendlyMarksmanUnits = 0;
	int32 FriendlySiegeUnits = 0;
	int32 FriendlyWorkerUnits = 0;
	int32 FriendlyWorkerCount = 0;

	int32 QueuedCombatUnits = 0;
	int32 QueuedMeleeUnits = 0;
	int32 QueuedBruteUnits = 0;
	int32 QueuedMarksmanUnits = 0;
	int32 QueuedSiegeUnits = 0;
	int32 QueuedWorkerCount = 0;

	int32 EnemyCombatUnits = 0;

	// Territories
	TArray<FIFCommanderTerritoryInfo> OwnedTerritories;
	TArray<FIFCommanderTerritoryInfo> NeutralTerritories;
	TWeakObjectPtr<AIFTerritory> HomeTerritory;
	TWeakObjectPtr<AIFStructure> PrimaryKeep;
	FVector HomeBaseLocation = FVector::ZeroVector;
	bool bAnyOwnedTerritoryContested = false;
	bool bHasCapturedTerritoryNeedingKeep = false;
	int32 UnoccupiedOwnedBonusZoneCount = 0;

	// Nearest enemy base
	bool bHasEnemyBase = false;
	FVector NearestEnemyBaseLocation = FVector::ZeroVector;
	TWeakObjectPtr<AIFTerritory> NearestEnemyTerritory;
	TWeakObjectPtr<AIFStructure> NearestEnemyKeep;
	bool bNearestEnemyBaseWalled = false;
	int32 NearestEnemyDefenseCount = 0;
	float NearestEnemyBaseDistCm = 0.f;

	// Local threat heat around owned territories / Keep
	float LocalThreatHeat = 0.f;
	int32 LocalAttackerCount = 0;
	int32 LocalDefenderCount = 0;
	FVector PrimaryThreatLocation = FVector::ZeroVector;
	TWeakObjectPtr<AActor> PrimaryThreatActor;
	float FriendlyKeepHealthPercent = 1.f;
	float LowestCriticalStructureHealthPercent = 1.f;
	float RecentCriticalDamageRatio = 0.f;

	// Commander Hero state
	bool bHeroAlive = false;
	float HeroHealthPercent = 1.f;
	FVector HeroLocation = FVector::ZeroVector;
};

/**
 * Builds a read-only FIFCommanderSnapshot from world subsystems and AIFGameState.
 */
class IRONFIELD_API FIFCommanderSnapshotBuilder
{
public:
	static void BuildSnapshot(
		const UWorld* World,
		FGenericTeamId TeamId,
		const AIFCommanderCharacter* Hero,
		double MatchStartTimeSeconds,
		float RecentCriticalDamageRatio,
		FIFCommanderSnapshot& OutSnapshot);
};
