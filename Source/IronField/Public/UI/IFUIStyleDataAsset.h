#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "Styling/SlateBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "IFUIStyleDataAsset.generated.h"

class UFont;
class UMaterialInterface;
class UTexture2D;

/**
 * Single source of truth for IronField's medieval-tactical UI visual tokens.
 * Referenced by all HUD, Dock, Overhead, Pause, and GameOver widgets so zero raw
 * FLinearColor literals or font paths are scattered across C++ or Widget Blueprints.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFUIStyleDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// --- Surfaces & Scrims ---------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceIronDeep = FLinearColor(0.006f, 0.007f, 0.009f, 0.92f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceIronElevated = FLinearColor(0.012f, 0.014f, 0.019f, 0.95f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceIronHover = FLinearColor(0.021f, 0.025f, 0.032f, 0.96f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceIronPressed = FLinearColor(0.008f, 0.009f, 0.012f, 0.98f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceSelectedWash = FLinearColor(0.024f, 0.018f, 0.009f, 0.96f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceDisabled = FLinearColor(0.007f, 0.008f, 0.010f, 0.65f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Surface")
	FLinearColor SurfaceBackdropDim = FLinearColor(0.002f, 0.003f, 0.004f, 0.68f);

	// --- Borders & Accents ---------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Border")
	FLinearColor BorderIronSubtle = FLinearColor(0.044f, 0.048f, 0.058f, 0.85f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Border")
	FLinearColor BorderBrassMuted = FLinearColor(0.323f, 0.205f, 0.061f, 0.92f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Border")
	FLinearColor BorderGoldActive = FLinearColor(0.665f, 0.429f, 0.102f, 1.00f);

	// --- Typography Colors ---------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Text")
	FLinearColor TextParchmentPrimary = FLinearColor(0.847f, 0.791f, 0.672f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Text")
	FLinearColor TextStoneSecondary = FLinearColor(0.381f, 0.347f, 0.283f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Text")
	FLinearColor TextMutedDisabled = FLinearColor(0.125f, 0.114f, 0.098f, 0.85f);

	// --- Vitals & Teams ------------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Vitals")
	FLinearColor VitalHealthFill = FLinearColor(0.262f, 0.017f, 0.017f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Vitals")
	FLinearColor VitalHealthTrail = FLinearColor(0.584f, 0.144f, 0.068f, 0.90f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Vitals")
	FLinearColor VitalStaminaFill = FLinearColor(0.195f, 0.087f, 0.007f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Team")
	FLinearColor TeamDawnFriendly = FLinearColor(0.068f, 0.198f, 0.386f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Team")
	FLinearColor TeamDuskHostile = FLinearColor(0.366f, 0.032f, 0.032f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|Team")
	FLinearColor TeamNeutralStone = FLinearColor(0.254f, 0.235f, 0.198f, 1.00f);

	// --- Semantic Placement States -------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateValidSageFill = FLinearColor(0.026f, 0.068f, 0.037f, 0.94f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateValidSageBorder = FLinearColor(0.112f, 0.262f, 0.144f, 0.95f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateValidSageText = FLinearColor(0.716f, 0.807f, 0.730f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateInvalidTerracottaFill = FLinearColor(0.100f, 0.018f, 0.013f, 0.96f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateInvalidTerracottaBorder = FLinearColor(0.479f, 0.093f, 0.065f, 1.00f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Colors|State")
	FLinearColor StateInvalidTerracottaText = FLinearColor(0.888f, 0.716f, 0.687f, 1.00f);

	// --- Fonts ---------------------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Typography")
	TObjectPtr<UFont> SerifFont;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Typography")
	TObjectPtr<UFont> SansFont;

	// --- Textures & Materials ------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Brushes")
	TObjectPtr<UTexture2D> Frame9SliceTexture;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Brushes")
	TObjectPtr<UTexture2D> Border9SliceTexture;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Brushes")
	TObjectPtr<UTexture2D> DividerBrassTexture;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Brushes")
	TObjectPtr<UMaterialInterface> VitalBarMaterial;

	// --- Icons ---------------------------------------------------------------
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TMap<EIFStructureType, TObjectPtr<UTexture2D>> StructureIcons;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconFormLine;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconFormSquare;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconFormCircle;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconActionMove;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconActionDemolish;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconActionGateToggle;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconHudShield;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Icons")
	TObjectPtr<UTexture2D> IconHudStamina;

	// --- Helpers -------------------------------------------------------------
	FSlateBrush MakeFrameBrush(const FLinearColor& Tint) const;
	FSlateBrush MakeBorderBrush(const FLinearColor& Tint) const;
	FSlateFontInfo MakeSerifFont(FName TypefaceName, float Size, int32 LetterSpacing = 100) const;
	FSlateFontInfo MakeSansFont(FName TypefaceName, float Size, int32 LetterSpacing = 0, int32 OutlineSize = 0) const;
	UTexture2D* GetStructureIcon(EIFStructureType StructureType) const;
};
