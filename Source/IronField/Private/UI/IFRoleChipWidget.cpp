#include "UI/IFRoleChipWidget.h"
#define LOCTEXT_NAMESPACE "IronFieldUI"

#include "Character/IFUnitCharacter.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFRoleChipWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);
	if (IsValid(ChipButton))
	{
		// HUD buttons are authored with IsFocusable=false in UMG Designer so mouse-down + drag-off never traps Slate keyboard focus.
		ChipButton->SetClickMethod(EButtonClickMethod::DownAndUp);
		ChipButton->OnClicked.AddUniqueDynamic(this, &UIFRoleChipWidget::HandleClicked);
	}

	RefreshVisuals();
}

void UIFRoleChipWidget::NativeDestruct()
{
	if (IsValid(ChipButton))
	{
		ChipButton->OnClicked.RemoveDynamic(this, &UIFRoleChipWidget::HandleClicked);
	}
	Super::NativeDestruct();
}

void UIFRoleChipWidget::SetupChip(EIFUnitRole InRole, const UIFUIStyleDataAsset* InStyle)
{
	Role = InRole;
	CachedStyle = InStyle;

	if (IsValid(RoleLabel))
	{
		FText Label;
		switch (Role)
		{
		case EIFUnitRole::Melee:      Label = NSLOCTEXT("IronFieldTactical", "RoleSoldier", "Soldier"); break;
		case EIFUnitRole::Ranged:     Label = NSLOCTEXT("IronFieldTactical", "RoleMarksman", "Marksman"); break;
		case EIFUnitRole::HeavyMelee: Label = NSLOCTEXT("IronFieldTactical", "RoleBrute", "Brute"); break;
		case EIFUnitRole::Siege:        Label = NSLOCTEXT("IronFieldTactical", "RoleSiege", "Siege"); break;
		case EIFUnitRole::Worker:       Label = NSLOCTEXT("IronFieldTactical", "RoleWorker", "Worker"); break;
		case EIFUnitRole::BatteringRam: Label = NSLOCTEXT("IronFieldTactical", "RoleBatteringRam", "Ram"); break;
		case EIFUnitRole::SiegeTower:   Label = NSLOCTEXT("IronFieldTactical", "RoleSiegeTower", "Siege Ramp"); break;
		default:                        Label = FText::GetEmpty(); break;
		}
		RoleLabel->SetText(Label);
		if (IsValid(InStyle))
		{
			RoleLabel->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 10.f, 10));
		}
	}

	if (IsValid(RoleIcon) && IsValid(InStyle))
	{
		if (UTexture2D* const IconTexture = InStyle->GetRoleIcon(Role))
		{
			RoleIcon->SetBrushFromTexture(IconTexture, false);
			RoleIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			RoleIcon->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (IsValid(CountText) && IsValid(InStyle))
	{
		CountText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
	}

	RefreshVisuals();
}

void UIFRoleChipWidget::SetCount(int32 InCount)
{
	if (Count == InCount)
	{
		return;
	}
	Count = InCount;

	if (IsValid(CountText))
	{
		CountText->SetText(FText::FromString(FString::Printf(TEXT("×%d"), Count)));
		CountText->SetVisibility(Count > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	RefreshVisuals();
}

void UIFRoleChipWidget::SetChipActive(bool bInActive)
{
	if (bIsActive == bInActive)
	{
		return;
	}
	bIsActive = bInActive;
	RefreshVisuals();
}

void UIFRoleChipWidget::HandleClicked()
{
	OnRoleSelected.ExecuteIfBound(Role);

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFRoleChipWidget::RefreshVisuals()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	const FLinearColor FillColor = bIsActive ? Style->SurfaceSelectedWash : Style->SurfaceIronElevated;
	const FLinearColor BorderColor = bIsActive ? Style->ModeActiveUnderlineColor : Style->BorderIronSubtle;
	const FLinearColor ContentTint = bIsActive ? Style->ModeActiveUnderlineColor : FLinearColor::White;

	if (IsValid(ChipFrameBorder))
	{
		ChipFrameBorder->SetBrush(Style->MakeRoundedBrush(FillColor, FLinearColor::Transparent));
	}
	if (IsValid(ChipOutlineBorder))
	{
		ChipOutlineBorder->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, BorderColor));
	}
	if (IsValid(RoleIcon))
	{
		RoleIcon->SetColorAndOpacity(ContentTint);
	}
	if (IsValid(RoleLabel))
	{
		RoleLabel->SetColorAndOpacity(FSlateColor(ContentTint));
	}
	if (IsValid(CountText))
	{
		CountText->SetColorAndOpacity(FSlateColor(Style->TextStoneSecondary));
	}
}

#undef LOCTEXT_NAMESPACE
