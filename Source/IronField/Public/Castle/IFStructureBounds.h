#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"

class UBoxComponent;
class UDecalComponent;
class UIFStructureDataAsset;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Spatial and visual layout extracted from a structure Blueprint's authored components
 * (FootprintBox_* boxes, UIFSnapConnectorComponent arrows, and StructureMesh).
 */
struct IRONFIELD_API FIFStructureBlueprintLayout
{
	TArray<FIFCollisionBox> LocalCollisionBoxes;
	TArray<FIFModularConnector> LocalConnectors;
	FVector FootprintExtent = FVector(150.f, 150.f, 150.f);
	TWeakObjectPtr<UStaticMesh> PrimaryMesh;
	FTransform PrimaryMeshRelativeTransform = FTransform::Identity;
};

/**
 * Pure geometry helpers for structure world-space bounds, modular connectors, and combat approach projection.
 * Reads spatial truth directly from Blueprint-authored components with editor-safe cache invalidation.
 */
namespace IFStructureBounds
{
	IRONFIELD_API const FIFStructureBlueprintLayout& GetBlueprintLayout(const UIFStructureDataAsset* Data);
	IRONFIELD_API const FIFStructureBlueprintLayout& GetBlueprintLayoutForClass(const UClass* StructureClass);
	IRONFIELD_API void InvalidateBlueprintLayoutCache();

	IRONFIELD_API FVector GetFootprintExtent(const UIFStructureDataAsset* Data);
	IRONFIELD_API UStaticMesh* GetPrimaryMesh(const UIFStructureDataAsset* Data, FTransform* OutRelativeTransform = nullptr);
	IRONFIELD_API int32 GetConnectorCount(const UIFStructureDataAsset* Data);
	IRONFIELD_API bool HasSnapConnectors(const UIFStructureDataAsset* Data);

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
		const FVector& ActorLocation,
		const FVector& FromLocation);

	IRONFIELD_API FVector ComputeSpreadCombatApproachPoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const FVector& ActorLocation,
		const FVector& FootprintExtent,
		const FVector& FromLocation,
		float CapsuleRadius,
		float LateralOffset);

	IRONFIELD_API void ComputeLocalFootprintBoundsXY(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UStaticMeshComponent* StructureMesh,
		const FVector& FallbackExtent,
		FVector2D& OutMinXY,
		FVector2D& OutMaxXY);

	IRONFIELD_API void ApplyRangeRingDecalVisual(
		UObject* Outer,
		UDecalComponent* DecalComp,
		float RangeRadiusCm,
		UMaterialInterface* SourceMat,
		TObjectPtr<UMaterialInstanceDynamic>& InOutMID,
		TWeakObjectPtr<UMaterialInterface>& InOutLastSourceMat);
}
