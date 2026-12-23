#include "UI/IFBuildPaletteWidget.h"

#include "Castle/IFStructureDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/IFBuildCardWidget.h"
#include "UI/IFUIStyleDataAsset.h"

namespace
{
	// Dock order within Defense, Economy, and Siege tabs.
	constexpr EIFStructureType DockOrder[] = {
		EIFStructureType::Keep,
		EIFStructureType::WallSegment,
		EIFStructureType::WallCorner,
		EIFStructureType::Gate,
		EIFStructureType::GuardTower,
		EIFStructureType::WallStairs,
		EIFStructureType::Barracks,
		EIFStructureType::GoldMine,
		EIFStructureType::PowerExtractor,
		EIFStructureType::Farm,
		EIFStructureType::BatteringRam,
		EIFStructureType::SiegeTower
	};
}

void UIFBuildPaletteWidget::NativeDestruct()
{
	if (IsValid(DefenseTabButton))
	{
		DefenseTabButton->OnClicked.RemoveDynamic(this, &UIFBuildPaletteWidget::HandleDefenseTabClicked);
	}
	if (IsValid(EconomyTabButton))
	{
		EconomyTabButton->OnClicked.RemoveDynamic(this, &UIFBuildPaletteWidget::HandleEconomyTabClicked);
	}
	if (IsValid(SiegeTabButton))
	{
		SiegeTabButton->OnClicked.RemoveDynamic(this, &UIFBuildPaletteWidget::HandleSiegeTabClicked);
	}
	Super::NativeDestruct();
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
	EnsureCategoryTabs();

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
		RefreshCategoryTabVisuals();
		RefreshAffordability();
		return;
	}

	SpawnedCards.Reset();
	PopulatedAssets.Reset();

	for (UIFStructureDataAsset* const Data : Ordered)
	{
		UIFBuildCardWidget* const Card = CreateWidget<UIFBuildCardWidget>(this, BuildCardClass);
		if (!IsValid(Card))
		{
			continue;
		}

		Card->SetupCard(Data, StyleAsset);
		Card->OnCardClicked.BindUObject(this, &UIFBuildPaletteWidget::HandleCardClicked);

		SpawnedCards.Add(Card);
		PopulatedAssets.Add(Data);
	}

	RebuildVisibleCategoryRow();
	RefreshCategoryTabVisuals();
	RefreshAffordability();
}

void UIFBuildPaletteWidget::SetActiveCategory(EIFBuildCategory Category)
{
	if (ActiveCategory == Category)
	{
		return;
	}
	ActiveCategory = Category;
	RebuildVisibleCategoryRow();
	RefreshCategoryTabVisuals();
}

