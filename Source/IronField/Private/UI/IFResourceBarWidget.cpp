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
		EIFResourceType::Wood,
		EIFResourceType::Stone,
		EIFResourceType::Gold,
		EIFResourceType::Food
	};

	for (const EIFResourceType Type : Types)
	{
		ApplyBalanceText(Type, Economy->GetBalance(ObservedTeamId, Type));
		ApplyNetText(Type, Economy->GetNetPerCycle(ObservedTeamId, Type));
	}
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
	case EIFResourceType::Wood:  TargetText = WoodValueText; break;
	case EIFResourceType::Stone: TargetText = StoneValueText; break;
	case EIFResourceType::Gold:  TargetText = GoldValueText; break;
	case EIFResourceType::Food:  TargetText = FoodValueText; break;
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
	case EIFResourceType::Wood:  TargetText = WoodNetText; break;
	case EIFResourceType::Stone: TargetText = StoneNetText; break;
	case EIFResourceType::Gold:  TargetText = GoldNetText; break;
	case EIFResourceType::Food:  TargetText = FoodNetText; break;
	default: break;
	}

	if (IsValid(TargetText))
	{
		const FString Formatted = (NetValue >= 0)
			? FString::Printf(TEXT("+%d"), NetValue)
			: FString::Printf(TEXT("%d"), NetValue);
		TargetText->SetText(FText::FromString(Formatted));
	}
}
