#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFPauseMenuWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;
class UWidgetAnimation;
class UIFUIStyleDataAsset;

/**
 * Pause menu modal overlay bound to WBP_PauseMenu.
 * Provides Resume, Restart, and Quit actions with dimmed/blurred battlefield backdrop.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFPauseMenuWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> ResumeButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> RestartButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_ModalOpen;

	// Dark-Iron modal chrome (Designer-authored; styled from DA_UIStyle tokens in NativeConstruct).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> BackdropBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DialogPanelBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> AccentBarBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PauseTitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DividerImage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ResumeFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ResumeOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ResumeLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RestartFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RestartOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RestartLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> QuitFrame;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> QuitOutline;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> QuitLabel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> EscBadgeBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> EscBadgeText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> FooterHintText;

private:
	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleQuitClicked();
};
