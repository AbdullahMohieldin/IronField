#include "UI/IFResourceBarWidget.h"

#include "Combat/IFTeamTypes.h"
#include "Components/TextBlock.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

void UIFResourceBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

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
		EIFResourceType::Power
	};

	for (const EIFResourceType Type : Types)
	{
		ApplyBalanceText(Type, Economy->GetBalance(ObservedTeamId, Type));
		ApplyNetText(Type, Economy->GetNetPerCycle(ObservedTeamId, Type));
	}
	ApplyStarvationVisuals(Economy->IsTeamStarving(ObservedTeamId));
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

	ApplyNetText(ResourceType, NetPerCycle);
}

void UIFResourceBarWidget::HandleTeamStarvationChanged(uint8 TeamId, bool bIsStarving)
{
	if (TeamId != ObservedTeamId)
	{
		return;
	}

	if (const UIFEconomySubsystem* const Economy = BoundEconomySubsystem.Get(); IsValid(Economy))
	{
		ApplyNetText(EIFResourceType::Supplies, Economy->GetNetPerCycle(ObservedTeamId, EIFResourceType::Supplies));
	}
	ApplyStarvationVisuals(bIsStarving);
}

void UIFResourceBarWidget::ApplyStarvationVisuals(bool bIsStarving)
{
	if (IsValid(SuppliesNetText))
	{
		SuppliesNetText->SetColorAndOpacity(FSlateColor(
			bIsStarving ? FLinearColor(0.95f, 0.22f, 0.18f, 1.f) : FLinearColor::White));
	}
	if (IsValid(StarvationWarningText))
	{
		StarvationWarningText->SetText(bIsStarving
			? FText::FromString(TEXT("STARVING: Healing halted, -20% damage/speed"))
			: FText::GetEmpty());
		StarvationWarningText->SetVisibility(bIsStarving ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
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
	default: break;
	}

	if (IsValid(TargetText))
	{
		TargetText->SetText(FText::AsNumber(Value));
	}
}

void UIFResourceBarWidget::ApplyNetText(EIFResourceType ResourceType, int32 NetValue)
{
	UTextBlock* TargetText = nullptr;
	switch (ResourceType)
	{
	case EIFResourceType::Supplies: TargetText = SuppliesNetText; break;
	case EIFResourceType::Power:    TargetText = PowerNetText; break;
	default: break;
	}

	if (IsValid(TargetText))
	{
		FString Formatted = (NetValue >= 0)
			? FString::Printf(TEXT("+%d"), NetValue)
			: FString::Printf(TEXT("%d"), NetValue);
		if (ResourceType == EIFResourceType::Supplies)
		{
			if (const UIFEconomySubsystem* const Economy = BoundEconomySubsystem.Get();
				IsValid(Economy) && Economy->IsTeamStarving(ObservedTeamId))
			{
				Formatted += TEXT(" [STARVING]");
			}
		}
		TargetText->SetText(FText::FromString(Formatted));
	}
}
