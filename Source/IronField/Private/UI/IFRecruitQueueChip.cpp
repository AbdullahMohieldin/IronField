#include "UI/IFRecruitQueueChip.h"
#define LOCTEXT_NAMESPACE "IronFieldUI"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFRecruitQueueChip::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);
	if (IsValid(ChipButton))
	{
		// HUD buttons are authored with IsFocusable=false in UMG Designer so mouse-down + drag-off never traps Slate keyboard focus.
		ChipButton->SetClickMethod(EButtonClickMethod::DownAndUp);
		ChipButton->OnClicked.AddUniqueDynamic(this, &UIFRecruitQueueChip::HandleClicked);
		ChipButton->SetToolTipText(LOCTEXT("CancelQueuedRecruit", "Cancel this queued unit for a full refund"));
	}

	RefreshVisuals();
}

void UIFRecruitQueueChip::NativeDestruct()
{
	if (IsValid(ChipButton))
	{
		ChipButton->OnClicked.RemoveDynamic(this, &UIFRecruitQueueChip::HandleClicked);
	}
	Super::NativeDestruct();
}

void UIFRecruitQueueChip::SetupChip(int32 InEntryId, const FText& UnitName, UTexture2D* IconTexture, const UIFUIStyleDataAsset* InStyle)
{
	EntryId = InEntryId;
	CachedStyle = InStyle;

	if (IsValid(UnitLabel))
	{
		UnitLabel->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (IsValid(ChipButton))
	{
		ChipButton->SetToolTipText(FText::FromString(FString::Printf(
			TEXT("%s — Click to cancel (full refund)"), *UnitName.ToString())));
	}

	if (IsValid(UnitIcon))
	{
		if (IsValid(IconTexture))
		{
			UnitIcon->SetBrushFromTexture(IconTexture, false);
			UnitIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			UnitIcon->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	RefreshVisuals();
}

void UIFRecruitQueueChip::HandleClicked()
{
	OnChipCancel.ExecuteIfBound(EntryId);

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFRecruitQueueChip::RefreshVisuals()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(ChipFrameBorder))
	{
		ChipFrameBorder->SetBrush(Style->MakeRoundedBrush(Style->SurfaceIronElevated, FLinearColor::Transparent));
	}
	if (IsValid(ChipOutlineBorder))
	{
		ChipOutlineBorder->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, Style->BorderIronSubtle));
	}
	if (IsValid(UnitIcon))
	{
		UnitIcon->SetColorAndOpacity(FLinearColor::White);
	}
	if (IsValid(UnitLabel))
	{
		UnitLabel->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
		UnitLabel->SetColorAndOpacity(FLinearColor::White);
	}
	if (IsValid(CancelText))
	{
		CancelText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 12.f, 0));
		CancelText->SetColorAndOpacity(FSlateColor(Style->StateInvalidTerracottaText));
	}
}

#undef LOCTEXT_NAMESPACE
