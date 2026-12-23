#include "UI/IFResourceBarWidget.h"

#include "Combat/IFTeamTypes.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UI/IFUIStyleDataAsset.h"

#define LOCTEXT_NAMESPACE "IronFieldUI"

void UIFResourceBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(StyleAsset))
	{
		if (IsValid(SuppliesIcon) && IsValid(StyleAsset->IconResSupplies))
		{
			SuppliesIcon->SetBrushFromTexture(StyleAsset->IconResSupplies);
		}
		if (IsValid(PowerIcon) && IsValid(StyleAsset->IconResPower))
		{
			PowerIcon->SetBrushFromTexture(StyleAsset->IconResPower);
		}
		if (IsValid(FoodIcon) && IsValid(StyleAsset->IconResFood))
		{
			FoodIcon->SetBrushFromTexture(StyleAsset->IconResFood);
		}
		if (IsValid(StarvationIcon) && IsValid(StyleAsset->IconStarvationWarning))
		{
			StarvationIcon->SetBrushFromTexture(StyleAsset->IconStarvationWarning);
			if (IsValid(StyleAsset))
			{
				StarvationIcon->SetBrushTintColor(FSlateColor(StyleAsset->StarvationWarningColor));
			}
		}
	}

	ObservedTeamId = ResolveLocalTeamId();

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			BoundEconomySubsystem = Economy;
			Economy->OnResourceBalanceChanged.AddUniqueDynamic(this, &UIFResourceBarWidget::HandleResourceBalanceChanged);
			Economy->OnResourceNetChanged.AddUniqueDynamic(this, &UIFResourceBarWidget::HandleResourceNetChanged);
			Economy->OnTeamStarvationChanged.AddUniqueDynamic(this, &UIFResourceBarWidget::HandleTeamStarvationChanged);
		}
	}

	RefreshAllResources();
}

void UIFResourceBarWidget::NativeDestruct()
{
	if (UIFEconomySubsystem* const Economy = BoundEconomySubsystem.Get(); IsValid(Economy))
	{
		Economy->OnResourceBalanceChanged.RemoveDynamic(this, &UIFResourceBarWidget::HandleResourceBalanceChanged);
		Economy->OnResourceNetChanged.RemoveDynamic(this, &UIFResourceBarWidget::HandleResourceNetChanged);
		Economy->OnTeamStarvationChanged.RemoveDynamic(this, &UIFResourceBarWidget::HandleTeamStarvationChanged);
	}
	BoundEconomySubsystem.Reset();

	Super::NativeDestruct();
}

void UIFResourceBarWidget::RefreshAllResources()
{
	const UIFEconomySubsystem* const Economy = BoundEconomySubsystem.Get();
	if (!IsValid(Economy))
	{
		return;
	}

	constexpr EIFResourceType Types[] =
	{
		EIFResourceType::Supplies,
		EIFResourceType::Power,
		EIFResourceType::Food
	};

	const bool bStarving = Economy->IsTeamStarving(ObservedTeamId);
	for (const EIFResourceType Type : Types)
	{
		ApplyBalanceText(Type, Economy->GetBalance(ObservedTeamId, Type));
		ApplyNetText(Type, Economy->GetNetPerCycle(ObservedTeamId, Type), Type == EIFResourceType::Food && bStarving);
	}
	ApplyStarvationVisuals(bStarving);
}

int32 UIFResourceBarWidget::GetDisplayedBalance(EIFResourceType ResourceType) const
{
	return CachedDisplayedBalances.GetAmount(ResourceType);
}

void UIFResourceBarWidget::HandleResourceBalanceChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NewBalance, int32)
{
	if (TeamId != ObservedTeamId)
	{
		return;
	}

	ApplyBalanceText(ResourceType, NewBalance);
}

void UIFResourceBarWidget::HandleResourceNetChanged(uint8 TeamId, EIFResourceType ResourceType, int32 NetPerCycle)
{
	if (TeamId != ObservedTeamId)
	{
		return;
	}

	const bool bStarving = ResourceType == EIFResourceType::Food && bCachedStarving;
	ApplyNetText(ResourceType, NetPerCycle, bStarving);
}

void UIFResourceBarWidget::HandleTeamStarvationChanged(uint8 TeamId, bool bIsStarving)
{
	if (TeamId != ObservedTeamId)
	{
		return;
	}

	if (const UIFEconomySubsystem* const Economy = BoundEconomySubsystem.Get(); IsValid(Economy))
	{
		ApplyNetText(EIFResourceType::Food, Economy->GetNetPerCycle(ObservedTeamId, EIFResourceType::Food), bIsStarving);
	}
	ApplyStarvationVisuals(bIsStarving);
}

