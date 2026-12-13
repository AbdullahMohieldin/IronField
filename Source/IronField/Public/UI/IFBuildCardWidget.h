#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFBuildCardWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UWidget;
class UIFStructureDataAsset;
class UIFUIStyleDataAsset;

DECLARE_DELEGATE_OneParam(FOnIFBuildCardClicked, UIFStructureDataAsset*);

/**
 * Reusable 94x76 build card widget (Designer-authored WBP_BuildCard).
 * Click-only (no fake keycap badges) with IsFocusable=false so clicking/dragging
 * never steals WASD/Tab/R keyboard focus in Tactical Command Mode.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFBuildCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetupCard(UIFStructureDataAsset* InStructureData, const UIFUIStyleDataAsset* InStyle);
	void SetSelectedState(bool bInSelected);

	/** Dims the card (opacity), tints shortfall costs red, and moves the exact shortfall to the tooltip. */
	void SetAffordability(bool bInAffordable, int32 SuppliesShortfall, int32 PowerShortfall);

	UIFStructureDataAsset* GetStructureData() const { return StructureData.Get(); }

	FOnIFBuildCardClicked OnCardClicked;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CardButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> CardFrameBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CardOutlineBorder;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SuppliesCostText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerCostText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PowerCostBadge;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ShortfallText;

private:
	UFUNCTION()
	void HandleClicked();

	UFUNCTION()
	void HandleHovered();

	UFUNCTION()
	void HandleUnhovered();

	void RefreshVisualState();
	static FText GetConciseCardLabel(const UIFStructureDataAsset* Data);

	TWeakObjectPtr<UIFStructureDataAsset> StructureData;
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	bool bIsSelected = false;
	bool bIsHovered = false;
	bool bIsAffordable = true;
	int32 SuppliesShortfall = 0;
	int32 PowerShortfall = 0;
};
