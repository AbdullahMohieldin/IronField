#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "IFPauseMenuWidget.generated.h"

class UButton;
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

private:
	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleQuitClicked();
};
