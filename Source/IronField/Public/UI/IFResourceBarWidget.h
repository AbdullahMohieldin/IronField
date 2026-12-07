#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Economy/IFEconomyTypes.h"
#include "IFResourceBarWidget.generated.h"

class UIFEconomySubsystem;
class UTextBlock;

/**
 * Event-driven top-bar HUD widget displaying Wood, Stone, Gold, and Food balances and net-per-cycle.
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

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> WoodValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> WoodNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StoneValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StoneNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> GoldValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> GoldNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FoodValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FoodNetText;

private:
	UFUNCTION()
	void HandleResourceBalanceChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NewBalance, int32 Delta);

	UFUNCTION()
	void HandleResourceNetChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NetPerCycle);

	uint8 ResolveLocalTeamId() const;
	void ApplyBalanceText(EIFResourceType ResourceType, int32 Value);
	void ApplyNetText(EIFResourceType ResourceType, int32 NetValue);

	TWeakObjectPtr<UIFEconomySubsystem> BoundEconomySubsystem;
	FIFResourceBundle CachedDisplayedBalances;
	uint8 ObservedTeamId = 0;
};
