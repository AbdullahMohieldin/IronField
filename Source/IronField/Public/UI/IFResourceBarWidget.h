#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Economy/IFEconomyTypes.h"
#include "IFResourceBarWidget.generated.h"

class UIFEconomySubsystem;
class UTextBlock;

/**
 * Event-driven top-bar HUD widget displaying Supplies and Power balances and net-per-cycle.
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
	TObjectPtr<UTextBlock> SuppliesValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SuppliesNetText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PowerNetText;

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

	uint8 ResolveLocalTeamId() const;
	void ApplyBalanceText(EIFResourceType ResourceType, int32 Value);
	void ApplyNetText(EIFResourceType ResourceType, int32 NetValue);

	TWeakObjectPtr<UIFEconomySubsystem> BoundEconomySubsystem;
	FIFResourceBundle CachedDisplayedBalances;
	uint8 ObservedTeamId = 0;
};
