#include "UI/IFBuildCardWidget.h"

#include "Castle/IFStructureDataAsset.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFBuildCardWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);
	if (IsValid(CardButton))
	{
		// HUD buttons are authored with IsFocusable=false in UMG Designer so mouse-down + drag-off never traps Slate keyboard focus.
		CardButton->SetClickMethod(EButtonClickMethod::DownAndUp);
		CardButton->OnClicked.AddUniqueDynamic(this, &UIFBuildCardWidget::HandleClicked);
		CardButton->OnHovered.AddUniqueDynamic(this, &UIFBuildCardWidget::HandleHovered);
		CardButton->OnUnhovered.AddUniqueDynamic(this, &UIFBuildCardWidget::HandleUnhovered);
	}

	RefreshVisualState();
}

void UIFBuildCardWidget::NativeDestruct()
{
	if (IsValid(CardButton))
	{
		CardButton->OnClicked.RemoveDynamic(this, &UIFBuildCardWidget::HandleClicked);
		CardButton->OnHovered.RemoveDynamic(this, &UIFBuildCardWidget::HandleHovered);
		CardButton->OnUnhovered.RemoveDynamic(this, &UIFBuildCardWidget::HandleUnhovered);
	}
	Super::NativeDestruct();
}

void UIFBuildCardWidget::SetupCard(UIFStructureDataAsset* InStructureData, const UIFUIStyleDataAsset* InStyle)
{
	StructureData = InStructureData;
	CachedStyle = InStyle;

	if (IsValid(NameText))
	{
		NameText->SetText(GetConciseCardLabel(InStructureData));
		if (IsValid(InStyle))
		{
			NameText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
		}
	}

	if (IsValid(IconImage) && IsValid(InStructureData) && IsValid(InStyle))
	{
		if (UTexture2D* const IconTex = InStyle->GetStructureIcon(InStructureData->StructureType))
		{
			IconImage->SetBrushFromTexture(IconTex, false);
		}
	}

	FIFResourceBundle ResolvedCost;
	if (IsValid(InStructureData))
	{
		if (const UWorld* const World = GetWorld(); IsValid(World))
		{
			if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
			{
				ResolvedCost = Economy->ResolveStructureCost(InStructureData->StructureType, InStructureData);
			}
			else
			{
				ResolvedCost = InStructureData->BuildCost;
			}
		}
		else
		{
			ResolvedCost = InStructureData->BuildCost;
		}
	}

	if (IsValid(SuppliesCostText))
	{
		const bool bHasSupplies = ResolvedCost.Supplies > 0;
		SuppliesCostText->SetVisibility(bHasSupplies ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasSupplies)
		{
			SuppliesCostText->SetText(FText::FromString(FString::Printf(TEXT("%dG"), ResolvedCost.Supplies)));
		}
	}

	const bool bHasPower = ResolvedCost.Power > 0;
	if (IsValid(PowerCostBadge))
	{
		PowerCostBadge->SetVisibility(bHasPower ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (IsValid(PowerCostText))
	{
		PowerCostText->SetVisibility(bHasPower ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bHasPower)
		{
			PowerCostText->SetText(FText::FromString(FString::Printf(TEXT("%dP"), ResolvedCost.Power)));
		}
	}

	RefreshVisualState();
}

void UIFBuildCardWidget::SetSelectedState(bool bInSelected)
{
	if (bIsSelected == bInSelected)
	{
		return;
	}
	bIsSelected = bInSelected;
	RefreshVisualState();
}

void UIFBuildCardWidget::SetAffordability(bool bInAffordable, int32 InSuppliesShortfall, int32 InPowerShortfall)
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

void UIFBuildCardWidget::HandleClicked()
{
	if (UIFStructureDataAsset* const Data = StructureData.Get(); IsValid(Data))
	{
		OnCardClicked.ExecuteIfBound(Data);
	}

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFBuildCardWidget::HandleHovered()
{
	bIsHovered = true;
	SetRenderTranslation(FVector2D(0.f, -2.f));
	RefreshVisualState();
}

void UIFBuildCardWidget::HandleUnhovered()
{
	bIsHovered = false;
	SetRenderTranslation(FVector2D::ZeroVector);
	RefreshVisualState();
}

void UIFBuildCardWidget::RefreshVisualState()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	FLinearColor FillColor = Style->SurfaceIronElevated;
	if (bIsSelected)
	{
		FillColor = Style->SurfaceSelectedWash;
	}
	else if (!bIsAffordable)
	{
		FillColor = Style->SurfaceDisabled;
	}
	else if (bIsHovered)
	{
		FillColor = Style->SurfaceIronHover;
	}

	FLinearColor BorderColor = Style->BorderIronSubtle;
	if (bIsSelected || bIsHovered)
	{
		BorderColor = Style->ModeActiveUnderlineColor;
	}

	FLinearColor ContentTint = FLinearColor::White;
	if (bIsSelected)
	{
		ContentTint = Style->ModeActiveUnderlineColor;
	}

	// Unaffordable cards keep a legible icon/title via opacity dimming instead of a near-black tint;
	// shortfall costs stay at full opacity in red (below).
	const float ContentOpacity = (!bIsAffordable && !bIsSelected) ? 0.55f : 1.f;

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
		IconImage->SetColorAndOpacity(ContentTint);
		IconImage->SetRenderOpacity(ContentOpacity);
	}
	if (IsValid(NameText))
	{
		NameText->SetColorAndOpacity(FSlateColor(ContentTint));
		NameText->SetRenderOpacity(ContentOpacity);
	}
	if (IsValid(SuppliesCostText))
	{
		const FLinearColor SuppliesTint = (SuppliesShortfall > 0) ? Style->NetNegativeColor : ContentTint;
		SuppliesCostText->SetColorAndOpacity(FSlateColor(SuppliesTint));
		SuppliesCostText->SetRenderOpacity(1.f);
	}
	if (IsValid(PowerCostText))
	{
		const FLinearColor PowerTint = (PowerShortfall > 0) ? Style->NetNegativeColor : ContentTint;
		PowerCostText->SetColorAndOpacity(FSlateColor(PowerTint));
		PowerCostText->SetRenderOpacity(1.f);
	}

	// The exact shortfall lives in the tooltip (root + hit-testable button) instead of an
	// overflowing fourth text line inside the card; ShortfallText stays collapsed in the BP.
	FString ShortfallLabel;
	if (!bIsAffordable && SuppliesShortfall > 0)
	{
		ShortfallLabel = FString::Printf(TEXT("Need %d Gold"), SuppliesShortfall);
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

	if (IsValid(ShortfallText))
	{
		ShortfallText->SetVisibility(ESlateVisibility::Collapsed);
	}
}

FText UIFBuildCardWidget::GetConciseCardLabel(const UIFStructureDataAsset* Data)
{
	if (!IsValid(Data))
	{
		return FText::GetEmpty();
	}

	switch (Data->StructureType)
	{
	case EIFStructureType::WallSegment:    return NSLOCTEXT("IronFieldBuild", "CardWall", "Wall");
	case EIFStructureType::WallCorner:     return NSLOCTEXT("IronFieldBuild", "CardCorner", "Bastion");
	case EIFStructureType::Gate:           return NSLOCTEXT("IronFieldBuild", "CardGate", "Gate");
	case EIFStructureType::GuardTower:     return NSLOCTEXT("IronFieldBuild", "CardTower", "Tower");
	case EIFStructureType::WallStairs:     return NSLOCTEXT("IronFieldBuild", "CardStairs", "Stairs");
	case EIFStructureType::Keep:           return NSLOCTEXT("IronFieldBuild", "CardKeep", "Keep");
	case EIFStructureType::GoldMine:       return NSLOCTEXT("IronFieldBuild", "CardGoldMine", "Gold Mine");
	case EIFStructureType::PowerExtractor: return NSLOCTEXT("IronFieldBuild", "CardExtractor", "Extractor");
	case EIFStructureType::Farm:           return NSLOCTEXT("IronFieldBuild", "CardFarm", "Farm");
	case EIFStructureType::BatteringRam:   return NSLOCTEXT("IronFieldBuild", "CardBatteringRam", "Ram");
	case EIFStructureType::SiegeTower:     return NSLOCTEXT("IronFieldBuild", "CardSiegeTower", "Siege Ramp");
	case EIFStructureType::Barracks:       return NSLOCTEXT("IronFieldBuild", "CardBarracks", "Barracks");
	default:                               return Data->DisplayName;
	}
}
