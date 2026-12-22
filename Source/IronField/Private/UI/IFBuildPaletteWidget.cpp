#include "UI/IFBuildPaletteWidget.h"

#include "Castle/IFStructureDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "UI/IFBuildCardWidget.h"
#include "UI/IFUIStyleDataAsset.h"

namespace
{
	constexpr int32 ShelfColumns = 4;

	// Dock order: Keep first so the top row reads Keep / Wall / Bastion / Gate.
	constexpr EIFStructureType DockOrder[] = {
		EIFStructureType::Keep,
		EIFStructureType::WallSegment,
		EIFStructureType::WallCorner,
		EIFStructureType::Gate,
		EIFStructureType::GuardTower,
		EIFStructureType::WallStairs,
		EIFStructureType::Barracks,
		EIFStructureType::Farm,
		EIFStructureType::GoldMine
	};
}

void UIFBuildPaletteWidget::PopulateFromBuildables(
	const TArray<TObjectPtr<UIFStructureDataAsset>>& Buildables,
	const UIFUIStyleDataAsset* StyleAsset)
{
	CachedStyle = StyleAsset;

	if (!IsValid(CardsGrid) || !BuildCardClass)
	{
		return;
	}

	ApplyShelfVisuals();

	TArray<TObjectPtr<UIFStructureDataAsset>> Ordered;
	Ordered.Reserve(Buildables.Num());
	for (const TObjectPtr<UIFStructureDataAsset>& AssetPtr : Buildables)
	{
		if (IsValid(AssetPtr))
		{
			Ordered.Add(AssetPtr);
		}
	}
	Ordered.Sort([](const UIFStructureDataAsset& A, const UIFStructureDataAsset& B)
	{
		return GetDockOrderRank(A.StructureType) < GetDockOrderRank(B.StructureType);
	});

	// Skip redundant rebuilds across duplicate binds and repeated Tab toggles.
	if (DoesOrderedListMatch(Ordered))
	{
		RefreshAffordability();
		return;
	}

	CardsGrid->ClearChildren();
	SpawnedCards.Reset();
	PopulatedAssets.Reset();

	for (int32 Index = 0; Index < Ordered.Num(); ++Index)
	{
		UIFStructureDataAsset* const Data = Ordered[Index].Get();
		UIFBuildCardWidget* const Card = CreateWidget<UIFBuildCardWidget>(this, BuildCardClass);
		if (!IsValid(Card))
		{
			continue;
		}

		Card->SetupCard(Data, StyleAsset);
		Card->OnCardClicked.BindUObject(this, &UIFBuildPaletteWidget::HandleCardClicked);

		if (UUniformGridSlot* const CardSlot = CardsGrid->AddChildToUniformGrid(Card, Index / ShelfColumns, Index % ShelfColumns))
		{
			CardSlot->SetHorizontalAlignment(HAlign_Fill);
			CardSlot->SetVerticalAlignment(VAlign_Fill);
		}

		SpawnedCards.Add(Card);
		PopulatedAssets.Add(Data);
	}

	RefreshAffordability();
}

void UIFBuildPaletteWidget::UpdateActiveStructure(bool bIsPlacementActive, const UIFStructureDataAsset* ActiveData)
{
	const bool bHasActive = bIsPlacementActive && IsValid(ActiveData);
	for (UIFBuildCardWidget* const Card : SpawnedCards)
	{
		if (IsValid(Card))
		{
			Card->SetSelectedState(bHasActive && Card->GetStructureData() == ActiveData);
		}
	}

	if (!bHasActive)
	{
		HidePlacementVerdict();
	}
}

void UIFBuildPaletteWidget::RefreshAffordability()
{
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return;
	}

	const int32 BalanceSupplies = Economy->GetBalance(IFTeamIds::TeamA, EIFResourceType::Supplies);
	const int32 BalancePower = Economy->GetBalance(IFTeamIds::TeamA, EIFResourceType::Power);

	for (UIFBuildCardWidget* const Card : SpawnedCards)
	{
		if (!IsValid(Card))
		{
			continue;
		}

		const FIFResourceBundle Cost = ResolveCardPreviewCost(Card->GetStructureData());
		const int32 SuppliesShortfall = FMath::Max(0, Cost.Supplies - BalanceSupplies);
		const int32 PowerShortfall = FMath::Max(0, Cost.Power - BalancePower);
		Card->SetAffordability(SuppliesShortfall == 0 && PowerShortfall == 0, SuppliesShortfall, PowerShortfall);
	}
}