void UIFResourceBarWidget::ApplyStarvationVisuals(bool bIsStarving)
{
	bCachedStarving = bIsStarving;

	if (IsValid(StarvationWarningText))
	{
		StarvationWarningText->SetText(bIsStarving
			? LOCTEXT("StarvationLine", "Starving \u00B7 Keep healing paused")
			: FText::GetEmpty());
		if (bIsStarving && IsValid(StyleAsset))
		{
			StarvationWarningText->SetColorAndOpacity(FSlateColor(StyleAsset->StarvationWarningColor));
		}
		StarvationWarningText->SetVisibility(bIsStarving ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (IsValid(StarvationIcon))
	{
		StarvationIcon->SetVisibility(bIsStarving ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	RefreshTooltips();
}

void UIFResourceBarWidget::RefreshTooltips()
{
	if (!IsValid(ResourceBarRoot))
	{
		return;
	}

	ResourceBarRoot->SetToolTipText(FText::Format(
		LOCTEXT("ResourceTooltipFmt", "Gold {0} ({1} per cycle)\nPower {2} ({3} per cycle)\nFood {4} ({5} per cycle)"),
		FText::AsNumber(CachedDisplayedBalances.GetAmount(EIFResourceType::Supplies)),
		FText::AsNumber(CachedSuppliesNet),
		FText::AsNumber(CachedDisplayedBalances.GetAmount(EIFResourceType::Power)),
		FText::AsNumber(CachedPowerNet),
		FText::AsNumber(CachedDisplayedBalances.GetAmount(EIFResourceType::Food)),
		FText::AsNumber(CachedFoodNet)));
}

uint8 UIFResourceBarWidget::ResolveLocalTeamId() const
{
	if (const APlayerController* const PC = GetOwningPlayer())
	{
		if (const APawn* const Pawn = PC->GetPawn())
		{
			const FGenericTeamId Team = IFTeamUtils::GetActorTeamId(Pawn);
			if (Team != FGenericTeamId::NoTeam)
			{
				return Team.GetId();
			}
		}
	}
	return IFTeamIds::TeamA;
}

void UIFResourceBarWidget::ApplyBalanceText(EIFResourceType ResourceType, int32 Value)
{
	CachedDisplayedBalances.SetAmount(ResourceType, Value);

	UTextBlock* TargetText = nullptr;
	switch (ResourceType)
	{
	case EIFResourceType::Supplies: TargetText = SuppliesValueText; break;
	case EIFResourceType::Power:    TargetText = PowerValueText; break;
	case EIFResourceType::Food:     TargetText = FoodValueText; break;
	default: break;
	}

	if (IsValid(TargetText))
	{
		TargetText->SetText(FText::AsNumber(Value));
	}
	RefreshTooltips();
}

void UIFResourceBarWidget::ApplyNetText(EIFResourceType ResourceType, int32 NetValue, bool bFoodStarving)
{
	if (ResourceType == EIFResourceType::Supplies)
	{
		CachedSuppliesNet = NetValue;
	}
	else if (ResourceType == EIFResourceType::Power)
	{
		CachedPowerNet = NetValue;
	}
	else if (ResourceType == EIFResourceType::Food)
	{
		CachedFoodNet = NetValue;
	}

	UTextBlock* TargetText = nullptr;
	switch (ResourceType)
	{
	case EIFResourceType::Supplies: TargetText = SuppliesNetText; break;
	case EIFResourceType::Power:    TargetText = PowerNetText; break;
	case EIFResourceType::Food:     TargetText = FoodNetText; break;
	default: break;
	}

	if (IsValid(TargetText))
	{
		TargetText->SetText(NetValue >= 0
			? FText::Format(LOCTEXT("NetPositiveFmt", "+{0}"), FText::AsNumber(NetValue))
			: FText::Format(LOCTEXT("NetNegativeFmt", "{0}"), FText::AsNumber(NetValue)));

		if (IsValid(StyleAsset))
		{
			const FLinearColor NetColor = bFoodStarving
				? StyleAsset->StarvationWarningColor
				: (NetValue >= 0 ? StyleAsset->NetPositiveColor : StyleAsset->NetNegativeColor);
			TargetText->SetColorAndOpacity(FSlateColor(NetColor));
		}
	}
	RefreshTooltips();
}

#undef LOCTEXT_NAMESPACE
