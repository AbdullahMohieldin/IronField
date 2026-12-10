#pragma once

#include "CoreMinimal.h"
#include "AI/Commander/IFFortressTemplateDataAsset.h"
#include "GameFramework/Actor.h"
#include "IFFortressTemplateAuthorActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFortressAuthorPreviewPiece
{
	GENERATED_BODY()

	/** Spawned preview component name linking this metadata entry to its Viewport mesh. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	FName ComponentName = NAME_None;

	/** Structure type baked into the template when capturing this preview component. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	EIFStructureType StructureType = EIFStructureType::WallSegment;

	/** Build order tier (1 = Gate & covering towers, 2 = front curtain, 3 = flanks, 4 = rear). */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring", meta = (ClampMin = "1", ClampMax = "10"))
	int32 BuildPriority = 2;

	/** Defensive quadrant sector used for threat-reactive build prioritization. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	EIFBaseSector Sector = EIFBaseSector::Front;

	/** When true, baking preserves the manual Sector value instead of auto-classifying by coordinates. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	bool bOverrideSector = false;

	/** Footprint reservation radius kept clear by standalone Barracks/Economy placement scoring (cm). */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "IronField|Fortress|Authoring", meta = (ClampMin = "0.0", DisplayName = "Reserved Radius (cm)"))
	float ReservedRadiusCm = 180.f;
};

/**
 * Editor-only authoring & visual inspection prefab actor for UIFFortressTemplateDataAsset.
 * Anchored at Territory Center with canonical +X forward facing; lets designers move, rotate,
 * inspect seams and territory bounds in the UE Viewport, and bake back to the DataAsset.
 */
UCLASS(Blueprintable)
class IRONFIELD_API AIFFortressTemplateAuthorActor : public AActor
{
	GENERATED_BODY()

public:
	AIFFortressTemplateAuthorActor();

	virtual bool IsEditorOnly() const override { return true; }

#if WITH_EDITOR
	/** Spawns visual static-mesh previews for all pieces in TargetTemplate plus territory/flag/keep bounds guides. */
	UFUNCTION(CallInEditor, Category = "IronField|Fortress|Authoring")
	void LoadTemplateToViewport();

	/** Captures current preview component transforms back into TargetTemplate, preserving priorities & manual sector overrides, then validates seams. */
	UFUNCTION(CallInEditor, Category = "IronField|Fortress|Authoring")
	void BakeViewportToTemplateAsset();

	/** Removes spawned preview meshes and guide shapes from this authoring actor. */
	UFUNCTION(CallInEditor, Category = "IronField|Fortress|Authoring")
	void ClearPreviewMeshes();
#endif

	/** Fortress template DataAsset loaded into the Viewport and updated when baking. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	TObjectPtr<UIFFortressTemplateDataAsset> TargetTemplate;

	/** When true, displays the wireframe territory perimeter and Keep clear-zone guide boxes in the Viewport. */
	UPROPERTY(EditAnywhere, Category = "IronField|Fortress|Authoring")
	bool bShowTerritoryGuides = true;

	/** Per-piece metadata keyed by spawned preview component name so nudging meshes in the Viewport preserves type, priority, and sector. */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "IronField|Fortress|Authoring")
	TArray<FIFFortressAuthorPreviewPiece> PreviewMetadata;

private:
	UPROPERTY(VisibleAnywhere, Category = "IronField|Fortress|Authoring")
	TObjectPtr<USceneComponent> AuthorRoot;

	UPROPERTY(VisibleAnywhere, Transient, Category = "IronField|Fortress|Authoring")
	TObjectPtr<UBoxComponent> TerritoryBoundsGuide;

	UPROPERTY(VisibleAnywhere, Transient, Category = "IronField|Fortress|Authoring")
	TObjectPtr<UBoxComponent> KeepClearZoneGuide;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SpawnedPreviewMeshes;
};
