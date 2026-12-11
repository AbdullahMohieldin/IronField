#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "AI/Commander/IFCommanderPersonalityDataAsset.h"
#include "IFFortressTemplateDataAsset.generated.h"

class UIFStructureDataAsset;
class UIFCommanderBuildCatalog;

UENUM(BlueprintType)
enum class EIFBaseSector : uint8
{
	Core,
	Front,
	LeftFlank,
	RightFlank,
	Rear
};

UENUM(BlueprintType)
enum class EIFTemplateTerritoryRole : uint8
{
	Home,
	Midfield,
	Any
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFortressTemplatePiece
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	EIFStructureType StructureType = EIFStructureType::WallSegment;

	/** Position relative to Territory Center in canonical +X (front/toward center) local space (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	FVector RelativeLocationCm = FVector::ZeroVector;

	/** Yaw offset relative to the canonical +X template forward direction (degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	float RelativeYawDegrees = 0.f;

	/** Build priority tier (1 = Gate & covering towers, 2 = front curtain, 3 = flanks, 4 = rear enclosure). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress", meta = (ClampMin = "1", ClampMax = "10"))
	int32 BuildPriority = 2;

	/** Defensive sector tag used for threat-reactive build ordering. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	EIFBaseSector Sector = EIFBaseSector::Front;

	/** When true, baking in AIFFortressTemplateAuthorActor preserves manual Sector instead of auto-classifying by quadrant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	bool bOverrideSector = false;

	/** Footprint reservation radius (cm) respected by standalone Barracks/Keep/Economy spatial scoring. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress", meta = (ClampMin = "0.0"))
	float ReservedRadiusCm = 180.f;
};

/**
 * Reusable visual fortress blueprint/template anchored at Territory Center in canonical +X forward space.
 * Authored visually in the UE viewport via AIFFortressTemplateAuthorActor or edited directly as a DataAsset.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFFortressTemplateDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** Resolves footprint reservation radius from structure bounds/boxes or piece metadata. */
	static float ResolveDefaultReservedRadius(const FIFFortressTemplatePiece& Piece, const UIFStructureDataAsset* StructureData);

	/** Infers Front / LeftFlank / RightFlank / Rear / Core from canonical +X forward coordinates. */
	static EIFBaseSector InferSectorFromCanonicalOffset(const FVector& RelativeLocationCm, EIFStructureType StructureType);

	/** Infers default build priority tier from piece type and sector. */
	static int32 InferDefaultPriority(EIFStructureType StructureType, EIFBaseSector Sector);

	bool SupportsPreset(EIFCommanderPersonalityPreset Preset) const;

	/** Unique template identifier used in logs and fortress selection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	FName TemplateId = TEXT("FortressTemplate");

	/** Territory role where the Commander AI may build this fortress layout (Home, Midfield, or Any). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	EIFTemplateTerritoryRole TerritoryRole = EIFTemplateTerritoryRole::Home;

	/** Commander personalities that prefer this template. Leave empty to allow any personality preset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	TArray<EIFCommanderPersonalityPreset> PreferredPresets;

	/** Allows an aggressive commander to upgrade from this lighter layout to an enclosed box under siege. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Fortress")
	bool bEscalateToEnclosedUnderSiege = false;

	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "IronField|Fortress|Authoring")
	TObjectPtr<UIFCommanderBuildCatalog> AuthoringCatalog;

	/** Territory half-extent visualized by AIFFortressTemplateAuthorActor guides in the Viewport (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "IronField|Fortress|Authoring", meta = (DisplayName = "Authoring Territory Half-Extent (cm)"))
	FVector2D AuthoringTerritoryHalfExtentCm = FVector2D(1350.f, 1350.f);

	/** Expected Keep location relative to Territory Center in canonical +X space for Viewport clear-zone guides (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "IronField|Fortress|Authoring", meta = (DisplayName = "Authoring Keep Hint Offset (cm)"))
	FVector AuthoringKeepHintOffsetCm = FVector(410.f, 0.f, 0.f);

	/** Baked fortress layout pieces in canonical +X forward space. Author visually using AIFFortressTemplateAuthorActor rather than editing raw coordinates. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Fortress|Baked Output")
	TArray<FIFFortressTemplatePiece> Pieces;
};
