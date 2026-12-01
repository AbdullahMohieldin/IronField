#include "UI/IFPauseMenuWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Button.h"
#include "Core/IFPlayerController.h"
#include "Kismet/KismetSystemLibrary.h"

void UIFPauseMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(ResumeButton))
	{
		ResumeButton->OnClicked.AddUniqueDynamic(this, &UIFPauseMenuWidget::HandleResumeClicked);
		ResumeButton->SetKeyboardFocus();
	}
	if (IsValid(RestartButton))
	{
		RestartButton->OnClicked.AddUniqueDynamic(this, &UIFPauseMenuWidget::HandleRestartClicked);
	}
	if (IsValid(QuitButton))
	{
		QuitButton->OnClicked.AddUniqueDynamic(this, &UIFPauseMenuWidget::HandleQuitClicked);
	}

	if (IsValid(Anim_ModalOpen))
	{
		PlayAnimationForward(Anim_ModalOpen);
	}
}

void UIFPauseMenuWidget::NativeDestruct()
{
	if (IsValid(ResumeButton))
	{
		ResumeButton->OnClicked.RemoveDynamic(this, &UIFPauseMenuWidget::HandleResumeClicked);
	}
	if (IsValid(RestartButton))
	{
		RestartButton->OnClicked.RemoveDynamic(this, &UIFPauseMenuWidget::HandleRestartClicked);
	}
	if (IsValid(QuitButton))
	{
		QuitButton->OnClicked.RemoveDynamic(this, &UIFPauseMenuWidget::HandleQuitClicked);
	}
	Super::NativeDestruct();
}

void UIFPauseMenuWidget::HandleResumeClicked()
{
	if (AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()))
	{
		PC->SetMatchPaused(false);
	}
}

void UIFPauseMenuWidget::HandleRestartClicked()
{
	if (AIFPlayerController* const PC = Cast<AIFPlayerController>(GetOwningPlayer()))
	{
		PC->RestartMatch();
	}
}

void UIFPauseMenuWidget::HandleQuitClicked()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
