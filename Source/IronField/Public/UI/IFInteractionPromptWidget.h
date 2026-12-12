#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameState.h"
#include "IFInteractionPromptWidget.generated.h"

class UPanelWidget;
class UTextBlock;
class UIFKeyBadgeWidget;
class UIFTacticalCommandComponent;

/**
 * Frameless lower-center interaction prompt (WBP_InteractionPrompt): live key badge plus
 * clean verb text. Auto-collapsed in Tactical Mode, while the local player is dead
 * (respawn countdown active), or when no interactable is in range. Zero tick.
 */
UCLASS()
class IRONFIELD_API UIFInteractionPromptWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Interaction")
	void SetInteractionPrompt(const FText& PromptText);

	UFUNCTION(BlueprintCallable, Category = "IronField|UI|Interaction")
	void SetTacticalOverlayActive(bool bTacticalActive);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Root panel toggled for prompt visibility; falls back to this widget when unbound. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> PromptRoot;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptVerbText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UIFKeyBadgeWidget> PromptKeyBadge;

private:
	UFUNCTION()
	void HandleTacticalModeChanged(bool bIsTacticalModeActive);

	UFUNCTION()
	void HandlePlayerRespawnStateChanged(FIFPlayerRespawnState State);

	void RefreshPromptVisibility();
	void BindExternalState();

	TWeakObjectPtr<AIFGameState> BoundGameState;
	TWeakObjectPtr<UIFTacticalCommandComponent> BoundTacticalComponent;

	FText ActivePromptText;
	bool bTacticalOverlayActive = false;
	bool bPlayerDead = false;
};
