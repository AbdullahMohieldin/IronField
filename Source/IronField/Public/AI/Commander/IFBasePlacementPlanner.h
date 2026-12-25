#pragma once

#include "CoreMinimal.h"
#include "AI/Commander/IFCommanderSnapshot.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"

class AIFStructure;
class AIFTerritory;
class UIFStructureDataAsset;
class UWorld;

/**
 * Parametric, template-free base placement planner for Commander AI.
 * Places BonusZone economy pads first, then deterministic polar-ring sites inside TerritoryHalfExtent
 * (rear arc for economy/Keep, front flanks for Barracks/Siege), and an enemy-facing front arc
 * (0.78 * TerritoryHalfExtent) for Gate + flanking GuardTowers/Walls + inner WallStairs.
 * Uses FIFBuildingSnapSolver and FIFStructurePlacementService::TryPlaceStructureForTeam, with
 * 10s per-structure backoff on non-resource placement failures.
 */
class IRONFIELD_API FIFBasePlacementPlanner
{
public:
	static constexpr double PlacementFailureBackoffSeconds = 10.0;

	static void GatherPreloadAssetPaths(const UWorld* World, TArray<FSoftObjectPath>& OutAssetPaths);
	static UIFStructureDataAsset* ResolveStructureData(const UWorld* World, EIFStructureType StructureType);
	static const TCHAR* StructureTypeToLabel(EIFStructureType StructureType);

	void Reset();
	bool IsOnBackoff(EIFStructureType StructureType, double NowSeconds) const;
	void SetBackoff(EIFStructureType StructureType, double NowSeconds, double DurationSeconds = PlacementFailureBackoffSeconds);

	AIFStructure* TryPlaceStructure(
		UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		EIFStructureType StructureType,
		EIFPlacementInvalidReason& OutInvalidReason,
		AIFTerritory* PreferredTerritory = nullptr);

private:
	struct FCandidatePose
	{
		FVector Location = FVector::ZeroVector;
		float YawDegrees = 0.f;
	};

	AIFStructure* TryValidateAndPlaceCandidates(
		UWorld* World,
		FGenericTeamId TeamId,
		UIFStructureDataAsset* StructureData,
		TConstArrayView<FCandidatePose> Candidates,
		const FVector& WorkerReachFallbackOrigin,
		EIFPlacementInvalidReason& OutInvalidReason);

	void BuildBonusZoneCandidates(
		const UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		EIFStructureType StructureType,
		TArray<FCandidatePose>& OutCandidates) const;

	void BuildPolarRingCandidates(
		const AIFTerritory* Territory,
		const FVector& ForwardDir,
		EIFStructureType StructureType,
		TArray<FCandidatePose>& OutCandidates) const;

	void BuildPerimeterArcCandidates(
		const UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const AIFTerritory* Territory,
		const FVector& ForwardDir,
		EIFStructureType StructureType,
		TArray<FCandidatePose>& OutCandidates) const;

	static FVector ResolveEnemyFacingDir(const AIFTerritory* Territory, const FIFCommanderSnapshot& Snapshot);
	static bool TraceGroundSurface(
		const UWorld* World,
		const FVector& QueryXY,
		FVector& OutGroundLoc,
		FVector& OutGroundNormal,
		const AActor*& OutGroundActor,
		const UPrimitiveComponent*& OutGroundComponent);

	TMap<EIFStructureType, double> StructureBackoffUntilSeconds;
	FIFSnapSolverScratch SnapScratch;
};
