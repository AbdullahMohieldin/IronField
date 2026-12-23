#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Economy/IFEconomyTypes.h"
#include "IFResourceBarWidget.generated.h"

class UIFEconomySubsystem;
class UImage;
class UTextBlock;
class UWidget;
class UIFUIStyleDataAsset;

/**
 * Event-driven top-bar HUD widget displaying Gold (Supplies), Power, and Food balances and net-per-cycle.
 * Zero tick; binds directly to UIFEconomySubsystem balance and net-change delegates.
 */
UCLASS()
class IRONFIELD_API UIFResourceBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Economy")
	void RefreshAllResources();

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Economy")
	int32 GetDisplayedBalance(EIFResourceType ResourceType) const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Frameless HUD style tokens (net colors, starvation warning, resource icons); wired on WBP_ResourceBar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> SuppliesIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> PowerIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> FoodIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> StarvationIcon;

	/** Hover surface receiving the localized resource tooltip (visible when the cursor is free in Tactical Mode). */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ResourceBarRoot;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SuppliesValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SuppliesNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FoodValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FoodNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StarvationWarningText;

private:
	UFUNCTION()
	void HandleResourceBalanceChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NewBalance, int32 Delta);

	UFUNCTION()
	void HandleResourceNetChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NetPerCycle);

	UFUNCTION()
	void HandleTeamStarvationChanged(uint8 TeamId, bool bIsStarving);

	void ApplyStarvationVisuals(bool bIsStarving);
	void RefreshTooltips();
	uint8 ResolveLocalTeamId() const;
	void ApplyBalanceText(EIFResourceType ResourceType, int32 Value);
	void ApplyNetText(EIFResourceType ResourceType, int32 NetValue, bool bFoodStarving = false);

	TWeakObjectPtr<UIFEconomySubsystem> BoundEconomySubsystem;
	FIFResourceBundle CachedDisplayedBalances;
	int32 CachedSuppliesNet = 0;
	int32 CachedPowerNet = 0;
	int32 CachedFoodNet = 0;
	bool bCachedStarving = false;
	uint8 ObservedTeamId = 0;
};
