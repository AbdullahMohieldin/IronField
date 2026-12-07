#include "UI/IFBuildCardWidget.h"

#include "Castle/IFStructureDataAsset.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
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
			NameText->SetFont(InStyle->MakeSansFont(TEXT("SemiBold"), 11.f, 20));
		}
	}

	if (IsValid(IconImage) && IsValid(InStructureData) && IsValid(InStyle))
	{
		if (UTexture2D* const IconTex = InStyle->GetStructureIcon(InStructureData->StructureType))
		{
			IconImage->SetBrushFromTexture(IconTex, false);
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

	const FLinearColor FillColor = bIsSelected
		? Style->SurfaceSelectedWash
		: (bIsHovered ? Style->SurfaceIronHover : Style->SurfaceIronElevated);

	const FLinearColor BorderColor = bIsSelected
		? Style->BorderGoldActive
		: (bIsHovered ? Style->BorderBrassMuted : Style->BorderIronSubtle);

	const FLinearColor ContentTint = bIsSelected
		? Style->BorderGoldActive
		: Style->TextParchmentPrimary;

	if (IsValid(CardFrameBorder))
	{
		CardFrameBorder->SetBrush(Style->MakeFrameBrush(FillColor));
	}
	if (IsValid(CardOutlineBorder))
	{
		CardOutlineBorder->SetBrush(Style->MakeBorderBrush(BorderColor));
	}
	if (IsValid(IconImage))
	{
		IconImage->SetColorAndOpacity(ContentTint);
	}
	if (IsValid(NameText))
	{
		NameText->SetColorAndOpacity(FSlateColor(ContentTint));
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
	case EIFStructureType::WallCorner:     return NSLOCTEXT("IronFieldBuild", "CardCorner", "Corner");
	case EIFStructureType::Gate:           return NSLOCTEXT("IronFieldBuild", "CardGate", "Gate");
	case EIFStructureType::GateDoor:       return NSLOCTEXT("IronFieldBuild", "CardDoor", "Door");
	case EIFStructureType::WallStairs:     return NSLOCTEXT("IronFieldBuild", "CardStairs", "Stairs");
	case EIFStructureType::WoodWalkway:    return NSLOCTEXT("IronFieldBuild", "CardWalkway", "Walkway");
	case EIFStructureType::CornerWalkway:  return NSLOCTEXT("IronFieldBuild", "CardTurnway", "Turnway");
	case EIFStructureType::GuardTower:     return NSLOCTEXT("IronFieldBuild", "CardTower", "Tower");
	case EIFStructureType::Keep:           return NSLOCTEXT("IronFieldBuild", "CardKeep", "Keep");
	case EIFStructureType::Farm:           return NSLOCTEXT("IronFieldBuild", "CardFarm", "Farm");
	case EIFStructureType::GoldMine:       return NSLOCTEXT("IronFieldBuild", "CardGoldMine", "Gold Mine");
	case EIFStructureType::Barracks:       return NSLOCTEXT("IronFieldBuild", "CardBarracks", "Barracks");
	default:                               return Data->DisplayName;
	}
}
