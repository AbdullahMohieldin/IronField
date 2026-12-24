#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFRecruitCardWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UWidget;
class UIFUIStyleDataAsset;
struct FIFUnitProductionDefinition;

DECLARE_DELEGATE_OneParam(FOnIFRecruitCardClicked, FName /*UnitId*/);

/**
 * Reusable unit recruit card widget (Designer-authored WBP_RecruitCard).
 * Mirrors UIFBuildCardWidget: click-only (IsFocusable=false), icon, unit name,
 * Supplies/Power cost badges, and opacity-dimmed affordability with shortfall tooltip.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFRecruitCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetupCard(const FIFUnitProductionDefinition& Def, const UIFUIStyleDataAsset* InStyle);
	void SetAffordability(bool bInAffordable, int32 InSuppliesShortfall, int32 InPowerShortfall);

	FName GetUnitId() const { return UnitId; }

	FOnIFRecruitCardClicked OnRecruitCardClicked;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CardButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CardFrameBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CardOutlineBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SuppliesCostText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerCostText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PowerCostBadge;

private:
	UFUNCTION()
	void HandleClicked();

	UFUNCTION()
	void HandleHovered();

	UFUNCTION()
	void HandleUnhovered();

	void RefreshVisualState();

	FName UnitId = NAME_None;
	TWeakObjectPtr<const UIFUIStyleDataAsset> CachedStyle;
	bool bIsHovered = false;
	bool bIsAffordable = true;
	int32 SuppliesShortfall = 0;
	int32 PowerShortfall = 0;
};
