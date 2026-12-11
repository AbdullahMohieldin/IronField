#include "UI/IFSquadCommandBarWidget.h"

#include "IFDockButton.h"
#include "Blueprint/WidgetTree.h"
#include "Character/IFUnitCharacter.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Tactical/IFTacticalCommandComponent.h"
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

void UIFSquadCommandBarWidget::RefreshSelectionControls(UIFTacticalCommandComponent& Tactical)
{
	const int32 Count = Tactical.GetSelectedUnitCount();
	if (IsValid(SquadCountText))
	{
		SquadCountText->SetText(Count == 1 ? NSLOCTEXT("IronFieldTactical", "SquadCountSingular", "1 Unit")
			: FText::Format(NSLOCTEXT("IronFieldTactical", "SquadCountPlural", "{0} Units"), FText::AsNumber(Count)));
	}
	if (!IsValid(SelectedUnitTypesRow) || !IsValid(WidgetTree))
	{
		return;
	}

	TMap<EIFUnitRole, int32> Counts;
	for (const TWeakObjectPtr<AIFUnitCharacter>& Selected : Tactical.GetSelectedUnits())
	{
		if (const AIFUnitCharacter* const Unit = Selected.Get(); IsValid(Unit) && Unit->IsAlive())
		{
			++Counts.FindOrAdd(Unit->GetUnitRole());
		}
	}
	if (Counts.OrderIndependentCompareEqual(DisplayedUnitTypeCounts))
	{
		return;
	}
	DisplayedUnitTypeCounts = MoveTemp(Counts);
	SelectedUnitTypesRow->ClearChildren();
	const TPair<EIFUnitRole, FText> Labels[] = {
		{ EIFUnitRole::Melee, NSLOCTEXT("IronFieldTactical", "SelectSoldier", "Soldier") },
		{ EIFUnitRole::Ranged, NSLOCTEXT("IronFieldTactical", "SelectMarksman", "Marksman") },
		{ EIFUnitRole::HeavyMelee, NSLOCTEXT("IronFieldTactical", "SelectBrute", "Brute") },
		{ EIFUnitRole::Siege, NSLOCTEXT("IronFieldTactical", "SelectSiege", "Siege") }
	};
	for (const TPair<EIFUnitRole, FText>& Type : Labels)
	{
		if (const int32* const TypeCount = DisplayedUnitTypeCounts.Find(Type.Key))
		{
			const FText Label = FText::Format(NSLOCTEXT("IronFieldTactical", "SelectionTypeCount", "{0} ×{1}"), Type.Value, FText::AsNumber(*TypeCount));
			UIFDockButton* const Button = UIFDockButton::Create(*WidgetTree,
				FName(*FString::Printf(TEXT("SelectUnitType_%d"), static_cast<int32>(Type.Key))), Label,
				FSimpleDelegate::CreateUObject(&Tactical, &UIFTacticalCommandComponent::SelectUnitType, Type.Key));
			Button->SetToolTipText(NSLOCTEXT("IronFieldTactical", "SelectUnitType", "Keep only this unit type selected"));
			SelectedUnitTypesRow->AddChildToHorizontalBox(Button)->SetPadding(FMargin(2.f, 0.f));
		}
	}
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
