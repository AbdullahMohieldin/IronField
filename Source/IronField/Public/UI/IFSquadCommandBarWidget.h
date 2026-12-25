#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSquadCommandBarWidget.generated.h"

class UBorder;
class UButton;
class UHorizontalBox;
class UImage;
class UInputAction;
class UTextBlock;
class UIFKeyBadgeWidget;
class UIFRoleChipWidget;
class UIFTacticalCommandComponent;
class UIFUIStyleDataAsset;
enum class EIFUnitRole : uint8;

DECLARE_DELEGATE_OneParam(FOnIFFormationRequested, EIFTacticalFormationType);
DECLARE_DELEGATE(FOnIFOpenBuildPaletteRequested);

/**
 * Dock Index 1: squad header ("SQUAD · N SELECTED"), pooled role chips, and three formation
 * selectors with live Enhanced Input keycaps plus a click-only Build button.
 * Role chips are pooled Designer widgets so the bar never constructs widgets ad hoc.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFSquadCommandBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetStyleAsset(const UIFUIStyleDataAsset* InStyle);
	void RefreshSelectionControls(UIFTacticalCommandComponent& Tactical);
	void SetActiveFormation(EIFTacticalFormationType ActiveType);

	FOnIFFormationRequested OnFormationRequested;
	FOnIFOpenBuildPaletteRequested OnBuildPaletteRequested;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TSubclassOf<UIFRoleChipWidget> RoleChipClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Input")
	TObjectPtr<UInputAction> FormationLineAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Input")
	TObjectPtr<UInputAction> FormationSquareAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI|Input")
	TObjectPtr<UInputAction> FormationCircleAction;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> SquadBarFrame;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> SquadCountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UHorizontalBox> SelectedUnitTypesRow;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> LineFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> SquareFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CircleFormationButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> LineFormationOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> SquareFormationOutline;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> CircleFormationOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> LineFormationFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> SquareFormationFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CircleFormationFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> LineFormationIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> SquareFormationIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CircleFormationIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LineFormationLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SquareFormationLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CircleFormationLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFKeyBadgeWidget> LineKeyBadge;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFKeyBadgeWidget> SquareKeyBadge;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFKeyBadgeWidget> CircleKeyBadge;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> OpenBuildButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> BuildBtnFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> BuildBtnOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> BuildIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> OpenBuildLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ReleaseCrewButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ReleaseCrewFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ReleaseCrewOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ReleaseCrewLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> FormationStatsBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FormationNameText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FormationBuffText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FormationStatsDivider;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FormationDebuffText;

private:
	UFUNCTION()
	void HandleLineClicked();

	UFUNCTION()
	void HandleSquareClicked();

	UFUNCTION()
	void HandleCircleClicked();

	UFUNCTION()
	void HandleOpenBuildClicked();

	UFUNCTION()
	void HandleReleaseCrewClicked();

	void HandleRoleChipSelected(EIFUnitRole Role);

	void EnsureReleaseCrewButton();
	void RefreshReleaseCrewButton(const UIFTacticalCommandComponent& Tactical);
	void ApplyReleaseCrewVisuals() const;
	void ApplySquadBarVisuals();
	void ApplyFormationButtonVisual(UBorder* Frame, UBorder* Outline, UImage* Icon, UTextBlock* Label, bool bActive) const;
	void RefreshFormationStatsStrip(EIFTacticalFormationType ActiveType) const;
	UIFRoleChipWidget* AcquireRoleChip(int32 PoolIndex);

	void ReturnFocusToViewport() const;

	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	TWeakObjectPtr<UIFTacticalCommandComponent> BoundTactical;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UIFRoleChipWidget>> RoleChipPool;

	TMap<EIFUnitRole, int32> DisplayedUnitTypeCounts;
	EIFTacticalFormationType CurrentFormation = EIFTacticalFormationType::Line;
};
