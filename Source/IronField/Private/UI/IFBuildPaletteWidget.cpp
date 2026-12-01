#include "UI/IFBuildPaletteWidget.h"

#include "Castle/IFStructureDataAsset.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Spacer.h"
#include "UI/IFBuildCardWidget.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFBuildPaletteWidget::PopulateFromBuildables(
	const TArray<TObjectPtr<UIFStructureDataAsset>>& Buildables,
	const UIFUIStyleDataAsset* StyleAsset)
{
	if (!IsValid(CardsRow) || !BuildCardClass)
	{
		return;
	}

	// Skip redundant rebuilds across duplicate binds and repeated Tab toggles.
	if (DoesPopulatedListMatch(Buildables))
	{
		return;
	}

	CardsRow->ClearChildren();
	SpawnedCards.Reset();
	PopulatedAssets.Reset();

	for (const TObjectPtr<UIFStructureDataAsset>& AssetPtr : Buildables)
	{
		UIFStructureDataAsset* const Data = AssetPtr.Get();
		if (!IsValid(Data))
		{
			continue;
		}

		if (!SpawnedCards.IsEmpty())
		{
			USpacer* const Gap = NewObject<USpacer>(this);
			Gap->SetSize(FVector2D(6.f, 1.f));
			CardsRow->AddChildToHorizontalBox(Gap);
		}

		UIFBuildCardWidget* const Card = CreateWidget<UIFBuildCardWidget>(this, BuildCardClass);
		if (!IsValid(Card))
		{
			continue;
		}

		Card->SetupCard(Data, StyleAsset);
		Card->OnCardClicked.BindUObject(this, &UIFBuildPaletteWidget::HandleCardClicked);

		if (UHorizontalBoxSlot* const CardSlot = CardsRow->AddChildToHorizontalBox(Card))
		{
			CardSlot->SetVerticalAlignment(VAlign_Center);
		}

		SpawnedCards.Add(Card);
		PopulatedAssets.Add(Data);
	}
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
}

void UIFBuildPaletteWidget::HandleCardClicked(UIFStructureDataAsset* StructureData)
{
	OnStructureSelected.ExecuteIfBound(StructureData);
}

bool UIFBuildPaletteWidget::DoesPopulatedListMatch(const TArray<TObjectPtr<UIFStructureDataAsset>>& Buildables) const
{
	int32 ValidCount = 0;
	for (const TObjectPtr<UIFStructureDataAsset>& Ptr : Buildables)
	{
		if (IsValid(Ptr))
		{
			++ValidCount;
		}
	}

	if (ValidCount != PopulatedAssets.Num() || ValidCount == 0)
	{
		return false;
	}

	int32 Index = 0;
	for (const TObjectPtr<UIFStructureDataAsset>& Ptr : Buildables)
	{
		if (!IsValid(Ptr))
		{
			continue;
		}
		if (!PopulatedAssets.IsValidIndex(Index) || PopulatedAssets[Index].Get() != Ptr.Get())
		{
			return false;
		}
		++Index;
	}
	return true;
}
