#include "UI/IFSquadCommandBarWidget.h"

#include "Character/IFUnitCharacter.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "InputAction.h"
#include "Tactical/IFTacticalCommandComponent.h"
#define LOCTEXT_NAMESPACE "IronFieldUI"
#include "UI/IFKeyBadgeWidget.h"
#include "UI/IFRoleChipWidget.h"
#include "UI/IFUIStyleDataAsset.h"

namespace
{
	// Shelf display order, independent of selection order.
	constexpr EIFUnitRole RoleDisplayOrder[] = {
		EIFUnitRole::Melee,
		EIFUnitRole::Ranged,
		EIFUnitRole::HeavyMelee,
		EIFUnitRole::Siege
	};
}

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

	if (IsValid(LineKeyBadge) && IsValid(FormationLineAction))
	{
		LineKeyBadge->SetInputAction(FormationLineAction);
	}
	if (IsValid(SquareKeyBadge) && IsValid(FormationSquareAction))
	{
		SquareKeyBadge->SetInputAction(FormationSquareAction);
	}
	if (IsValid(CircleKeyBadge) && IsValid(FormationCircleAction))
	{
		CircleKeyBadge->SetInputAction(FormationCircleAction);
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

	for (UIFRoleChipWidget* const Chip : RoleChipPool)
	{
		if (IsValid(Chip))
		{
			Chip->OnRoleSelected.Unbind();
		}
	}
	RoleChipPool.Reset();

	Super::NativeDestruct();
}

void UIFSquadCommandBarWidget::SetStyleAsset(const UIFUIStyleDataAsset* InStyle)
{
	CachedStyle = InStyle;
	ApplySquadBarVisuals();
	SetActiveFormation(CurrentFormation);
}

