#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFTacticalHUDWidget.generated.h"

class AIFStructure;
class UBorder;
class UTextBlock;
class UWidget;
class UWidgetAnimation;
class UWidgetSwitcher;
class UIFBuildPaletteWidget;
class UIFBuildingComponent;
class UIFSquadCommandBarWidget;
class UIFStructureActionBarWidget;
class UIFStructureDataAsset;
class UIFTacticalCommandComponent;
class UIFUIStyleDataAsset;

/**
 * Zero-tick, event-driven Tactical Command Mode HUD coordinator.
 * Orchestrates the Top Mode Crest and the Unified Bottom Context Dock
 * (Slot 1: integrated Placement Status / Order Toast strip, Slot 2: ContextDockSwitcher
 * between Build Palette / Squad Command Bar / Structure Action Bar, Slot 3: compact Hints).
 */
UCLASS(Abstract)
class IRONFIELD_API UIFTacticalHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|UI")
	void BindToTacticalComponent(UIFTacticalCommandComponent* InTacticalComponent);

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|UI")
	void UnbindFromTacticalComponent();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|UI")
	void BindToBuildingComponent(UIFBuildingComponent* InBuildingComponent);

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|UI")
	void UnbindFromBuildingComponent();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|UI")
	void RefreshBuildBar();

	void RefreshTacticalAndPromptVisibility(bool bTacticalActive);

	void SetMarqueeSelectionRect(
		bool bInActive,
		const FVector2D& InStartScreenPos,
		const FVector2D& InCurrentScreenPos,
		const FLinearColor& InFillColor,
		const FLinearColor& InBorderColor,
		float InBorderThickness);

	/** Converts viewport pixel coordinates to widget-local Slate units using the active DPI scale. */
	static FVector2D ViewportPixelToWidgetLocal(const FVector2D& ViewportPixelPos, float ViewportScale);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Tactical|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> BottomDockRoot;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> StatusStripBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> StatusStripOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusStripText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> ContextDockSwitcher;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UIFBuildPaletteWidget> BuildPaletteWidget;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UIFSquadCommandBarWidget> SquadCommandBarWidget;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UIFStructureActionBarWidget> StructureActionBarWidget;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> HintBannerBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HintSeg0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HintSeg1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HintSeg2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintDiv0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintDiv1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> HintBadge0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> HintBadge1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> HintBadge2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintKey0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintKey1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintKey2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintLabel0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintLabel1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HintLabel2;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_DockEnter;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_ToastSlide;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_PlacementReject;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|UI", meta = (ClampMin = "0.25"))
	float OrderToastDurationSeconds = 1.75f;

private:
	static constexpr int32 DockIndex_BuildPalette = 0;
	static constexpr int32 DockIndex_SquadCommand = 1;
	static constexpr int32 DockIndex_StructureAction = 2;

	UFUNCTION()
	void HandleTacticalModeChanged(bool bIsTacticalModeActive);

	UFUNCTION()
	void HandleSelectionChanged(int32 SelectedUnitCount);

	UFUNCTION()
	void HandleOrderIssued(EIFTacticalOrderType OrderType, FVector TargetLocation);

	UFUNCTION()
	void HandleFormationTypeChanged(EIFTacticalFormationType NewFormationType);

	UFUNCTION()
	void HandleBuildPlacementModeChanged(bool bIsPlacementActive, UIFStructureDataAsset* ActiveStructureData);

	UFUNCTION()
	void HandleBuildPlacementValidityChanged(bool bIsValid, EIFPlacementInvalidReason InvalidReason);

	UFUNCTION()
	void HandleBuildPlacementRejected(EIFPlacementInvalidReason InvalidReason);

	UFUNCTION()
	void HandleSelectedStructureChanged(AIFStructure* SelectedStructure);

	void HandleBuildCardSelected(UIFStructureDataAsset* StructureData);
	void HandleFormationRequested(EIFTacticalFormationType FormationType);
	void HandleOpenBuildPaletteRequested();
	void HandleMoveStructureRequested();
	void HandleDemolishStructureRequested();
	void HandleRepairStructureRequested();
	void HandleToggleGateRequested();
	void HandleRecruitUnitRequested(FName UnitId);

	UFUNCTION()
	void HandleRecruitmentQueueChanged(uint8 TeamId);

	UFUNCTION()
	void HandleRecruitmentProgressUpdated(AIFStructure* Producer, uint8 TeamId, float Progress);

	UFUNCTION()
	void HandleResourceBalanceChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NewBalance, int32 Delta);

	void RefreshActiveDockTab();
	void UpdateControlsHintText();
	void ShowOrderToast(EIFTacticalOrderType OrderType);
	void HideOrderToast();
	void ApplyStatusStripVisual(const FText& Label, const FLinearColor& Fill, const FLinearColor& Border, const FLinearColor& TextColor);

	TWeakObjectPtr<UIFTacticalCommandComponent> BoundTacticalComponent;
	TWeakObjectPtr<UIFBuildingComponent> BoundBuildingComponent;
	FTimerHandle OrderToastTimerHandle;

	bool bIsTacticalOverlayActive = false;
	bool bUserForcedBuildTab = false;
	bool bOrderToastVisible = false;
	int32 ActiveDockIndex = INDEX_NONE;

	bool bIsMarqueeActive = false;
	FVector2D MarqueeStartScreenPos = FVector2D::ZeroVector;
	FVector2D MarqueeCurrentScreenPos = FVector2D::ZeroVector;
	FLinearColor MarqueeFillColor = FLinearColor::Transparent;
	FLinearColor MarqueeBorderColor = FLinearColor::White;
	float MarqueeBorderThickness = 2.0f;
};
