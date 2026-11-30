#include "UI/IFGameOverWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/IFPlayerController.h"
#include "Kismet/KismetSystemLibrary.h"

void UIFGameOverWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(RestartButton))
	{
		RestartButton->OnClicked.AddUniqueDynamic(this, &UIFGameOverWidget::HandleRestartClicked);
	}
	if (IsValid(QuitButton))
	{
		QuitButton->OnClicked.AddUniqueDynamic(this, &UIFGameOverWidget::HandleQuitClicked);
	}

	RefreshDisplay();
}

void UIFGameOverWidget::NativeDestruct()
{
	if (IsValid(RestartButton))
	{
		RestartButton->OnClicked.RemoveDynamic(this, &UIFGameOverWidget::HandleRestartClicked);
	}
	if (IsValid(QuitButton))
	{
		QuitButton->OnClicked.RemoveDynamic(this, &UIFGameOverWidget::HandleQuitClicked);
	}

	Super::NativeDestruct();
}

void UIFGameOverWidget::SetMatchResult(EIFGameResult Result)
{
	CurrentResult = Result;
	RefreshDisplay();
}

void UIFGameOverWidget::RefreshDisplay()
{
	const bool bVictory = (CurrentResult == EIFGameResult::Victory);

	if (IsValid(ResultTitleText))
	{
		ResultTitleText->SetText(bVictory ? VictoryTitle : DefeatTitle);
		ResultTitleText->SetColorAndOpacity(FSlateColor(bVictory ? VictoryTitleColor : DefeatTitleColor));
	}

	if (IsValid(ResultSubtitleText))
	{
		ResultSubtitleText->SetText(bVictory ? VictorySubtitle : DefeatSubtitle);
	}
}

void UIFGameOverWidget::HandleRestartClicked()
{
	if (AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()))
	{
		PC->RestartMatch();
	}
}

void UIFGameOverWidget::HandleQuitClicked()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
