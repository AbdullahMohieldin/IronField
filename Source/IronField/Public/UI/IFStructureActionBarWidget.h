#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFStructureActionBarWidget.generated.h"

class AIFGateDoor;
class AIFStructure;
class UButton;
class UImage;
class UProgressBar;
class UScrollBox;
class UTextBlock;
class UIFHealthComponent;
class UIFRecruitmentSubsystem;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE(FOnIFStructureActionSimple);
DECLARE_DELEGATE_OneParam(FOnIFStructureRecruitUnit, FName /*UnitId*/);

/**
 * Dock Index 2: Selected Structure Inspector Bar.
 * Shows structure silhouette, serif name, inline HP readout, and click-only action buttons
 * (Move, Toggle Gate when applicable, Demolish disabled on Keep) and the Barracks production queue.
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
