#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameTypes.h"
#include "IFGameOverWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class SWidget;
class UTextBlock;
class UWidgetAnimation;
class UIFUIStyleDataAsset;

/**
 * End-of-match Victory / Defeat overlay bound to WBP_GameOver.
 * Receives EIFGameResult from AIFPlayerController and wires Restart / Quit actions in C++.
 */
UCLASS(Abstract)
class IRONFIELD_API UIFGameOverWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "IronField|UI")
	void SetMatchResult(EIFGameResult Result, EIFMatchEndReason Reason = EIFMatchEndReason::AllTerritoriesConquered);
	TSharedPtr<SWidget> GetInitialFocusTarget() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|UI")
	TObjectPtr<UIFUIStyleDataAsset> StyleAsset;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ResultTitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ResultSubtitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> RestartButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Anim_ModalOpen;

	// Dark-Iron modal chrome (Designer-authored; styled from DA_UIStyle tokens at runtime).
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> BackdropBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DialogPanelBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> AccentBarBorder;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DividerImage;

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

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictoryTitle = NSLOCTEXT("IronField", "VictoryTitle", "VICTORY");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictoryKeepDestroyedSubtitle = NSLOCTEXT("IronField", "VictoryKeepDestroyedSubtitle", "Enemy Keep Destroyed");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictorySubtitle = NSLOCTEXT("IronField", "VictorySubtitle", "All enemy territories conquered");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictoryCommanderSlainSubtitle = NSLOCTEXT("IronField", "VictoryCommanderSlainSubtitle", "Enemy Keep Destroyed");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatTitle = NSLOCTEXT("IronField", "DefeatTitle", "DEFEAT");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatKeepDestroyedSubtitle = NSLOCTEXT("IronField", "DefeatKeepDestroyedSubtitle", "Your Keep Was Destroyed");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatSubtitle = NSLOCTEXT("IronField", "DefeatSubtitle", "All allied territories lost");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatHeroSlainSubtitle = NSLOCTEXT("IronField", "DefeatHeroSlainSubtitle", "Your Keep Was Destroyed");

private:
	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleQuitClicked();

	void RefreshDisplay();

	EIFGameResult CurrentResult = EIFGameResult::None;
	EIFMatchEndReason CurrentReason = EIFMatchEndReason::None;
};
