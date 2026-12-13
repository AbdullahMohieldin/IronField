#include "UI/IFPauseMenuWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Core/IFPlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/IFUIStyleDataAsset.h"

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

	if (IsValid(StyleAsset))
	{
		if (IsValid(BackdropBorder))
		{
			BackdropBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceBackdropDim, FLinearColor::Transparent));
		}
		if (IsValid(DialogPanelBorder))
		{
			DialogPanelBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceShelfFill, StyleAsset->BorderIronSubtle));
		}
		if (IsValid(AccentBarBorder))
		{
			AccentBarBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->BorderCyanAccent, FLinearColor::Transparent));
		}
		if (IsValid(PauseTitleText))
		{
			PauseTitleText->SetFont(StyleAsset->MakeSansFont(TEXT("Bold"), 20.f, 60));
			PauseTitleText->SetColorAndOpacity(FLinearColor::White);
		}
		if (IsValid(DividerImage))
		{
			DividerImage->SetColorAndOpacity(StyleAsset->BorderIronSubtle);
		}

		auto StyleModalButton = [this](UBorder* Frame, UBorder* Outline, UTextBlock* Label,
			const FLinearColor& Fill, const FLinearColor& BorderColor, const FLinearColor& TextColor)
		{
			if (IsValid(Frame))
			{
				Frame->SetBrush(StyleAsset->MakeRoundedBrush(Fill, FLinearColor::Transparent));
			}
			if (IsValid(Outline))
			{
				Outline->SetBrush(StyleAsset->MakeRoundedBrush(FLinearColor::Transparent, BorderColor));
			}
			if (IsValid(Label))
			{
				Label->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 12.f, 20));
				Label->SetColorAndOpacity(FSlateColor(TextColor));
			}
		};
		StyleModalButton(ResumeFrame.Get(), ResumeOutline.Get(), ResumeLabel.Get(),
			StyleAsset->SurfaceSelectedWash, StyleAsset->BorderCyanAccent, FLinearColor::White);
		StyleModalButton(RestartFrame.Get(), RestartOutline.Get(), RestartLabel.Get(),
			StyleAsset->SurfaceElevatedFill, StyleAsset->BorderIronSubtle, FLinearColor::White);
		StyleModalButton(QuitFrame.Get(), QuitOutline.Get(), QuitLabel.Get(),
			StyleAsset->SurfaceDangerFill, StyleAsset->BorderDanger, StyleAsset->StateInvalidTerracottaText);

		if (IsValid(EscBadgeBorder))
		{
			EscBadgeBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceIronElevated, StyleAsset->BorderIronSubtle));
		}
		if (IsValid(EscBadgeText))
		{
			EscBadgeText->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 9.f, 0));
			EscBadgeText->SetColorAndOpacity(FLinearColor::White);
		}
		if (IsValid(FooterHintText))
		{
			FooterHintText->SetFont(StyleAsset->MakeSansFont(TEXT("Medium"), 11.f, 0));
			FooterHintText->SetColorAndOpacity(FSlateColor(StyleAsset->TextStoneSecondary));
		}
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
