#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameState.h"
#include "IFVitalBarsWidget.generated.h"

class UBorder;
class UImage;
class UWidget;
class UMaterialInstanceDynamic;
class UProgressBar;
class UTextBlock;
class UIFHealthComponent;
class UIFInteractionPromptWidget;
class UIFStaminaComponent;
class UIFUIStyleDataAsset;

/**
 * Reusable zero-tick, event-driven vital bars widget for both the player HUD and overhead bars.
 * Drives GPU trailing-damage drain in M_UI_VitalBar via DamageTimestamp without NativeTick,
 * caches displayed integer text to avoid per-frame Slate invalidation, and optionally hosts
 * the Action-mode Interaction Prompt and minimal Territory Pip Strip on WBP_PlayerHUD.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFVitalBarsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void BindToVitalComponents(UIFHealthComponent* InHealthComp, UIFStaminaComponent* InStaminaComp);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SetHealthBarColor(const FLinearColor& Color);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void UnbindVitalComponents();

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SyncFromBoundComponents();

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SetInteractionPrompt(const FText& PromptText);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SetTacticalOverlayActive(bool bTacticalActive);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	// Hero Health/Stamina cluster root (WBP_PlayerHUD only); collapsed while the Tactical overlay
	// shelf would otherwise overlap the bars. Optional so overhead bars ignore it.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> VitalBarsContainer;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> HealthBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HealthBarFillImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> StaminaBar;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> StaminaBarFillImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HealthText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StaminaText;

	// Action-mode world interaction prompt (e.g. "[E] Open Gate"), optional so Overhead bars ignore it.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> InteractionPromptBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> InteractionPromptText;

	// Minimal Territory Pip Strip (optional; bound on WBP_PlayerHUD only).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> TerritoryStripBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TeamATerritoryCountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> NeutralTerritoryCountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TeamBTerritoryCountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TeamCTerritoryCountText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> TacticalModeBanner;

	// Hero respawn countdown banner (optional; bound on WBP_PlayerHUD only).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RespawnBannerBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RespawnCountdownText;

	// Frameless interaction prompt child (WBP_InteractionPrompt; bound on WBP_PlayerHUD only).
	// Prompt text/tactical state are forwarded here when present; the legacy border pair above
	// remains supported for untouched Blueprints.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFInteractionPromptWidget> InteractionPromptWidget;

private:
	UFUNCTION()
	void HandleHealthChanged(float Percent);

	UFUNCTION()
	void HandleStaminaChanged(float Percent);

	UFUNCTION()
	void HandleTerritoryCountsChanged(int32 TeamACount, int32 TeamBCount, int32 TeamCCount, int32 NeutralCount);

	UFUNCTION()
	void HandlePlayerRespawnCountdownChanged(int32 RemainingSeconds);

	UFUNCTION()
	void HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State);

	void ApplyRespawnBannerFromState();
	void UnsubscribeVitalDelegates();
	void BindTerritoryState();
	void UnbindTerritoryState();
	void EnsureHealthTrailMID();
	void EnsureStaminaMID();
	void UpdateHealthDisplay(float Percent, bool bSnapTrail);
	void UpdateStaminaDisplay(float Percent, bool bSnap);
	void RefreshInteractionPromptVisibility();

	TWeakObjectPtr<UIFHealthComponent> BoundHealthComponent;
	TWeakObjectPtr<UIFStaminaComponent> BoundStaminaComponent;
	TWeakObjectPtr<AIFGameState> BoundGameState;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HealthBarMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> StaminaBarMID;

	float LastHealthPercent = 1.f;
	float LastStaminaPercent = -1.f;
	float HealthPrevPercent = 1.f;
	float HealthChangeTime = -10.f;
	float StaminaPrevPercent = 1.f;
	float StaminaChangeTime = -10.f;
	int32 LastDisplayedHealth = INDEX_NONE;
	int32 LastDisplayedMaxHealth = INDEX_NONE;
	int32 LastDisplayedStamina = INDEX_NONE;
	int32 LastDisplayedMaxStamina = INDEX_NONE;

	FText ActiveInteractionPromptText;
	FIFPlayerRespawnState LastRespawnState;
	bool bIsTacticalOverlayActive = false;
};
