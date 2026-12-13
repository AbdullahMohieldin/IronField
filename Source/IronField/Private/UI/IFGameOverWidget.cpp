#include "UI/IFGameOverWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Core/IFPlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UI/IFUIStyleDataAsset.h"
#include "Widgets/SWidget.h"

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
		if (IsValid(DividerImage))
		{
			DividerImage->SetColorAndOpacity(StyleAsset->BorderIronSubtle);
		}
		if (IsValid(ResultTitleText))
		{
			ResultTitleText->SetFont(StyleAsset->MakeSansFont(TEXT("Bold"), 30.f, 60));
		}
		if (IsValid(ResultSubtitleText))
		{
			ResultSubtitleText->SetFont(StyleAsset->MakeSansFont(TEXT("Medium"), 13.f, 0));
			ResultSubtitleText->SetColorAndOpacity(FSlateColor(StyleAsset->TextParchmentPrimary));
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
		StyleModalButton(RestartFrame.Get(), RestartOutline.Get(), RestartLabel.Get(),
			StyleAsset->SurfaceSelectedWash, StyleAsset->BorderCyanAccent, FLinearColor::White);
		StyleModalButton(QuitFrame.Get(), QuitOutline.Get(), QuitLabel.Get(),
			StyleAsset->SurfaceDangerFill, StyleAsset->BorderDanger, StyleAsset->StateInvalidTerracottaText);
	}

	RefreshDisplay();

	if (IsValid(Anim_ModalOpen))
	{
		PlayAnimationForward(Anim_ModalOpen);
	}
}

TSharedPtr<SWidget> UIFGameOverWidget::GetInitialFocusTarget() const
{
	for (const UButton* Button : {RestartButton.Get(), QuitButton.Get()})
	{
		if (IsValid(Button) && Button->GetIsEnabled() && Button->IsVisible())
		{
			TSharedPtr<SWidget> Target = Button->GetCachedWidget();
			if (Target.IsValid() && Target->SupportsKeyboardFocus())
			{
				return Target;
			}
		}
	}
	return nullptr;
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

void UIFGameOverWidget::SetMatchResult(EIFGameResult Result, EIFMatchEndReason Reason)
{
	CurrentResult = Result;
	CurrentReason = Reason;
	RefreshDisplay();
}

void UIFGameOverWidget::RefreshDisplay()
{
	const bool bVictory = (CurrentResult == EIFGameResult::Victory);

	if (IsValid(ResultTitleText))
	{
		ResultTitleText->SetText(bVictory ? VictoryTitle : DefeatTitle);
		const FLinearColor TitleColor = IsValid(StyleAsset)
			? (bVictory ? StyleAsset->BorderCyanAccent : StyleAsset->BorderDanger)
			: FLinearColor::White;
		ResultTitleText->SetColorAndOpacity(FSlateColor(TitleColor));
	}

	if (IsValid(StyleAsset) && IsValid(AccentBarBorder))
	{
		AccentBarBorder->SetBrush(StyleAsset->MakeRoundedBrush(
			bVictory ? StyleAsset->BorderCyanAccent : StyleAsset->BorderDanger, FLinearColor::Transparent));
	}

	if (IsValid(ResultSubtitleText))
	{
		FText Subtitle;
		if (bVictory)
		{
			if (CurrentReason == EIFMatchEndReason::KeepDestroyed)
			{
				Subtitle = VictoryKeepDestroyedSubtitle;
			}
			else
			{
				Subtitle = VictorySubtitle;
			}
		}
		else
		{
			if (CurrentReason == EIFMatchEndReason::KeepDestroyed)
			{
				Subtitle = DefeatKeepDestroyedSubtitle;
			}
			else
			{
				Subtitle = DefeatSubtitle;
			}
		}
		ResultSubtitleText->SetText(Subtitle);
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
