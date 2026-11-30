#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/IFGameTypes.h"
#include "IFGameOverWidget.generated.h"

class UButton;
class UTextBlock;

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
	void SetMatchResult(EIFGameResult Result);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ResultTitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> ResultSubtitleText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> RestartButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FLinearColor VictoryTitleColor = FLinearColor(0.96f, 0.78f, 0.26f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FLinearColor DefeatTitleColor = FLinearColor(0.86f, 0.16f, 0.16f, 1.0f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictoryTitle = NSLOCTEXT("IronField", "VictoryTitle", "VICTORY");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText VictorySubtitle = NSLOCTEXT("IronField", "VictorySubtitle", "All enemy territories conquered");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatTitle = NSLOCTEXT("IronField", "DefeatTitle", "DEFEAT");

	UPROPERTY(EditDefaultsOnly, Category = "IronField|UI")
	FText DefeatSubtitle = NSLOCTEXT("IronField", "DefeatSubtitle", "All allied territories lost");

private:
	UFUNCTION()
	void HandleRestartClicked();

	UFUNCTION()
	void HandleQuitClicked();

	void RefreshDisplay();

	EIFGameResult CurrentResult = EIFGameResult::None;
};
