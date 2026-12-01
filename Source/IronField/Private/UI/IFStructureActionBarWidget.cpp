#include "UI/IFStructureActionBarWidget.h"

#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Stats/IFHealthComponent.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFStructureActionBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(false);

	auto InitBtn = [](UButton* Btn)
	{
		if (IsValid(Btn))
		{
			// HUD buttons are authored with IsFocusable=false in UMG Designer so mouse-down + drag-off never traps Slate keyboard focus.
			Btn->SetClickMethod(EButtonClickMethod::DownAndUp);
		}
	};

	InitBtn(MoveStructureButton);
	InitBtn(DemolishStructureButton);
	InitBtn(ToggleGateButton);

	if (IsValid(MoveStructureButton))
	{
		MoveStructureButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleMoveClicked);
	}
	if (IsValid(DemolishStructureButton))
	{
		DemolishStructureButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleDemolishClicked);
	}
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleToggleGateClicked);
	}
}

void UIFStructureActionBarWidget::NativeDestruct()
{
	UnbindHealth();
	if (IsValid(MoveStructureButton))
	{
		MoveStructureButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleMoveClicked);
	}
	if (IsValid(DemolishStructureButton))
	{
		DemolishStructureButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleDemolishClicked);
	}
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleToggleGateClicked);
	}
	Super::NativeDestruct();
}

void UIFStructureActionBarWidget::SetStyleAsset(const UIFUIStyleDataAsset* InStyle)
{
	CachedStyle = InStyle;
}

void UIFStructureActionBarWidget::BindToStructure(AIFStructure* Structure, AIFGateDoor* ResolvedGateDoor)
{
	UnbindHealth();

	if (!IsValid(Structure) || !Structure->IsStructureAlive())
	{
		ClearStructure();
		return;
	}

	const UIFStructureDataAsset* const Data = Structure->GetStructureData();
	if (IsValid(StructureNameText))
	{
		StructureNameText->SetText(IsValid(Data)
			? Data->DisplayName
			: NSLOCTEXT("IronFieldTactical", "SelectedStructureDefault", "Structure"));
	}

	if (IsValid(StructureIconImage) && IsValid(Data))
	{
		if (const UIFUIStyleDataAsset* const Style = CachedStyle.Get(); IsValid(Style))
		{
			if (UTexture2D* const IconTex = Style->GetStructureIcon(Data->StructureType))
			{
				StructureIconImage->SetBrushFromTexture(IconTex, false);
				StructureIconImage->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			else
			{
				StructureIconImage->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}

	if (UIFHealthComponent* const Health = Structure->GetHealthComponent(); IsValid(Health))
	{
		BoundHealthComponent = Health;
		Health->OnHealthChanged.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleStructureHealthChanged);
		UpdateHealthDisplay(Health->GetHealthPercent());
	}

	if (IsValid(DemolishStructureButton))
	{
		DemolishStructureButton->SetIsEnabled(!Structure->IsKeep());
	}

	if (IsValid(ToggleGateButton))
	{
		if (IsValid(ResolvedGateDoor))
		{
			ToggleGateButton->SetVisibility(ESlateVisibility::Visible);
			RefreshGateDoorLabel(ResolvedGateDoor);
		}
		else
		{
			ToggleGateButton->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UIFStructureActionBarWidget::ClearStructure()
{
	UnbindHealth();
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFStructureActionBarWidget::RefreshGateDoorLabel(const AIFGateDoor* GateDoor)
{
	if (!IsValid(ToggleGateLabel) || !IsValid(GateDoor))
	{
		return;
	}

	ToggleGateLabel->SetText(GateDoor->IsGateOpen()
		? NSLOCTEXT("IronFieldTactical", "CloseGateAction", "CLOSE GATE")
		: NSLOCTEXT("IronFieldTactical", "OpenGateAction", "OPEN GATE"));
}

void UIFStructureActionBarWidget::UnbindHealth()
{
	if (UIFHealthComponent* const Health = BoundHealthComponent.Get())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleStructureHealthChanged);
	}
	BoundHealthComponent.Reset();
}

void UIFStructureActionBarWidget::HandleStructureHealthChanged(float Percent)
{
	UpdateHealthDisplay(Percent);
}

void UIFStructureActionBarWidget::UpdateHealthDisplay(float Percent)
{
	if (IsValid(StructureHealthBar))
	{
		StructureHealthBar->SetPercent(FMath::Clamp(Percent, 0.f, 1.f));
	}

	if (IsValid(StructureHealthText))
	{
		if (const UIFHealthComponent* const Health = BoundHealthComponent.Get())
		{
			StructureHealthText->SetText(FText::FromString(FString::Printf(
				TEXT("%d / %d"),
				FMath::RoundToInt(Health->GetCurrentHealth()),
				FMath::RoundToInt(Health->GetMaxHealth()))));
		}
	}
}

void UIFStructureActionBarWidget::HandleMoveClicked()
{
	OnMoveRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleDemolishClicked()
{
	OnDemolishRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleToggleGateClicked()
{
	OnToggleGateRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::ReturnFocusToViewport() const
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}
