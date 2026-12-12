#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameState.h"
#include "IFCommanderFallenWidget.generated.h"

class AIFGameState;
class UImage;
class UPanelWidget;
class UProgressBar;
class UTextBlock;
class UWidgetAnimation;
class UIFUIStyleDataAsset;
class UIFTacticalCommandComponent;

/**
 * Borderless Commander Fallen / waiting-revive overlay (WBP_CommanderFallen), hosted inside
 * WBP_PlayerHUD. Full lower-center banner in Action Mode; collapses to a compact timer cue
 * in Tactical Mode so marquee selection stays clear. Zero tick; driven by respawn-state
 * and tactical-mode delegates. Usable across Action/Tactical death re-entry.
 */
UCLASS()
class IRONFIELD_API UIFCommanderFallenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Respawn")
	void RefreshFromState();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	/** Subtle full-screen radial edge vignette image, shown only while dead. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DeathVignetteImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> BannerContainer;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> CompactContainer;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CountdownText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DestinationText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> RespawnProgressBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CompactTimerText;

	/** Designer-authored 1s linear RespawnProgressBar Percent 1 -> 0; stretched to the respawn window via playback speed. */
	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> RespawnDrainAnim;

	/** Designer-authored 0.45s RenderOpacity 0 -> 1 on DeathVignetteImage and BannerContainer; reversed on revive. */
	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> FadeOverlayAnim;

	virtual void OnAnimationFinished_Implementation(const UWidgetAnimation* Animation) override;

private:
	UFUNCTION()
	void HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State);

	UFUNCTION()
	void HandleTacticalModeChanged(bool bIsTacticalModeActive);

	void ApplyState();
	void BindExternalState();
	void CollapseOverlay();

	TWeakObjectPtr<AIFGameState> BoundGameState;
	TWeakObjectPtr<UIFTacticalCommandComponent> BoundTacticalComponent;

	FIFPlayerRespawnState LastState;
	bool bTacticalActive = false;
	bool bWasDead = false;
	int32 DrainTotalSeconds = 0;
};
