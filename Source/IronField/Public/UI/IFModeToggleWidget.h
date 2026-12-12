#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFModeToggleWidget.generated.h"

class UImage;
class UWidgetAnimation;
class UIFUIStyleDataAsset;
class UIFTacticalCommandComponent;

/**
 * Frameless dual-icon Action/Tactical mode toggle (WBP_ModeToggle). Active icon at 100%
 * with the style-token cyan underline; inactive icon dimmed to 35%. Stays visible and
 * functional while dead. Zero tick; driven by OnTacticalModeChanged.
 */
UCLASS()
class IRONFIELD_API UIFModeToggleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Mode")
	void SetTacticalModeActive(bool bTacticalActive);

	UFUNCTION(BlueprintPure, Category = "IronField|UI|Mode")
	bool IsTacticalModeActive() const { return bTacticalActive; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ActionModeIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> TacticalModeIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ActionModeUnderline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> TacticalModeUnderline;

	/** Optional Designer-authored ~150ms shift animation played on mode change. */
	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> ModeShiftAnimation;

private:
	UFUNCTION()
	void HandleTacticalModeChanged(bool bIsTacticalModeActive);

	void BindTacticalComponent();

	TWeakObjectPtr<UIFTacticalCommandComponent> BoundTacticalComponent;
	bool bTacticalActive = false;
};
