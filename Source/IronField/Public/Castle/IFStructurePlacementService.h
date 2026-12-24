#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "GenericTeamAgentInterface.h"

class AActor;
class AIFPlacementGhost;
class AIFStructure;
class AIFTerritory;
class UIFStructureDataAsset;
class UPrimitiveComponent;
class UWorld;

struct IRONFIELD_API FIFStructurePlacementRequest
{
	UWorld* World = nullptr;
	FGenericTeamId TeamId = FGenericTeamId::NoTeam;
	UIFStructureDataAsset* StructureData = nullptr;
	FVector Location = FVector::ZeroVector;
	float YawDegrees = 0.f;
	AIFStructure* HostStructure = nullptr;
	const FIFSnapResult* PreSolvedSnap = nullptr;
	const AActor* GroundActor = nullptr;
	const UPrimitiveComponent* GroundComponent = nullptr;
	FVector GroundNormal = FVector::UpVector;
	const AIFPlacementGhost* PlacementGhost = nullptr;
	AActor* PlayerPawn = nullptr;
	float MaxPlacementSlopeDegrees = 25.f;
	bool bSkipValidation = false;
	AIFTerritory* PreValidatedTerritory = nullptr;
};

/**
 * Shared team-agnostic structure placement helper called by both player building and AI builders
 * with zero controller dependencies. Validates territory ownership, footprint overlap,
 * and UIFEconomySubsystem affordability before spending resources and spawning the AIFStructure.
 */
class IRONFIELD_API FIFStructurePlacementService
{
public:
	static AIFStructure* TryPlaceStructureForTeam(
		const FIFStructurePlacementRequest& Request,
		EIFPlacementInvalidReason& OutInvalidReason);

	static void NudgeFriendlyPawnsOutOfFootprint(
		UWorld* World,
		FGenericTeamId TeamId,
		const UIFStructureDataAsset* StructureData,
		const FVector& Location,
		float YawDegrees,
		AActor* PlayerPawn = nullptr);
};
