#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"

class UBoxComponent;
class UIFStructureDataAsset;

/**
 * Pure geometry helpers for structure world-space bounds, modular connectors, and combat approach projection.
 */
namespace IFStructureBounds
{
	IRONFIELD_API void ComputeWorldCollisionBoxes(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldCollisionBox>& OutBoxes);

	IRONFIELD_API void ComputeWorldConnectors(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldConnector>& OutWorldConnectors);

	IRONFIELD_API FVector ProjectOntoBox3D(const UBoxComponent* Box, const FVector& FromLocation);

	IRONFIELD_API FVector FindClosestSurfacePoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UBoxComponent* FallbackBox,
		const FVector& ActorLocation,
		const FVector& FromLocation);

	IRONFIELD_API FVector ComputeSpreadCombatApproachPoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UBoxComponent* FallbackBox,
		const FVector& ActorLocation,
		const FVector& FootprintExtent,
		const FVector& FromLocation,
		float CapsuleRadius,
		float LateralOffset);
}
