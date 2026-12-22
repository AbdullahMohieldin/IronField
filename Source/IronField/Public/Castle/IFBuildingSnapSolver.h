#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/OverlapResult.h"
#include "GenericTeamAgentInterface.h"

class AActor;
class AIFPlacementGhost;
class AIFStructure;
class AIFTerritory;
class UIFStructureDataAsset;
class UPrimitiveComponent;
class UWorld;

struct IRONFIELD_API FIFSnapSolverScratch
{
	TArray<const AIFStructure*> AllAliveStructures;
	TArray<const AIFStructure*> FriendlyStructures;
	TArray<FIFWorldCollisionBox> CandidateBoxes;
	TArray<FIFWorldCollisionBox> ExistingBoxes;
	TArray<FIFWorldCollisionBox> OtherBoxes;
	TArray<FIFWorldConnector> TargetConnectors;
	TArray<FOverlapResult> OverlapResults;
};

struct IRONFIELD_API FIFSnapQuery
{
	const UWorld* World = nullptr;
	const UIFStructureDataAsset* Data = nullptr;
	FVector CursorGroundLocation = FVector::ZeroVector;
	int32 FreeYawIndex = 0;
	int32 ConnectorFlipIndex = 0;
	float SnapRadiusCm = 130.f;
	float BonusPadSnapRadiusCm = 110.f;
	FGenericTeamId BuilderTeamId = FGenericTeamId::NoTeam;
	const AIFStructure* PreviousSnapHost = nullptr;
	const AIFStructure* IgnoredStructure = nullptr;
	bool bIsRelocating = false;
};

struct IRONFIELD_API FIFPlacementValidationContext
{
	const UWorld* World = nullptr;
	const UIFStructureDataAsset* Data = nullptr;
	const FIFSnapResult* Candidate = nullptr;
	const AActor* PlayerPawn = nullptr;
	const AActor* GroundActor = nullptr;
	const UPrimitiveComponent* GroundComponent = nullptr;
	FVector GroundNormal = FVector::UpVector;
	float MaxPlacementSlopeDegrees = 25.f;
	float MinimumTowerSpacingCm = 1100.f;
	FGenericTeamId BuilderTeamId = FGenericTeamId::NoTeam;
	bool bRequireHeroInTerritory = false;
	const AIFStructure* RelocatingStructure = nullptr;
	const AIFPlacementGhost* PlacementGhost = nullptr;
};

/**
 * Stateless placement, snapping, and 3D OBB validation solver for IronField castle structures.
 */
class IRONFIELD_API FIFBuildingSnapSolver
{
public:
	static void GatherAliveStructures(
		const UWorld* World,
		FGenericTeamId BuilderTeamId,
		const AIFStructure* IgnoredStructure,
		TArray<const AIFStructure*>& OutAllAlive,
		TArray<const AIFStructure*>& OutFriendly);

	static FIFSnapResult SolvePlacementTransform(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapSolverScratch& Scratch);

	static bool ValidatePlacement(
		const FIFPlacementValidationContext& Context,
		TArrayView<const AIFStructure* const> AllAliveStructures,
		FIFSnapSolverScratch& Scratch,
		AIFTerritory*& OutTerritory,
		EIFPlacementInvalidReason& OutReason);

	static bool DoFootprintsOverlap2D(
		const UIFStructureDataAsset* DataA,
		const FVector& LocA,
		float YawA,
		const UIFStructureDataAsset* DataB,
		const FVector& LocB,
		float YawB,
		float MarginCm = 25.f);
};
