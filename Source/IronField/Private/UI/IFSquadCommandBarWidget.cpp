#include "UI/IFSquadCommandBarWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFSquadCommandBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);

	auto BindNonFocusable = [this](UButton* Btn)
	{
		if (IsValid(Btn))
		{
			// HUD buttons are authored with IsFocusable=false in UMG Designer so mouse-down + drag-off never traps Slate keyboard focus.
			Btn->SetClickMethod(EButtonClickMethod::DownAndUp);
		}
	};

	BindNonFocusable(LineFormationButton);
	BindNonFocusable(SquareFormationButton);
	BindNonFocusable(CircleFormationButton);
	BindNonFocusable(OpenBuildButton);

	if (IsValid(LineFormationButton))
	{
		LineFormationButton->OnClicked.AddUniqueDynamic(this, &UIFSquadCommandBarWidget::HandleLineClicked);
	}
	if (IsValid(SquareFormationButton))
	{
		SquareFormationButton->OnClicked.AddUniqueDynamic(this, &UIFSquadCommandBarWidget::HandleSquareClicked);
	}
	if (IsValid(CircleFormationButton))
	{
		CircleFormationButton->OnClicked.AddUniqueDynamic(this, &UIFSquadCommandBarWidget::HandleCircleClicked);
	}
	if (IsValid(OpenBuildButton))
	{
		OpenBuildButton->OnClicked.AddUniqueDynamic(this, &UIFSquadCommandBarWidget::HandleOpenBuildClicked);
	}

	SetActiveFormation(CurrentFormation);
}

void UIFSquadCommandBarWidget::NativeDestruct()
{
	if (IsValid(LineFormationButton))
	{
		LineFormationButton->OnClicked.RemoveDynamic(this, &UIFSquadCommandBarWidget::HandleLineClicked);
	}
	if (IsValid(SquareFormationButton))
	{
		SquareFormationButton->OnClicked.RemoveDynamic(this, &UIFSquadCommandBarWidget::HandleSquareClicked);
	}
	if (IsValid(CircleFormationButton))
	{
		CircleFormationButton->OnClicked.RemoveDynamic(this, &UIFSquadCommandBarWidget::HandleCircleClicked);
	}
	if (IsValid(OpenBuildButton))
	{
		OpenBuildButton->OnClicked.RemoveDynamic(this, &UIFSquadCommandBarWidget::HandleOpenBuildClicked);
	}
	Super::NativeDestruct();
}

void UIFSquadCommandBarWidget::SetStyleAsset(const UIFUIStyleDataAsset* InStyle)
{
	CachedStyle = InStyle;
	SetActiveFormation(CurrentFormation);
}

void UIFSquadCommandBarWidget::SetSelectedSoldierCount(int32 Count)
{
	if (!IsValid(SquadCountText))
	{
		return;
	}

	const FText Label = (Count == 1)
		? NSLOCTEXT("IronFieldTactical", "SquadCountSingular", "1 Soldier")
		: FText::Format(NSLOCTEXT("IronFieldTactical", "SquadCountPlural", "{0} Soldiers"), FText::AsNumber(Count));
	SquadCountText->SetText(Label);
}

void UIFSquadCommandBarWidget::SetActiveFormation(EIFTacticalFormationType ActiveType)
{
	CurrentFormation = ActiveType;
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();

	auto ApplyVisual = [Style](UBorder* Outline, UTextBlock* Label, bool bActive)
	{
		if (IsValid(Style))
		{
			if (IsValid(Outline))
			{
				Outline->SetBrush(Style->MakeBorderBrush(bActive ? Style->BorderGoldActive : Style->BorderIronSubtle));
			}
			if (IsValid(Label))
			{
				Label->SetColorAndOpacity(FSlateColor(bActive ? Style->BorderGoldActive : Style->TextParchmentPrimary));
			}
		}
	};

	ApplyVisual(LineFormationOutline, LineFormationLabel, ActiveType == EIFTacticalFormationType::Line);
	ApplyVisual(SquareFormationOutline, SquareFormationLabel, ActiveType == EIFTacticalFormationType::Square);
	ApplyVisual(CircleFormationOutline, CircleFormationLabel, ActiveType == EIFTacticalFormationType::Circle);
}

void UIFSquadCommandBarWidget::HandleLineClicked()
{
	OnFormationRequested.ExecuteIfBound(EIFTacticalFormationType::Line);
	ReturnFocusToViewport();
}

void UIFSquadCommandBarWidget::HandleSquareClicked()
{
	OnFormationRequested.ExecuteIfBound(EIFTacticalFormationType::Square);
	ReturnFocusToViewport();
}

void UIFSquadCommandBarWidget::HandleCircleClicked()
{
	OnFormationRequested.ExecuteIfBound(EIFTacticalFormationType::Circle);
	ReturnFocusToViewport();
}

void UIFSquadCommandBarWidget::HandleOpenBuildClicked()
{
	OnBuildPaletteRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFSquadCommandBarWidget::ReturnFocusToViewport() const
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}