void UIFBuildPaletteWidget::HandleDefenseTabClicked()
{
	SetActiveCategory(EIFBuildCategory::Defense);
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFBuildPaletteWidget::HandleEconomyTabClicked()
{
	SetActiveCategory(EIFBuildCategory::Economy);
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFBuildPaletteWidget::HandleSiegeTabClicked()
{
	SetActiveCategory(EIFBuildCategory::Siege);
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UIFBuildPaletteWidget::EnsureCategoryTabs()
{
	if (bTabsInjected || !IsValid(CardsGrid))
	{
		return;
	}

	CategoryTabsRow = NewObject<UHorizontalBox>(this, TEXT("BuildCategoryTabsRow"));
	if (!IsValid(CategoryTabsRow))
	{
		return;
	}

	auto MakeTab = [this](const TCHAR* Name, const TCHAR* Text, TObjectPtr<UButton>& OutBtn, TObjectPtr<UBorder>& OutFrame, TObjectPtr<UTextBlock>& OutLabel)
	{
		OutBtn = NewObject<UButton>(this, FName(FString::Printf(TEXT("%sTabBtn"), Name)));
		OutFrame = NewObject<UBorder>(this, FName(FString::Printf(TEXT("%sTabFrame"), Name)));
		OutLabel = NewObject<UTextBlock>(this, FName(FString::Printf(TEXT("%sTabLabel"), Name)));
		if (!IsValid(OutBtn) || !IsValid(OutFrame) || !IsValid(OutLabel))
		{
			return;
		}
		OutBtn->SetClickMethod(EButtonClickMethod::DownAndUp);
		if (const UIFUIStyleDataAsset* const Style = CachedStyle.Get(); IsValid(Style))
		{
			OutBtn->SetStyle(Style->MakeInvisibleButtonStyle());
		}
		OutFrame->SetPadding(FMargin(10.f, 3.f));
		OutLabel->SetText(FText::FromString(Text));
		OutLabel->SetVisibility(ESlateVisibility::HitTestInvisible);
		OutFrame->SetContent(OutLabel);
		OutBtn->SetContent(OutFrame);

		if (UHorizontalBoxSlot* const TabSlot = CategoryTabsRow->AddChildToHorizontalBox(OutBtn))
		{
			TabSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
			TabSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	MakeTab(TEXT("Defense"), TEXT("Defense"), DefenseTabButton, DefenseTabFrame, DefenseTabLabel);
	MakeTab(TEXT("Economy"), TEXT("Economy"), EconomyTabButton, EconomyTabFrame, EconomyTabLabel);
	MakeTab(TEXT("Siege"),   TEXT("Siege"),   SiegeTabButton,   SiegeTabFrame,   SiegeTabLabel);

	if (IsValid(DefenseTabButton))
	{
		DefenseTabButton->OnClicked.AddUniqueDynamic(this, &UIFBuildPaletteWidget::HandleDefenseTabClicked);
	}
	if (IsValid(EconomyTabButton))
	{
		EconomyTabButton->OnClicked.AddUniqueDynamic(this, &UIFBuildPaletteWidget::HandleEconomyTabClicked);
	}
	if (IsValid(SiegeTabButton))
	{
		SiegeTabButton->OnClicked.AddUniqueDynamic(this, &UIFBuildPaletteWidget::HandleSiegeTabClicked);
	}

	// Safely insert CategoryTabsRow above CardsGrid without breaking existing WBP BindWidget hierarchy.
	UPanelWidget* const ParentPanel = CardsGrid->GetParent();
	if (UVerticalBox* const ParentVBox = Cast<UVerticalBox>(ParentPanel))
	{
		const int32 GridIdx = ParentVBox->GetChildIndex(CardsGrid);
		TArray<UWidget*> SavedChildren;
		for (int32 i = GridIdx; i < ParentVBox->GetChildrenCount(); ++i)
		{
			SavedChildren.Add(ParentVBox->GetChildAt(i));
		}
		for (UWidget* const Child : SavedChildren)
		{
			ParentVBox->RemoveChild(Child);
		}
		if (UVerticalBoxSlot* const TabsSlot = ParentVBox->AddChildToVerticalBox(CategoryTabsRow))
		{
			TabsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}
		for (UWidget* const Child : SavedChildren)
		{
			ParentVBox->AddChildToVerticalBox(Child);
		}
	}
	else if (IsValid(PaletteFrameBorder) && PaletteFrameBorder->GetContent() == CardsGrid)
	{
		UVerticalBox* const WrapperBox = NewObject<UVerticalBox>(this, TEXT("PaletteTabsWrapper"));
		if (IsValid(WrapperBox))
		{
			PaletteFrameBorder->SetContent(WrapperBox);
			if (UVerticalBoxSlot* const TabsSlot = WrapperBox->AddChildToVerticalBox(CategoryTabsRow))
			{
				TabsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
			}
			WrapperBox->AddChildToVerticalBox(CardsGrid);
		}
	}

	bTabsInjected = true;
	RefreshCategoryTabVisuals();
}

void UIFBuildPaletteWidget::RebuildVisibleCategoryRow()
{
	if (!IsValid(CardsGrid))
	{
		return;
	}

	CardsGrid->ClearChildren();
	int32 Col = 0;
	for (UIFBuildCardWidget* const Card : SpawnedCards)
	{
		if (!IsValid(Card))
		{
			continue;
		}
		const UIFStructureDataAsset* const Data = Card->GetStructureData();
		if (!IsValid(Data) || GetStructureCategory(Data->StructureType) != ActiveCategory)
		{
			Card->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}

		Card->SetVisibility(ESlateVisibility::Visible);
		if (UUniformGridSlot* const CardSlot = CardsGrid->AddChildToUniformGrid(Card, 0, Col))
		{
			CardSlot->SetHorizontalAlignment(HAlign_Fill);
			CardSlot->SetVerticalAlignment(VAlign_Fill);
		}
		++Col;
	}
}

void UIFBuildPaletteWidget::RefreshCategoryTabVisuals() const
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	auto StyleTab = [Style](UButton* Btn, UBorder* Frame, UTextBlock* Label, bool bActive)
	{
		if (IsValid(Btn))
		{
			Btn->SetStyle(Style->MakeInvisibleButtonStyle());
		}
		if (IsValid(Frame))
		{
			Frame->SetBrush(Style->MakeRoundedBrush(
				bActive ? Style->SurfaceSelectedWash : Style->SurfaceIronElevated,
				bActive ? Style->ModeActiveUnderlineColor : Style->BorderIronSubtle));
		}
		if (IsValid(Label))
		{
			Label->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 10));
			Label->SetColorAndOpacity(FSlateColor(bActive ? Style->ModeActiveUnderlineColor : Style->TextStoneSecondary));
		}
	};

	StyleTab(DefenseTabButton, DefenseTabFrame, DefenseTabLabel, ActiveCategory == EIFBuildCategory::Defense);
	StyleTab(EconomyTabButton, EconomyTabFrame, EconomyTabLabel, ActiveCategory == EIFBuildCategory::Economy);
	StyleTab(SiegeTabButton,   SiegeTabFrame,   SiegeTabLabel,   ActiveCategory == EIFBuildCategory::Siege);
}

EIFBuildCategory UIFBuildPaletteWidget::GetStructureCategory(EIFStructureType StructureType)
{
	switch (StructureType)
	{
	case EIFStructureType::Barracks:
	case EIFStructureType::GoldMine:
	case EIFStructureType::PowerExtractor:
	case EIFStructureType::Farm:
		return EIFBuildCategory::Economy;
	case EIFStructureType::BatteringRam:
	case EIFStructureType::SiegeTower:
		return EIFBuildCategory::Siege;
	default:
		return EIFBuildCategory::Defense;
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
	const int32 BalanceFood = Economy->GetBalance(IFTeamIds::TeamA, EIFResourceType::Food);

	for (UIFBuildCardWidget* const Card : SpawnedCards)
	{
		if (!IsValid(Card))
		{
			continue;
		}

		const FIFResourceBundle Cost = ResolveCardPreviewCost(Card->GetStructureData());
		const int32 SuppliesShortfall = FMath::Max(0, Cost.Supplies - BalanceSupplies);
		const int32 PowerShortfall = FMath::Max(0, Cost.Power - BalancePower);
		const int32 FoodShortfall = FMath::Max(0, Cost.Food - BalanceFood);
		Card->SetAffordability(SuppliesShortfall == 0 && PowerShortfall == 0 && FoodShortfall == 0, SuppliesShortfall, PowerShortfall);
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
			Cost.Food = FMath::Max(0, Cost.Food - WallCost.Food);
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
