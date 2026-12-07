#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "IFStructureDataAsset.generated.h"

class AIFStructure;
class UStaticMesh;

/**
 * Data-driven definition for a buildable or level-placed castle structure.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFStructureDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	EIFStructureType StructureType = EIFStructureType::WallSegment;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Production")
	EIFProductionCapability ProductionCapability = EIFProductionCapability::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|UI")
	FText RoleTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	TSoftClassPtr<AIFStructure> StructureClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Stats", meta = (ClampMin = "1.0"))
	float MaxHealth = 400.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Economy", meta = (ClampMin = "0"))
	int32 WoodCost = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Economy", meta = (ClampMin = "0"))
	int32 StoneCost = 0;

	// Fallback half-extents (cm) for selection ring sizing and native-only spawns without Blueprint boxes.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	FVector FootprintExtent = FVector(150.f, 150.f, 150.f);

	// World-space Z height of the overhead vital bar above the actor origin.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|UI", meta = (ClampMin = "50.0"))
	float OverheadBarZOffset = 340.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	bool bContinuousPlacement = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	EIFPlacementRule PlacementRule = EIFPlacementRule::FreeOrEndSnap;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	EIFSnappedRotationMode SnappedRotationMode = EIFSnappedRotationMode::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	bool bIsStairMount = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	bool bCanHostWallEndpointJunction = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	bool bSupportsGateDoor = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement", meta = (ClampMin = "1.0"))
	float AttachmentDepthHalfExtent = 62.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement", meta = (ClampMin = "0.0"))
	float StairParallelLandingShift = 52.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	TArray<FIFCollisionBox> CollisionBoxes;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	TArray<FIFModularConnector> Connectors;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	TArray<FIFLateralMountSurface> MountSurfaces;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	TSoftObjectPtr<UStaticMesh> PreviewMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	FTransform PreviewMeshRelativeTransform = FTransform::Identity;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	bool bMirrorPreviewMeshX = false;
};