void UIFBuildPaletteWidget::ShowPlacementVerdict(const FText& VerdictText, bool bIsValidPlacement)
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(VerdictPillBorder))
	{
		const FLinearColor Fill = bIsValidPlacement ? Style->StateValidSageFill : Style->StateInvalidTerracottaFill;
		const FLinearColor Outline = bIsValidPlacement ? Style->StateValidSageBorder : Style->StateInvalidTerracottaBorder;
		VerdictPillBorder->SetBrush(Style->MakeRoundedBrush(Fill, Outline));
		VerdictPillBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (IsValid(VerdictPillOutline))
	{
		VerdictPillOutline->SetBrush(Style->MakeRoundedBrush(Style->SurfaceIronDeep, bIsValidPlacement
			? Style->StateValidSageBorder
			: Style->StateInvalidTerracottaBorder));
	}
	if (IsValid(VerdictPillText))
	{
		VerdictPillText->SetText(VerdictText);
		VerdictPillText->SetColorAndOpacity(FSlateColor(bIsValidPlacement ? Style->StateValidSageText : Style->StateInvalidTerracottaText));
		VerdictPillText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 80));
	}
}

void UIFBuildPaletteWidget::HidePlacementVerdict()
{
	if (IsValid(VerdictPillBorder))
	{
		VerdictPillBorder->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFBuildPaletteWidget::HandleCardClicked(UIFStructureDataAsset* StructureData)
{
	OnStructureSelected.ExecuteIfBound(StructureData);
}

void UIFBuildPaletteWidget::ApplyShelfVisuals()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(PaletteFrameBorder))
	{
		PaletteFrameBorder->SetBrush(Style->MakeRoundedBrush(Style->SurfaceShelfFill, Style->BorderIronSubtle));
	}
}

FIFResourceBundle UIFBuildPaletteWidget::ResolveCardPreviewCost(const UIFStructureDataAsset* Data) const
{
	FIFResourceBundle Cost;
	if (!IsValid(Data))
	{
		return Cost;
	}

	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return Data->BuildCost;
	}

	Cost = Economy->ResolveStructureCost(Data->StructureType, Data);

	// A Gate replaces a snapped wall segment, so preview it against the credited net cost.
	if (Data->StructureType == EIFStructureType::Gate)
	{
		const UIFStructureDataAsset* WallData = nullptr;
		for (const TWeakObjectPtr<UIFStructureDataAsset>& PopulatedAsset : PopulatedAssets)
		{
			if (UIFStructureDataAsset* const ResolvedAsset = PopulatedAsset.Get();
				IsValid(ResolvedAsset) && ResolvedAsset->StructureType == EIFStructureType::WallSegment)
			{
				WallData = ResolvedAsset;
				break;
			}
		}

		if (IsValid(WallData))
		{
			const FIFResourceBundle WallCost = Economy->ResolveStructureCost(EIFStructureType::WallSegment, WallData);
			Cost.Supplies = FMath::Max(0, Cost.Supplies - WallCost.Supplies);
			Cost.Power = FMath::Max(0, Cost.Power - WallCost.Power);
		}
	}

	return Cost;
}

int32 UIFBuildPaletteWidget::GetDockOrderRank(EIFStructureType StructureType)
{
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(DockOrder); ++Index)
	{
		if (DockOrder[Index] == StructureType)
		{
			return Index;
		}
	}
	return UE_ARRAY_COUNT(DockOrder);
}

bool UIFBuildPaletteWidget::DoesOrderedListMatch(const TArray<TObjectPtr<UIFStructureDataAsset>>& Ordered) const
{
	if (Ordered.Num() != PopulatedAssets.Num() || Ordered.Num() == 0)
	{
		return false;
	}

	for (int32 Index = 0; Index < Ordered.Num(); ++Index)
	{
		if (PopulatedAssets[Index].Get() != Ordered[Index].Get())
		{
			return false;
		}
	}
	return true;
}
