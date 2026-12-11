#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "GenericTeamAgentInterface.h"

class AActor;
class AIFPlacementGhost;
class AIFStructure;
class UIFStructureDataAsset;
class UWorld;

/**
 * Shared team-agnostic structure placement helper called by both player building and AI builders
 * with zero controller dependencies. Validates territory ownership, footprint overlap,
 * and UIFEconomySubsystem affordability before spending resources and spawning the AIFStructure.
 */
class IRONFIELD_API FIFStructurePlacementService
{
public:
	static AIFStructure* TryPlaceStructureForTeam(
		UWorld* World,
		FGenericTeamId TeamId,
		UIFStructureDataAsset* StructureData,
		const FVector& Location,
		float YawDegrees,
		EIFPlacementInvalidReason& OutInvalidReason,
		AIFStructure* HostStructure = nullptr,
		const FIFSnapResult* PreSolvedSnap = nullptr,
		const AActor* GroundActor = nullptr,
		const FVector& GroundNormal = FVector::UpVector,
		const AIFPlacementGhost* PlacementGhost = nullptr,
		AActor* PlayerPawn = nullptr,
		bool bRequireHeroInTerritory = false,
		float MaxPlacementSlopeDegrees = 25.f);

	static void NudgeFriendlyPawnsOutOfFootprint(
		UWorld* World,
		FGenericTeamId TeamId,
		const UIFStructureDataAsset* StructureData,
		const FVector& Location,
		float YawDegrees,
		AActor* PlayerPawn = nullptr);
};
