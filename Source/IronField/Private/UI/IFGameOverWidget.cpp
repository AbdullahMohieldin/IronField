#include "UI/IFGameOverWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Button.h"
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
			? (bVictory ? StyleAsset->BorderGoldActive : StyleAsset->TeamBHostile)
			: (bVictory ? FLinearColor(0.665f, 0.429f, 0.102f, 1.f) : FLinearColor(0.366f, 0.032f, 0.032f, 1.f));
		ResultTitleText->SetColorAndOpacity(FSlateColor(TitleColor));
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
			else if (CurrentReason == EIFMatchEndReason::EnemyCommanderSlain)
			{
				Subtitle = VictoryCommanderSlainSubtitle;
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
			else if (CurrentReason == EIFMatchEndReason::PlayerSlainWithoutKeep)
			{
				Subtitle = DefeatHeroSlainSubtitle;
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
