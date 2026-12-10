#include "UI/IFStructureActionBarWidget.h"

#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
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
	InitBtn(RepairStructureButton);
	InitBtn(ToggleGateButton);
	InitBtn(RecruitCombatUnitButton);

	if (IsValid(MoveStructureButton))
	{
		MoveStructureButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleMoveClicked);
	}
	if (IsValid(DemolishStructureButton))
	{
		DemolishStructureButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleDemolishClicked);
	}
	if (IsValid(RepairStructureButton))
	{
		RepairStructureButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleRepairClicked);
	}
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleToggleGateClicked);
	}
	if (IsValid(RecruitCombatUnitButton))
	{
		RecruitCombatUnitButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleRecruitCombatUnitClicked);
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
	if (IsValid(RepairStructureButton))
	{
		RepairStructureButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleRepairClicked);
	}
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleToggleGateClicked);
	}
	if (IsValid(RecruitCombatUnitButton))
	{
		RecruitCombatUnitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleRecruitCombatUnitClicked);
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

	BoundStructure = Structure;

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

	RefreshRecruitmentStatus();
	RefreshRepairStatus();
}

void UIFStructureActionBarWidget::ClearStructure()
{
	UnbindHealth();
	BoundStructure.Reset();
	if (IsValid(ToggleGateButton))
	{
		ToggleGateButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RepairStructureButton))
	{
		RepairStructureButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitCombatUnitButton))
	{
		RecruitCombatUnitButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitQueueText))
	{
		RecruitQueueText->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitProgressBar))
	{
		RecruitProgressBar->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFStructureActionBarWidget::RefreshRecruitmentStatus()
{
	AIFStructure* const Structure = BoundStructure.Get();
	const bool bAliveStructure = IsValid(Structure) && Structure->IsStructureAlive();
	const EIFProductionCapability Capability = bAliveStructure ? Structure->GetProductionCapability() : EIFProductionCapability::None;

	const bool bShowCombatUnitRecruit = bAliveStructure && Capability == EIFProductionCapability::Military;

	if (IsValid(RecruitCombatUnitButton))
	{
		RecruitCombatUnitButton->SetVisibility(bShowCombatUnitRecruit ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitQueueText))
	{
		RecruitQueueText->SetVisibility(bShowCombatUnitRecruit ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitProgressBar) && !bShowCombatUnitRecruit)
	{
		RecruitProgressBar->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (!bShowCombatUnitRecruit)
	{
		return;
	}

	const UWorld* const World = GetWorld();
	const UIFRecruitmentSubsystem* const Recruit = IsValid(World) ? World->GetSubsystem<UIFRecruitmentSubsystem>() : nullptr;
	if (!IsValid(Recruit))
	{
		return;
	}

	const uint8 TeamId = Structure->GetGenericTeamId().GetId();
	if (IsValid(RecruitCombatUnitButton))
	{
		RecruitCombatUnitButton->SetIsEnabled(Recruit->CanRecruit(TeamId, EIFRecruitUnitType::CombatUnit, Structure));
	}
	if (IsValid(RecruitCombatUnitLabel))
	{
		const FIFResourceBundle Cost = Recruit->GetRecruitCost(EIFRecruitUnitType::CombatUnit);
		if (Cost.Power > 0)
		{
			RecruitCombatUnitLabel->SetText(FText::FromString(FString::Printf(TEXT("SOLDIER (%dS / %dP)"), Cost.Supplies, Cost.Power)));
		}
		else
		{
			RecruitCombatUnitLabel->SetText(FText::FromString(FString::Printf(TEXT("SOLDIER (%d Supplies)"), Cost.Supplies)));
		}
	}

	const int32 ProducerQueued = Recruit->GetProducerQueuedCount(Structure);
	FName ActiveUnitId = NAME_None;
	float ActiveProgress = 0.f;
	const bool bProducing = Recruit->GetProducerActiveProduction(Structure, ActiveUnitId, ActiveProgress);

	if (IsValid(RecruitProgressBar))
	{
		RecruitProgressBar->SetVisibility(bProducing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		RecruitProgressBar->SetPercent(ActiveProgress);
	}

	if (IsValid(RecruitQueueText))
	{
		RecruitQueueText->SetVisibility(bProducing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bProducing)
		{
			const int32 Pct = FMath::RoundToInt(ActiveProgress * 100.f);
			RecruitQueueText->SetText(FText::FromString(FString::Printf(
				TEXT("%s %d%% (Q:%d)"),
				*ActiveUnitId.ToString(),
				Pct,
				ProducerQueued)));
		}
		else
		{
			RecruitQueueText->SetText(FText::GetEmpty());
		}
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
	RefreshRepairStatus();
}

void UIFStructureActionBarWidget::RefreshRepairStatus()
{
	AIFStructure* const Structure = BoundStructure.Get();
	const UIFHealthComponent* const Health = BoundHealthComponent.Get();
	const bool bAlive = IsValid(Structure) && Structure->IsStructureAlive() && IsValid(Health);
	const bool bDamaged = bAlive && (Health->GetCurrentHealth() < Health->GetMaxHealth() - 1.f);
	const bool bRepairing = bAlive && Structure->IsRepairing();
	const bool bShowRepair = bDamaged || bRepairing;

	if (IsValid(RepairStructureButton))
	{
		RepairStructureButton->SetVisibility(bShowRepair ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bShowRepair)
		{
			RepairStructureButton->SetIsEnabled(!bRepairing && Structure->CanStartRepair());
		}
	}

	if (bShowRepair && IsValid(RepairStructureLabel))
	{
		if (bRepairing)
		{
			const int32 Pct = FMath::RoundToInt(Structure->GetRepairProgress() * 100.f);
			RepairStructureLabel->SetText(FText::FromString(FString::Printf(TEXT("REPAIRING %d%%"), Pct)));
		}
		else
		{
			const FIFResourceBundle Cost = Structure->ComputeRepairCost();
			if (Cost.Power > 0)
			{
				RepairStructureLabel->SetText(FText::FromString(FString::Printf(TEXT("REPAIR (%dS / %dP)"), Cost.Supplies, Cost.Power)));
			}
			else
			{
				RepairStructureLabel->SetText(FText::FromString(FString::Printf(TEXT("REPAIR (%dS)"), Cost.Supplies)));
			}
		}
	}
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

void UIFStructureActionBarWidget::HandleRepairClicked()
{
	OnRepairRequested.ExecuteIfBound();
	RefreshRepairStatus();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleToggleGateClicked()
{
	OnToggleGateRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleRecruitCombatUnitClicked()
{
	OnRecruitCombatUnitRequested.ExecuteIfBound();
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::ReturnFocusToViewport() const
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}
