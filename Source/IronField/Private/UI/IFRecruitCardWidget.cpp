#include "UI/IFRecruitCardWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFRecruitCardWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);
	if (IsValid(CardButton))
	{
		// HUD buttons stay non-focusable so clicks never steal tactical keyboard focus.
		CardButton->SetClickMethod(EButtonClickMethod::DownAndUp);
		CardButton->OnClicked.AddUniqueDynamic(this, &UIFRecruitCardWidget::HandleClicked);
		CardButton->OnHovered.AddUniqueDynamic(this, &UIFRecruitCardWidget::HandleHovered);
		CardButton->OnUnhovered.AddUniqueDynamic(this, &UIFRecruitCardWidget::HandleUnhovered);
	}

	RefreshVisualState();
}

void UIFRecruitCardWidget::NativeDestruct()
{
	if (IsValid(CardButton))
	{
		CardButton->OnClicked.RemoveDynamic(this, &UIFRecruitCardWidget::HandleClicked);
		CardButton->OnHovered.RemoveDynamic(this, &UIFRecruitCardWidget::HandleHovered);
		CardButton->OnUnhovered.RemoveDynamic(this, &UIFRecruitCardWidget::HandleUnhovered);
	}
	Super::NativeDestruct();
}

void UIFRecruitCardWidget::SetupCard(const FIFUnitProductionDefinition& Def, const UIFUIStyleDataAsset* InStyle)
{
	UnitId = Def.UnitId;
	CachedStyle = InStyle;

	if (IsValid(NameText))
	{
		const FText CardTitle = Def.DisplayName.IsEmpty()
			? FText::FromName(Def.UnitId)
			: Def.DisplayName;
		NameText->SetText(CardTitle);
		if (IsValid(InStyle))
		{
			NameText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
		}
	}

	if (IsValid(IconImage) && IsValid(InStyle))
	{
		if (UTexture2D* const RoleIcon = InStyle->GetRoleIcon(Def.UnitRole); IsValid(RoleIcon))
		{
			IconImage->SetBrushFromTexture(RoleIcon, false);
			IconImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (IsValid(SuppliesCostText))
	{
		const bool bHasSupplies = Def.Cost.Supplies > 0;
		SuppliesCostText->SetVisibility(bHasSupplies ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasSupplies)
		{
			SuppliesCostText->SetText(FText::FromString(FString::Printf(TEXT("%dS"), Def.Cost.Supplies)));
			if (IsValid(InStyle))
			{
				SuppliesCostText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
			}
		}
	}

	const bool bHasPower = Def.Cost.Power > 0;
	if (IsValid(PowerCostBadge))
	{
		PowerCostBadge->SetVisibility(bHasPower ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (IsValid(PowerCostText))
	{
		PowerCostText->SetVisibility(bHasPower ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasPower)
		{
			PowerCostText->SetText(FText::FromString(FString::Printf(TEXT("%dP"), Def.Cost.Power)));
			if (IsValid(InStyle))
			{
				PowerCostText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
			}
		}
	}

	RefreshVisualState();
}

void UIFRecruitCardWidget::SetAffordability(bool bInAffordable, int32 InSuppliesShortfall, int32 InPowerShortfall)
{
	if (bIsAffordable == bInAffordable && SuppliesShortfall == InSuppliesShortfall && PowerShortfall == InPowerShortfall)
	{
		return;
	}
	bIsAffordable = bInAffordable;
	SuppliesShortfall = InSuppliesShortfall;
	PowerShortfall = InPowerShortfall;
	RefreshVisualState();
}

void UIFRecruitCardWidget::HandleClicked()
{
	if (!UnitId.IsNone())
	{
		OnRecruitCardClicked.ExecuteIfBound(UnitId);
	}

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFRecruitCardWidget::HandleHovered()
{
	bIsHovered = true;
	SetRenderTranslation(FVector2D(0.f, -2.f));
	RefreshVisualState();
}

void UIFRecruitCardWidget::HandleUnhovered()
{
	bIsHovered = false;
	SetRenderTranslation(FVector2D::ZeroVector);
	RefreshVisualState();
}

void UIFRecruitCardWidget::RefreshVisualState()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	FLinearColor FillColor = Style->SurfaceIronElevated;
	if (!bIsAffordable)
	{
		FillColor = Style->SurfaceDisabled;
	}
	else if (bIsHovered)
	{
		FillColor = Style->SurfaceIronHover;
	}

	const FLinearColor BorderColor = bIsHovered ? Style->ModeActiveUnderlineColor : Style->BorderIronSubtle;
	const float ContentOpacity = bIsAffordable ? 1.f : 0.55f;

	if (IsValid(CardFrameBorder))
	{
		CardFrameBorder->SetBrush(Style->MakeRoundedBrush(FillColor, FLinearColor::Transparent));
	}
	if (IsValid(CardOutlineBorder))
	{
		CardOutlineBorder->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, BorderColor));
	}
	if (IsValid(IconImage))
	{
		IconImage->SetColorAndOpacity(FLinearColor::White);
		IconImage->SetRenderOpacity(ContentOpacity);
	}
	if (IsValid(NameText))
	{
		NameText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		NameText->SetRenderOpacity(ContentOpacity);
	}
	if (IsValid(SuppliesCostText))
	{
		SuppliesCostText->SetColorAndOpacity(FSlateColor(
			SuppliesShortfall > 0 ? Style->NetNegativeColor : FLinearColor::White));
		SuppliesCostText->SetRenderOpacity(1.f);
	}
	if (IsValid(PowerCostText))
	{
		PowerCostText->SetColorAndOpacity(FSlateColor(
			PowerShortfall > 0 ? Style->NetNegativeColor : FLinearColor::White));
		PowerCostText->SetRenderOpacity(1.f);
	}

	FString ShortfallLabel;
	if (!bIsAffordable && SuppliesShortfall > 0)
	{
		ShortfallLabel = FString::Printf(TEXT("Need %d Supplies"), SuppliesShortfall);
	}
	if (!bIsAffordable && PowerShortfall > 0)
	{
		if (!ShortfallLabel.IsEmpty())
		{
			ShortfallLabel.Append(TEXT(", "));
		}
		ShortfallLabel.Append(FString::Printf(TEXT("Need %d Power"), PowerShortfall));
	}

	const FText TooltipText = ShortfallLabel.IsEmpty() ? FText::GetEmpty() : FText::FromString(ShortfallLabel);
	SetToolTipText(TooltipText);
	if (IsValid(CardButton))
	{
		CardButton->SetToolTipText(TooltipText);
	}
}
