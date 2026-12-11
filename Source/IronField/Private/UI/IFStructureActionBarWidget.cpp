#include "UI/IFStructureActionBarWidget.h"

#include "IFDockButton.h"
#include "Blueprint/WidgetTree.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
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
	InitBtn(RecruitMarksmanUnitButton);
	InitBtn(RecruitBruteUnitButton);
	InitBtn(RecruitSiegeUnitButton);
	InitBtn(CancelRecruitButton);
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleCancelRecruitClicked);
	}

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
	if (IsValid(RecruitMarksmanUnitButton))
	{
		RecruitMarksmanUnitButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleRecruitMarksmanUnitClicked);
	}
	if (IsValid(RecruitBruteUnitButton))
	{
		RecruitBruteUnitButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleRecruitBruteUnitClicked);
	}
	if (IsValid(RecruitSiegeUnitButton))
	{
		RecruitSiegeUnitButton->OnClicked.AddUniqueDynamic(this, &UIFStructureActionBarWidget::HandleRecruitSiegeUnitClicked);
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
	if (IsValid(RecruitMarksmanUnitButton))
	{
		RecruitMarksmanUnitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleRecruitMarksmanUnitClicked);
	}
	if (IsValid(RecruitBruteUnitButton))
	{
		RecruitBruteUnitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleRecruitBruteUnitClicked);
	}
	if (IsValid(RecruitSiegeUnitButton))
	{
		RecruitSiegeUnitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleRecruitSiegeUnitClicked);
	}
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleCancelRecruitClicked);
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
	UButton* const RecruitButtons[4] = {
		RecruitCombatUnitButton.Get(),
		RecruitMarksmanUnitButton.Get(),
		RecruitBruteUnitButton.Get(),
		RecruitSiegeUnitButton.Get()
	};
	for (int32 i = 0; i < 4; ++i)
	{
		BoundRecruitUnitIds[i] = NAME_None;
		if (IsValid(RecruitButtons[i]))
		{
			RecruitButtons[i]->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	if (IsValid(RecruitQueueText))
	{
		RecruitQueueText->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitProgressBar))
	{
		RecruitProgressBar->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	RefreshQueuedSlots(nullptr, nullptr);
}

void UIFStructureActionBarWidget::RefreshRecruitmentStatus()
{
	AIFStructure* const Structure = BoundStructure.Get();
	const bool bAliveStructure = IsValid(Structure) && Structure->IsStructureAlive();
	const EIFProductionCapability Capability = bAliveStructure ? Structure->GetProductionCapability() : EIFProductionCapability::None;

	const bool bShowCombatUnitRecruit = bAliveStructure && Capability == EIFProductionCapability::Military;

	UButton* const RecruitButtons[4] = {
		RecruitCombatUnitButton.Get(),
		RecruitMarksmanUnitButton.Get(),
		RecruitBruteUnitButton.Get(),
		RecruitSiegeUnitButton.Get()
	};
	UTextBlock* const RecruitLabels[4] = {
		RecruitCombatUnitLabel.Get(),
		RecruitMarksmanUnitLabel.Get(),
		RecruitBruteUnitLabel.Get(),
		RecruitSiegeUnitLabel.Get()
	};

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
		RefreshQueuedSlots(nullptr, nullptr);
		if (IsValid(CancelRecruitButton))
		{
			CancelRecruitButton->SetVisibility(ESlateVisibility::Collapsed);
		}
		for (int32 i = 0; i < 4; ++i)
		{
			BoundRecruitUnitIds[i] = NAME_None;
			if (IsValid(RecruitButtons[i]))
			{
				RecruitButtons[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
		return;
	}

	const UWorld* const World = GetWorld();
	const UIFRecruitmentSubsystem* const Recruit = IsValid(World) ? World->GetSubsystem<UIFRecruitmentSubsystem>() : nullptr;
	if (!IsValid(Recruit))
	{
		return;
	}

	TArray<FIFUnitProductionDefinition> AvailableDefs;
	Recruit->GetAvailableDefinitionsForProducer(Structure, AvailableDefs);

	const uint8 TeamId = Structure->GetGenericTeamId().GetId();
	for (int32 i = 0; i < 4; ++i)
	{
		if (i < AvailableDefs.Num())
		{
			const FIFUnitProductionDefinition& Def = AvailableDefs[i];
			BoundRecruitUnitIds[i] = Def.UnitId;
			if (IsValid(RecruitButtons[i]))
			{
				RecruitButtons[i]->SetVisibility(ESlateVisibility::Visible);
				RecruitButtons[i]->SetIsEnabled(Recruit->CanRecruitById(TeamId, Def.UnitId, Structure));
			}
			if (IsValid(RecruitLabels[i]))
			{
				const FString NameUpper = Def.DisplayName.IsEmpty()
					? Def.UnitId.ToString().ToUpper()
					: Def.DisplayName.ToString().ToUpper();
				if (Def.Cost.Power > 0)
				{
					RecruitLabels[i]->SetText(FText::FromString(FString::Printf(
						TEXT("%s  %dS\u00B7%dP"), *NameUpper, Def.Cost.Supplies, Def.Cost.Power)));
				}
				else
				{
					RecruitLabels[i]->SetText(FText::FromString(FString::Printf(
						TEXT("%s  %dS"), *NameUpper, Def.Cost.Supplies)));
				}
			}
		}
		else
		{
			BoundRecruitUnitIds[i] = NAME_None;
			if (IsValid(RecruitButtons[i]))
			{
				RecruitButtons[i]->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}

	const int32 ProducerQueued = Recruit->GetProducerQueuedCount(Structure);
	FName ActiveUnitId = NAME_None;
	float ActiveProgress = 0.f;
	const bool bProducing = Recruit->GetProducerActiveProduction(Structure, ActiveUnitId, ActiveProgress);
	RefreshQueuedSlots(Recruit, Structure);
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->SetVisibility(bProducing ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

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
			FString ActiveDisplayName = ActiveUnitId.ToString();
			FIFUnitProductionDefinition ActiveDef;
			if (Recruit->ResolveUnitDefinition(ActiveUnitId, ActiveDef) && !ActiveDef.DisplayName.IsEmpty())
			{
				ActiveDisplayName = ActiveDef.DisplayName.ToString();
			}
			RecruitQueueText->SetText(FText::FromString(FString::Printf(
				TEXT("%s %d%% (Q:%d)"),
				*ActiveDisplayName,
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

void UIFStructureActionBarWidget::DispatchRecruitSlot(int32 SlotIndex)
{
	if (SlotIndex >= 0 && SlotIndex < 4 && !BoundRecruitUnitIds[SlotIndex].IsNone())
	{
		OnRecruitUnitRequested.ExecuteIfBound(BoundRecruitUnitIds[SlotIndex]);
	}
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleRecruitCombatUnitClicked()
{
	DispatchRecruitSlot(0);
}

void UIFStructureActionBarWidget::HandleRecruitMarksmanUnitClicked()
{
	DispatchRecruitSlot(1);
}

void UIFStructureActionBarWidget::HandleRecruitBruteUnitClicked()
{
	DispatchRecruitSlot(2);
}

void UIFStructureActionBarWidget::HandleRecruitSiegeUnitClicked()
{
	DispatchRecruitSlot(3);
}

void UIFStructureActionBarWidget::RefreshQueuedSlots(const UIFRecruitmentSubsystem* Recruit, const AIFStructure* Structure)
{
	if (!IsValid(RecruitQueuedSlots) || !IsValid(WidgetTree))
	{
		return;
	}

	TArray<FIFRecruitQueueEntry> Entries;
	if (IsValid(Recruit))
	{
		Recruit->GetProducerQueue(Structure, Entries);
	}
	TArray<int32> QueuedIds;
	for (int32 Index = 1; Index < Entries.Num(); ++Index)
	{
		QueuedIds.Add(Entries[Index].EntryId);
	}
	if (QueuedIds == DisplayedQueuedEntryIds)
	{
		return;
	}

	DisplayedQueuedEntryIds = MoveTemp(QueuedIds);
	RecruitQueuedSlots->ClearChildren();
	RecruitQueuedSlots->SetVisibility(DisplayedQueuedEntryIds.IsEmpty()
		? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	for (int32 Index = 1; Index < Entries.Num(); ++Index)
	{
		const FIFRecruitQueueEntry& Entry = Entries[Index];
		FIFUnitProductionDefinition Definition;
		const FText UnitName = Recruit->ResolveUnitDefinition(Entry.UnitId, Definition) && !Definition.DisplayName.IsEmpty()
			? Definition.DisplayName : FText::FromName(Entry.UnitId);
		const FText Label = FText::Format(NSLOCTEXT("IronFieldTactical", "QueuedRecruitSlot", "{0}  ×"), UnitName);
		UIFDockButton* const Button = UIFDockButton::Create(*WidgetTree,
			FName(*FString::Printf(TEXT("CancelQueuedRecruit_%d"), Entry.EntryId)), Label,
			FSimpleDelegate::CreateUObject(this, &UIFStructureActionBarWidget::HandleCancelQueuedRecruitClicked, Entry.EntryId));
		Button->SetToolTipText(NSLOCTEXT("IronFieldTactical", "CancelQueuedRecruit", "Cancel this queued unit for a full refund"));
		RecruitQueuedSlots->AddChild(Button);
	}
}

void UIFStructureActionBarWidget::HandleCancelRecruitClicked()
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			Recruit->CancelActiveRecruitment(IFTeamUtils::GetActorTeamId(GetOwningPlayerPawn()).GetId(), BoundStructure.Get());
		}
	}
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleCancelQueuedRecruitClicked(int32 EntryId)
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			Recruit->CancelRecruitment(IFTeamUtils::GetActorTeamId(GetOwningPlayerPawn()).GetId(), BoundStructure.Get(), EntryId);
		}
	}
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::ReturnFocusToViewport() const
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}
