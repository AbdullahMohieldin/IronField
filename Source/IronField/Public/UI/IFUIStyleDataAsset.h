#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Character/IFUnitCharacter.h"
#include "Engine/DataAsset.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Fonts/SlateFontInfo.h"
#include "IFUIStyleDataAsset.generated.h"

class UFont;
class UIFFactionRegistryDataAsset;
class UMaterialInterface;
class UTexture2D;

/**
 * Single source of truth for IronField's tactical RTS UI visual tokens.
 * Referenced by all HUD, Dock, Overhead, Pause, and GameOver widgets so zero raw
 * FLinearColor literals or font paths are scattered across C++ or Widget Blueprints.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFUIStyleDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Darkest panel background fill used for root HUD docks and modal containers. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceIronDeep = FLinearColor(0.006f, 0.007f, 0.009f, 0.92f);

	/** Elevated card and button background fill layered over deep iron panels. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceIronElevated = FLinearColor(0.012f, 0.014f, 0.019f, 0.95f);

	/** Elevated modal button fill (alias value of SurfaceIronElevated for modal secondary actions). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceElevatedFill = FLinearColor(0.012f, 0.014f, 0.019f, 0.95f);

	/** Card and button background tint while hovered by the cursor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceIronHover = FLinearColor(0.021f, 0.025f, 0.032f, 0.96f);

	/** Card and button background tint while actively pressed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceIronPressed = FLinearColor(0.008f, 0.009f, 0.012f, 0.98f);

	/** Subtle warm wash fill indicating an active/selected build card or formation button. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceSelectedWash = FLinearColor(0.020f, 0.060f, 0.080f, 0.97f);

	/** Dimmed surface fill for disabled or unaffordable UI actions. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceDisabled = FLinearColor(0.007f, 0.008f, 0.010f, 0.65f);

	/** Deep dark-crimson fill for the Demolish action pill. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceDangerFill = FLinearColor(0.22f, 0.05f, 0.06f, 0.96f);

	/** Compact dark-iron shelf fill behind the Build and Squad docks. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceShelfFill = FLinearColor(0.010f, 0.012f, 0.016f, 0.86f);

	/** Full-screen modal scrim tint placed behind Pause and Game Over dialogs. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|Surface")
	FLinearColor SurfaceBackdropDim = FLinearColor(0.002f, 0.003f, 0.004f, 0.68f);

	/** Default resting border outline for cards and HUD containers. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Border")
	FLinearColor BorderIronSubtle = FLinearColor(0.044f, 0.048f, 0.058f, 0.85f);

	/** Hovered and secondary accent border tint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Border")
	FLinearColor BorderBrassMuted = FLinearColor(0.323f, 0.205f, 0.061f, 0.92f);

	/** High-contrast gold highlight border for selected cards and active mode crests. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Border")
	FLinearColor BorderGoldActive = FLinearColor(0.665f, 0.429f, 0.102f, 1.00f);

	/** Bright crimson border for the Demolish action pill. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Border")
	FLinearColor BorderDanger = FLinearColor(0.85f, 0.24f, 0.24f, 0.95f);

	/** Icy-cyan accent border for modal primary actions and victory highlights. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Border")
	FLinearColor BorderCyanAccent = FLinearColor(0.35f, 0.85f, 1.00f, 1.00f);

	/** Primary readable text color for labels, headings, and numeric counters. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Text")
	FLinearColor TextParchmentPrimary = FLinearColor(0.847f, 0.791f, 0.672f, 1.00f);

	/** Muted secondary text color for control hints and sub-labels. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Text")
	FLinearColor TextStoneSecondary = FLinearColor(0.381f, 0.347f, 0.283f, 1.00f);

	/** Low-contrast text color for disabled buttons and unavailable actions. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Text")
	FLinearColor TextMutedDisabled = FLinearColor(0.125f, 0.114f, 0.098f, 0.85f);

	/** Default outline color applied to outlined sans-serif HUD labels. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Text")
	FLinearColor TextOutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.90f);

	/** Shared faction visual & roster registry referenced by HUD team indicators. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Faction")
	TObjectPtr<UIFFactionRegistryDataAsset> FactionRegistry;

	/** Primary fill color for the Player's health bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Vitals")
	FLinearColor VitalHealthFill = FLinearColor(0.262f, 0.017f, 0.017f, 1.00f);

	/** Trailing damage drain color rendered behind VitalHealthFill on hit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|Vitals")
	FLinearColor VitalHealthTrail = FLinearColor(0.584f, 0.144f, 0.068f, 0.90f);

	/** Fill color for the Player's stamina bar (ice-cyan segments). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Vitals")
	FLinearColor VitalStaminaFill = FLinearColor(0.30f, 0.80f, 0.95f, 1.00f);

	/** Net-per-cycle value color when the resource trend is positive (muted emerald). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|State")
	FLinearColor NetPositiveColor = FLinearColor(0.25f, 0.75f, 0.45f, 1.00f);

	/** Net-per-cycle value color when the resource trend is negative (muted red). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|State")
	FLinearColor NetNegativeColor = FLinearColor(0.80f, 0.35f, 0.28f, 1.00f);

	/** Warning color for starvation icon/text and the starving Food net. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|State")
	FLinearColor StarvationWarningColor = FLinearColor(0.95f, 0.60f, 0.20f, 1.00f);

	/** Cyan underline beneath the active Action/Tactical mode icon. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|State")
	FLinearColor ModeActiveUnderlineColor = FLinearColor(0.35f, 0.85f, 1.00f, 1.00f);

	/** Crimson danger color for the Commander Fallen respawn progress bar and accents. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|State")
	FLinearColor RespawnDangerColor = FLinearColor(0.85f, 0.16f, 0.18f, 1.00f);

	/** TeamA (Player) faction color used on territory pips and friendly indicators. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Team")
	FLinearColor TeamAFriendly = FLinearColor(0.068f, 0.198f, 0.386f, 1.00f);

	/** TeamB (Enemy) faction color used on territory pips and hostile indicators. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Team")
	FLinearColor TeamBHostile = FLinearColor(0.366f, 0.032f, 0.032f, 1.00f);

	/** Neutral territory pip and indicator color. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Colors|Team")
	FLinearColor TeamNeutralStone = FLinearColor(0.254f, 0.235f, 0.198f, 1.00f);

	/** Toast background fill for valid placement and positive tactical confirmations. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateValidSageFill = FLinearColor(0.026f, 0.068f, 0.037f, 0.94f);

	/** Toast border tint for valid placement and positive tactical confirmations. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateValidSageBorder = FLinearColor(0.112f, 0.262f, 0.144f, 0.95f);

	/** Toast text color for valid placement and positive tactical confirmations. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateValidSageText = FLinearColor(0.716f, 0.807f, 0.730f, 1.00f);

	/** Toast background fill for invalid placement, starvation alerts, and rejection warnings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateInvalidTerracottaFill = FLinearColor(0.100f, 0.018f, 0.013f, 0.96f);

	/** Toast border tint for invalid placement, starvation alerts, and rejection warnings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateInvalidTerracottaBorder = FLinearColor(0.479f, 0.093f, 0.065f, 0.95f);

	/** Toast text color for invalid placement, starvation alerts, and rejection warnings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Colors|State")
	FLinearColor StateInvalidTerracottaText = FLinearColor(0.888f, 0.716f, 0.687f, 1.00f);

	/** Display serif font asset used for titles, mode crests, and modal headers. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Typography")
	TObjectPtr<UFont> SerifFont;

	/** Clean sans-serif font asset used for counters, build cards, and control hints. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Typography")
	TObjectPtr<UFont> SansFont;

	/** 9-slice fill texture used by MakeFrameBrush for HUD panels and cards. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Brushes")
	TObjectPtr<UTexture2D> Frame9SliceTexture;

	/** 9-slice outline texture used by MakeBorderBrush for card and panel frames. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Brushes")
	TObjectPtr<UTexture2D> Border9SliceTexture;

	/** Horizontal brass divider line texture used between HUD sections. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Brushes")
	TObjectPtr<UTexture2D> DividerBrassTexture;

	/** Material driving GPU trailing-damage drain on health and stamina bars. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|UI|Brushes")
	TObjectPtr<UMaterialInterface> VitalBarMaterial;

	/** Icon texture lookup table keyed by structure type for tactical build cards. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TMap<EIFStructureType, TObjectPtr<UTexture2D>> StructureIcons;

	/** Squad command bar icon for Line formation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconFormLine;

	/** Squad command bar icon for Square formation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconFormSquare;

	/** Squad command bar icon for Circle formation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconFormCircle;

	/** Structure action bar icon for relocating a selected structure. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconActionMove;

	/** Structure action bar icon for demolishing a selected structure. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconActionDemolish;

	/** Structure action bar icon for opening/closing a selected Gate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconActionGateToggle;

	/** Structure action bar icon for repairing a selected structure (Kenney wrench, CC0). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconActionRepair;

	/** Structure action bar icon for cancelling active/queued recruitment (Kenney cross, CC0). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconActionCancel;

	/** Action HUD icon displayed beside the Player's health bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconHudShield;

	/** Action HUD icon displayed beside the Player's stamina bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconHudStamina;

	/** Frameless resource strip icon for Supplies (crate mask). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconResSupplies;

	/** Frameless resource strip icon for Power (diamond-core mask). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconResPower;

	/** Frameless resource strip icon for Food (wheat mask). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconResFood;

	/** Frameless mode toggle icon for Action/Hero mode (crossed swords mask). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconModeAction;

	/** Frameless mode toggle icon for Tactical/Command Army mode (banner mask). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconModeTactical;

	/** Starvation warning icon shown beneath a starving Food balance. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconStarvationWarning;

	/** Squad role chip icon for Melee (Soldier). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconRoleMelee;

	/** Squad role chip icon for Ranged (Marksman). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconRoleRanged;

	/** Squad role chip icon for Heavy Melee (Brute). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconRoleHeavyMelee;

	/** Squad role chip icon for Siege (Artillery). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconRoleSiege;

	/** Squad role chip / recruitment icon for Builder Worker. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconRoleWorker;

	/** Click-only Build glyph on the squad command bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Icons")
	TObjectPtr<UTexture2D> IconBuild;

	FSlateBrush MakeFrameBrush(const FLinearColor& Tint) const;
	FSlateBrush MakeBorderBrush(const FLinearColor& Tint) const;

	/** Native Slate rounded box (4 px radius, 1 px outline) used by the tactical build/squad shelf. */
	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, const FLinearColor& Outline) const;

	/** Transparent zero-padding button style so C++-created UButtons show only their inner styled border. */
	FButtonStyle MakeInvisibleButtonStyle() const;

	FSlateFontInfo MakeSerifFont(FName TypefaceName, float Size, int32 LetterSpacing = 100) const;
	FSlateFontInfo MakeSansFont(FName TypefaceName, float Size, int32 LetterSpacing = 0, int32 OutlineSize = 0) const;
	UTexture2D* GetStructureIcon(EIFStructureType StructureType) const;
	UTexture2D* GetRoleIcon(EIFUnitRole UnitRole) const;
};