void UIFSquadCommandBarWidget::RefreshSelectionControls(UIFTacticalCommandComponent& Tactical)
{
	BoundTactical = &Tactical;

	const int32 Count = Tactical.GetSelectedUnitCount();
	if (IsValid(SquadCountText))
	{
		SquadCountText->SetText(FText::FromString(FString::Printf(TEXT("SQUAD  ·  %d SELECTED"), Count)));
		SquadCountText->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	if (!IsValid(SelectedUnitTypesRow))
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

	EIFUnitRole ActiveRole = static_cast<EIFUnitRole>(255);
	if (DisplayedUnitTypeCounts.Num() == 1)
	{
		for (const TPair<EIFUnitRole, int32>& Pair : DisplayedUnitTypeCounts)
		{
			ActiveRole = Pair.Key;
		}
	}

	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();

	int32 PoolIndex = 0;
	for (const EIFUnitRole Role : RoleDisplayOrder)
	{
		const int32* const RoleCount = DisplayedUnitTypeCounts.Find(Role);
		if (!RoleCount)
		{
			continue;
		}

		UIFRoleChipWidget* const Chip = AcquireRoleChip(PoolIndex);
		if (!IsValid(Chip))
		{
			continue;
		}

		Chip->SetupChip(Role, Style);
		Chip->SetCount(*RoleCount);
		Chip->SetChipActive(Role == ActiveRole);
		Chip->SetVisibility(ESlateVisibility::Visible);
		++PoolIndex;
	}

	for (int32 HiddenIndex = PoolIndex; HiddenIndex < RoleChipPool.Num(); ++HiddenIndex)
	{
		if (UIFRoleChipWidget* const HiddenChip = RoleChipPool[HiddenIndex]; IsValid(HiddenChip))
		{
			HiddenChip->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UIFSquadCommandBarWidget::SetActiveFormation(EIFTacticalFormationType ActiveType)
{
	CurrentFormation = ActiveType;

	ApplyFormationButtonVisual(LineFormationFrame, LineFormationOutline, LineFormationIcon, LineFormationLabel, ActiveType == EIFTacticalFormationType::Line);
	ApplyFormationButtonVisual(SquareFormationFrame, SquareFormationOutline, SquareFormationIcon, SquareFormationLabel, ActiveType == EIFTacticalFormationType::Square);
	ApplyFormationButtonVisual(CircleFormationFrame, CircleFormationOutline, CircleFormationIcon, CircleFormationLabel, ActiveType == EIFTacticalFormationType::Circle);
}

UIFRoleChipWidget* UIFSquadCommandBarWidget::AcquireRoleChip(int32 PoolIndex)
{
	if (RoleChipPool.IsValidIndex(PoolIndex))
	{
		return RoleChipPool[PoolIndex];
	}

	if (!RoleChipClass || !IsValid(SelectedUnitTypesRow))
	{
		return nullptr;
	}

	UIFRoleChipWidget* const Chip = CreateWidget<UIFRoleChipWidget>(this, RoleChipClass);
	if (!IsValid(Chip))
	{
		return nullptr;
	}

	Chip->OnRoleSelected.BindUObject(this, &UIFSquadCommandBarWidget::HandleRoleChipSelected);
	if (UHorizontalBoxSlot* const ChipSlot = SelectedUnitTypesRow->AddChildToHorizontalBox(Chip))
	{
		ChipSlot->SetVerticalAlignment(VAlign_Center);
		ChipSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}

	RoleChipPool.Add(Chip);
	return Chip;
}

void UIFSquadCommandBarWidget::HandleRoleChipSelected(EIFUnitRole Role)
{
	if (UIFTacticalCommandComponent* const Tactical = BoundTactical.Get())
	{
		Tactical->SelectUnitType(Role);
	}
	ReturnFocusToViewport();
}

void UIFSquadCommandBarWidget::ApplySquadBarVisuals()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(SquadBarFrame))
	{
		SquadBarFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceShelfFill, Style->BorderIronSubtle));
	}
	if (IsValid(SquadCountText))
	{
		SquadCountText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 11.f, 20));
		SquadCountText->SetColorAndOpacity(FLinearColor::White);
	}
	for (UTextBlock* const FormationLabel : { LineFormationLabel.Get(), SquareFormationLabel.Get(), CircleFormationLabel.Get() })
	{
		if (IsValid(FormationLabel))
		{
			FormationLabel->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 10));
		}
	}
	if (IsValid(BuildBtnFrame))
	{
		BuildBtnFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceIronElevated, FLinearColor::Transparent));
	}
	if (IsValid(BuildBtnOutline))
	{
		BuildBtnOutline->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, Style->BorderIronSubtle));
	}
	if (IsValid(BuildIcon))
	{
		if (UTexture2D* const BuildGlyph = Style->IconBuild; IsValid(BuildGlyph))
		{
			BuildIcon->SetBrushFromTexture(BuildGlyph, false);
			BuildIcon->SetColorAndOpacity(FLinearColor::White);
			BuildIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			BuildIcon->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (IsValid(OpenBuildLabel))
	{
		OpenBuildLabel->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 20));
		OpenBuildLabel->SetColorAndOpacity(FSlateColor(Style->ModeActiveUnderlineColor));
	}

	auto ApplyFormationIcon = [Style](UImage* Icon, UTexture2D* Texture)
	{
		if (!IsValid(Icon))
		{
			return;
		}
		if (IsValid(Texture))
		{
			Icon->SetBrushFromTexture(Texture, false);
			Icon->SetColorAndOpacity(FLinearColor::White);
			Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Icon->SetVisibility(ESlateVisibility::Collapsed);
		}
	};
	ApplyFormationIcon(LineFormationIcon, Style->IconFormLine);
	ApplyFormationIcon(SquareFormationIcon, Style->IconFormSquare);
	ApplyFormationIcon(CircleFormationIcon, Style->IconFormCircle);
}

void UIFSquadCommandBarWidget::ApplyFormationButtonVisual(
	UBorder* Frame,
	UBorder* Outline,
	UImage* Icon,
	UTextBlock* Label,
	bool bActive) const
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(Frame))
	{
		Frame->SetBrush(Style->MakeRoundedBrush(bActive ? Style->SurfaceSelectedWash : Style->SurfaceIronElevated, FLinearColor::Transparent));
	}
	if (IsValid(Outline))
	{
		Outline->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, bActive ? Style->ModeActiveUnderlineColor : Style->BorderIronSubtle));
	}
	if (IsValid(Icon))
	{
		Icon->SetColorAndOpacity(bActive ? Style->ModeActiveUnderlineColor : FLinearColor::White);
	}
	if (IsValid(Label))
	{
		Label->SetColorAndOpacity(FSlateColor(bActive ? Style->ModeActiveUnderlineColor : Style->TextStoneSecondary));
	}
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

#undef LOCTEXT_NAMESPACE
