#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFStructureActionBarWidget.generated.h"

class AIFGateDoor;
class AIFStructure;
class UBackgroundBlur;
class UBorder;
class UButton;
class UImage;
class UProgressBar;
class UScrollBox;
class UTextBlock;
class UIFHealthComponent;
class UIFRecruitQueueChip;
class UIFRecruitmentSubsystem;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE(FOnIFStructureActionSimple);
DECLARE_DELEGATE_OneParam(FOnIFStructureRecruitUnit, FName /*UnitId*/);

/**
 * Dock Index 2: Selected Structure Inspector Bar.
 * Dark-Iron/Cyan shelf showing the structure icon, name, HP readout, click-only action buttons
 * (Move, Repair, Toggle Gate when applicable, Demolish disabled on Keep), Barracks recruit cards
 * with live affordability, and the pooled production queue chips.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFStructureActionBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStyleAsset(const UIFUIStyleDataAsset* InStyle);
	void BindToStructure(AIFStructure* Structure, AIFGateDoor* ResolvedGateDoor);
	void ClearStructure();
	void RefreshGateDoorLabel(const AIFGateDoor* GateDoor);

	FOnIFStructureActionSimple OnMoveRequested;
	FOnIFStructureActionSimple OnDemolishRequested;
	FOnIFStructureActionSimple OnRepairRequested;
	FOnIFStructureActionSimple OnToggleGateRequested;
	FOnIFStructureRecruitUnit OnRecruitUnitRequested;

	void RefreshRecruitmentStatus();
	void RefreshRepairStatus();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> StructureIconImage;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StructureNameText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> StructureHealthBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StructureHealthText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> MoveStructureButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> DemolishStructureButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> ToggleGateButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ToggleGateLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RecruitCombatUnitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitCombatUnitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RecruitMarksmanUnitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitMarksmanUnitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RecruitBruteUnitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitBruteUnitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RecruitSiegeUnitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitSiegeUnitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> RepairStructureButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RepairStructureLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitQueueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> RecruitProgressBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> CancelRecruitButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> RecruitQueuedSlots;

	// Stacked Barracks modules above the shared Base Dock (Designer-authored; visibility driven below).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitModuleFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> QueueTrayFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitActiveFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitQueueHeader;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RecruitActiveIcon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TSubclassOf<UIFRecruitQueueChip> RecruitQueueChipClass;

	// Dark-Iron shelf framing (Designer-authored; styled from DA_UIStyle tokens at runtime).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> StructBarFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBackgroundBlur> ShelfBlur;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> MoveFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> MoveOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> MoveIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MoveLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> GateFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> GateOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> GateIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DemolishFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DemolishOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DemolishIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DemolishLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RepairFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RepairOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RepairIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CancelRecruitLabel;

	// Barracks recruit cards (Designer-authored inside each recruit button; slot order matches BoundRecruitUnitIds).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RecruitIcon0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RecruitIcon1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RecruitIcon2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> RecruitIcon3;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitFrame0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitFrame1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitFrame2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitFrame3;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitOutline0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitOutline1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitOutline2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RecruitOutline3;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitSuppliesCost0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitSuppliesCost1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitSuppliesCost2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitSuppliesCost3;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitPowerCost0;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitPowerCost1;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitPowerCost2;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RecruitPowerCost3;

private:
	UFUNCTION()
	void HandleMoveClicked();

	UFUNCTION()
	void HandleDemolishClicked();

	UFUNCTION()
	void HandleRepairClicked();

	UFUNCTION()
	void HandleToggleGateClicked();

	UFUNCTION()
	void HandleRecruitCombatUnitClicked();

	UFUNCTION()
	void HandleRecruitMarksmanUnitClicked();

	UFUNCTION()
	void HandleRecruitBruteUnitClicked();

	UFUNCTION()
	void HandleRecruitSiegeUnitClicked();

	UFUNCTION()
	void HandleCancelRecruitClicked();
	void HandleCancelQueuedRecruitClicked(int32 EntryId);
	void RefreshQueuedSlots(const UIFRecruitmentSubsystem* Recruit, const AIFStructure* Structure);
	void ApplyStructureBarVisuals();
	UIFRecruitQueueChip* AcquireQueueChip(int32 PoolIndex);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFRecruitQueueChip>> QueueChipPool;

	TArray<int32> DisplayedQueuedEntryIds;

	void DispatchRecruitSlot(int32 SlotIndex);
	FName BoundRecruitUnitIds[4] = { NAME_None, NAME_None, NAME_None, NAME_None };

	UFUNCTION()
	void HandleStructureHealthChanged(float Percent);

	void UnbindHealth();
	void UpdateHealthDisplay(float Percent);
	void ReturnFocusToViewport() const;

	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	TWeakObjectPtr<AIFStructure> BoundStructure;
	TWeakObjectPtr<UIFHealthComponent> BoundHealthComponent;
};
