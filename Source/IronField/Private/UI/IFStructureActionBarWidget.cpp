#include "UI/IFStructureActionBarWidget.h"

#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/TextBlock.h"
#define LOCTEXT_NAMESPACE "IronFieldUI"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "Stats/IFHealthComponent.h"
#include "UI/IFRecruitCardWidget.h"
#include "UI/IFRecruitQueueChip.h"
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
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->OnClicked.RemoveDynamic(this, &UIFStructureActionBarWidget::HandleCancelRecruitClicked);
	}
	for (UIFRecruitCardWidget* const Card : RecruitCardPool)
	{
		if (IsValid(Card))
		{
			Card->OnRecruitCardClicked.Unbind();
		}
	}
	RecruitCardPool.Reset();
	for (UIFRecruitQueueChip* const Chip : QueueChipPool)
	{
		if (IsValid(Chip))
		{
			Chip->OnChipCancel.Unbind();
		}
	}
	QueueChipPool.Reset();
	Super::NativeDestruct();
}

void UIFStructureActionBarWidget::SetStyleAsset(const UIFUIStyleDataAsset* InStyle)
{
	CachedStyle = InStyle;
	ApplyStructureBarVisuals();
}

void UIFStructureActionBarWidget::ApplyStructureBarVisuals()
{
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	if (!IsValid(Style))
	{
		return;
	}

	if (IsValid(StructBarFrame))
	{
		StructBarFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceShelfFill, Style->BorderIronSubtle));
	}
	if (IsValid(StructureNameText))
	{
		StructureNameText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 12.f, 10));
		StructureNameText->SetColorAndOpacity(FLinearColor::White);
	}
	if (IsValid(StructureHealthText))
	{
		StructureHealthText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.f, 0));
		StructureHealthText->SetColorAndOpacity(FLinearColor::White);
	}
	if (IsValid(StructureHealthBar))
	{
		StructureHealthBar->SetFillColorAndOpacity(Style->VitalHealthFill);
	}
	if (IsValid(RecruitProgressBar))
	{
		RecruitProgressBar->SetFillColorAndOpacity(Style->ModeActiveUnderlineColor);
	}
	if (IsValid(RecruitQueueText))
	{
		RecruitQueueText->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
		RecruitQueueText->SetColorAndOpacity(FLinearColor::White);
	}
	if (IsValid(RecruitQueueHeader))
	{
		RecruitQueueHeader->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.f, 0));
		RecruitQueueHeader->SetColorAndOpacity(FSlateColor(Style->TextStoneSecondary));
	}
	if (IsValid(RecruitActiveFrame))
	{
		RecruitActiveFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceIronElevated, Style->ModeActiveUnderlineColor));
	}
	if (IsValid(RecruitModuleFrame))
	{
		RecruitModuleFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceShelfFill, Style->BorderIronSubtle));
	}
	if (IsValid(QueueTrayFrame))
	{
		QueueTrayFrame->SetBrush(Style->MakeRoundedBrush(Style->SurfaceShelfFill, Style->BorderIronSubtle));
	}
	if (IsValid(CancelRecruitLabel))
	{
		CancelRecruitLabel->SetText(LOCTEXT("CancelRecruitGlyph", "×"));
		CancelRecruitLabel->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 13.f, 0));
		CancelRecruitLabel->SetColorAndOpacity(FSlateColor(Style->StateInvalidTerracottaText));
	}
	if (IsValid(CancelRecruitButton))
	{
		CancelRecruitButton->SetToolTipText(LOCTEXT("CancelActiveRecruit", "Cancel active unit for a full refund"));
	}

	const bool bDemolishDimmed = IsValid(BoundStructure.Get()) && BoundStructure->IsKeep();
	const float DemolishOpacity = bDemolishDimmed ? 0.50f : 1.f;

	auto StyleActionButton = [Style](UBorder* Frame, UBorder* Outline, UImage* Icon, UTexture2D* IconTexture,
		UTextBlock* Label, const FLinearColor& Tint, const FLinearColor& OutlineTint, const FLinearColor& FillTint, float Opacity)
	{
		if (IsValid(Frame))
		{
			Frame->SetBrush(Style->MakeRoundedBrush(FillTint, FLinearColor::Transparent));
		}
		if (IsValid(Outline))
		{
			Outline->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, OutlineTint));
		}
		if (IsValid(Icon))
		{
			if (IsValid(IconTexture))
			{
				Icon->SetBrushFromTexture(IconTexture, false);
				Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			else
			{
				Icon->SetVisibility(ESlateVisibility::Collapsed);
			}
			Icon->SetColorAndOpacity(Tint);
			Icon->SetRenderOpacity(Opacity);
		}
		if (IsValid(Label))
		{
			Label->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 10));
			Label->SetColorAndOpacity(FSlateColor(Tint));
			Label->SetRenderOpacity(Opacity);
		}
	};

	StyleActionButton(MoveFrame.Get(), MoveOutline.Get(), MoveIcon.Get(), Style->IconActionMove,
		MoveLabel.Get(), FLinearColor::White, Style->BorderIronSubtle, Style->SurfaceIronElevated, 1.f);
	StyleActionButton(GateFrame.Get(), GateOutline.Get(), GateIcon.Get(), Style->IconActionGateToggle,
		ToggleGateLabel.Get(), FLinearColor::White, Style->BorderIronSubtle, Style->SurfaceIronElevated, 1.f);
	StyleActionButton(DemolishFrame.Get(), DemolishOutline.Get(), DemolishIcon.Get(), Style->IconActionDemolish,
		DemolishLabel.Get(), Style->BorderDanger, Style->BorderDanger,
		Style->SurfaceDangerFill, DemolishOpacity);
	StyleActionButton(RepairFrame.Get(), RepairOutline.Get(), RepairIcon.Get(), Style->IconActionRepair,
		RepairStructureLabel.Get(), FLinearColor::White, Style->BorderIronSubtle, Style->SurfaceIronElevated, 1.f);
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

	ApplyStructureBarVisuals();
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
	if (IsValid(RecruitCardsBox))
	{
		RecruitCardsBox->SetVisibility(ESlateVisibility::Collapsed);
	}
	for (UIFRecruitCardWidget* const Card : RecruitCardPool)
	{
		if (IsValid(Card))
		{
			Card->SetVisibility(ESlateVisibility::Collapsed);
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
	if (IsValid(RecruitModuleFrame))
	{
		RecruitModuleFrame->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(QueueTrayFrame))
	{
		QueueTrayFrame->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitQueueHeader))
	{
		RecruitQueueHeader->SetVisibility(ESlateVisibility::Collapsed);
	}
	RefreshQueuedSlots(nullptr, nullptr);
}

void UIFStructureActionBarWidget::RefreshRecruitmentStatus()
{
	AIFStructure* const Structure = BoundStructure.Get();
	const bool bAliveStructure = IsValid(Structure) && Structure->IsStructureAlive();
	const EIFProductionCapability Capability = bAliveStructure ? Structure->GetProductionCapability() : EIFProductionCapability::None;

	const bool bShowCombatUnitRecruit = bAliveStructure && Capability != EIFProductionCapability::None;

	if (IsValid(RecruitModuleFrame))
	{
		RecruitModuleFrame->SetVisibility(bShowCombatUnitRecruit ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (!bShowCombatUnitRecruit && IsValid(QueueTrayFrame))
	{
		QueueTrayFrame->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (!bShowCombatUnitRecruit && IsValid(RecruitQueueHeader))
	{
		RecruitQueueHeader->SetVisibility(ESlateVisibility::Collapsed);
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
		RefreshQueuedSlots(nullptr, nullptr);
		if (IsValid(RecruitCardsBox))
		{
			RecruitCardsBox->SetVisibility(ESlateVisibility::Collapsed);
		}
		for (UIFRecruitCardWidget* const Card : RecruitCardPool)
		{
			if (IsValid(Card))
			{
				Card->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
		if (IsValid(CancelRecruitButton))
		{
			CancelRecruitButton->SetVisibility(ESlateVisibility::Collapsed);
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
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	const int32 BalanceSupplies = IsValid(Economy) ? Economy->GetBalance(TeamId, EIFResourceType::Supplies) : 0;
	const int32 BalancePower = IsValid(Economy) ? Economy->GetBalance(TeamId, EIFResourceType::Power) : 0;

	if (IsValid(RecruitCardsBox) && RecruitCardClass)
	{
		RecruitCardsBox->SetVisibility(AvailableDefs.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		for (int32 i = 0; i < AvailableDefs.Num(); ++i)
		{
			UIFRecruitCardWidget* const Card = AcquireRecruitCard(i);
			if (!IsValid(Card))
			{
				continue;
			}
			const FIFUnitProductionDefinition& Def = AvailableDefs[i];
			const int32 SuppliesShortfall = FMath::Max(0, Def.Cost.Supplies - BalanceSupplies);
			const int32 PowerShortfall = FMath::Max(0, Def.Cost.Power - BalancePower);
			Card->SetupCard(Def, Style);
			Card->SetAffordability(SuppliesShortfall == 0 && PowerShortfall == 0, SuppliesShortfall, PowerShortfall);
			Card->SetVisibility(ESlateVisibility::Visible);
		}
		for (int32 HiddenIdx = AvailableDefs.Num(); HiddenIdx < RecruitCardPool.Num(); ++HiddenIdx)
		{
			if (UIFRecruitCardWidget* const HiddenCard = RecruitCardPool[HiddenIdx]; IsValid(HiddenCard))
			{
				HiddenCard->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}

	const int32 ProducerQueued = Recruit->GetProducerQueuedCount(Structure);
	FName ActiveUnitId = NAME_None;
	float ActiveProgress = 0.f;
	const bool bProducing = Recruit->GetProducerActiveProduction(Structure, ActiveUnitId, ActiveProgress);
	if (IsValid(QueueTrayFrame))
	{
		QueueTrayFrame->SetVisibility(bProducing ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (IsValid(RecruitQueueHeader))
	{
		RecruitQueueHeader->SetVisibility(bProducing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bProducing)
		{
			RecruitQueueHeader->SetText(FText::FromString(FString::Printf(
				TEXT("RECRUITING · %d"), ProducerQueued)));
		}
	}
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
			RecruitQueueText->SetText(FText::FromString(FString::Printf(TEXT("%d%%"), Pct)));

			if (IsValid(RecruitActiveIcon))
			{
				FIFUnitProductionDefinition ActiveDef;
				UTexture2D* const ActiveIcon = (Recruit->ResolveUnitDefinition(ActiveUnitId, ActiveDef) && IsValid(Style))
					? Style->GetRoleIcon(ActiveDef.UnitRole)
					: nullptr;
				if (IsValid(ActiveIcon))
				{
					RecruitActiveIcon->SetBrushFromTexture(ActiveIcon, false);
					RecruitActiveIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
				}
				else
				{
					RecruitActiveIcon->SetVisibility(ESlateVisibility::Collapsed);
				}
				RecruitActiveIcon->SetColorAndOpacity(FLinearColor::White);
			}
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

void UIFStructureActionBarWidget::RefreshQueuedSlots(const UIFRecruitmentSubsystem* Recruit, const AIFStructure* Structure)
{
	if (!IsValid(RecruitQueuedSlots))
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
	RecruitQueuedSlots->SetVisibility(DisplayedQueuedEntryIds.IsEmpty()
		? ESlateVisibility::Collapsed : ESlateVisibility::Visible);

	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	int32 PoolIndex = 0;
	for (int32 Index = 1; Index < Entries.Num(); ++Index)
	{
		const FIFRecruitQueueEntry& Entry = Entries[Index];
		UIFRecruitQueueChip* const Chip = AcquireQueueChip(PoolIndex);
		if (!IsValid(Chip))
		{
			continue;
		}

		FIFUnitProductionDefinition Definition;
		const bool bResolved = Recruit->ResolveUnitDefinition(Entry.UnitId, Definition);
		const FText UnitName = bResolved && !Definition.DisplayName.IsEmpty()
			? Definition.DisplayName : FText::FromName(Entry.UnitId);
		UTexture2D* const IconTexture = (IsValid(Style) && bResolved)
			? Style->GetRoleIcon(Definition.UnitRole) : nullptr;
		Chip->SetupChip(Entry.EntryId, UnitName, IconTexture, Style);
		Chip->SetVisibility(ESlateVisibility::Visible);
		++PoolIndex;
	}

	for (int32 HiddenIndex = PoolIndex; HiddenIndex < QueueChipPool.Num(); ++HiddenIndex)
	{
		if (UIFRecruitQueueChip* const HiddenChip = QueueChipPool[HiddenIndex]; IsValid(HiddenChip))
		{
			HiddenChip->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void UIFStructureActionBarWidget::HandleRecruitCardClicked(FName UnitId)
{
	if (!UnitId.IsNone())
	{
		OnRecruitUnitRequested.ExecuteIfBound(UnitId);
	}
	ReturnFocusToViewport();
}

UIFRecruitCardWidget* UIFStructureActionBarWidget::AcquireRecruitCard(int32 PoolIndex)
{
	if (RecruitCardPool.IsValidIndex(PoolIndex))
	{
		return RecruitCardPool[PoolIndex];
	}

	if (!RecruitCardClass || !IsValid(RecruitCardsBox))
	{
		return nullptr;
	}

	UIFRecruitCardWidget* const Card = CreateWidget<UIFRecruitCardWidget>(this, RecruitCardClass);
	if (!IsValid(Card))
	{
		return nullptr;
	}

	Card->OnRecruitCardClicked.BindUObject(this, &UIFStructureActionBarWidget::HandleRecruitCardClicked);
	if (UHorizontalBoxSlot* const CardSlot = Cast<UHorizontalBoxSlot>(RecruitCardsBox->AddChild(Card)))
	{
		CardSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
		CardSlot->SetVerticalAlignment(VAlign_Center);
	}

	RecruitCardPool.Add(Card);
	return Card;
}

UIFRecruitQueueChip* UIFStructureActionBarWidget::AcquireQueueChip(int32 PoolIndex)
{
	if (QueueChipPool.IsValidIndex(PoolIndex))
	{
		return QueueChipPool[PoolIndex];
	}

	if (!RecruitQueueChipClass || !IsValid(RecruitQueuedSlots))
	{
		return nullptr;
	}

	UIFRecruitQueueChip* const Chip = CreateWidget<UIFRecruitQueueChip>(this, RecruitQueueChipClass);
	if (!IsValid(Chip))
	{
		return nullptr;
	}

	Chip->OnChipCancel.BindUObject(this, &UIFStructureActionBarWidget::HandleCancelQueuedRecruitClicked);
	if (UScrollBoxSlot* const ChipSlot = Cast<UScrollBoxSlot>(RecruitQueuedSlots->AddChild(Chip)))
	{
		ChipSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}

	QueueChipPool.Add(Chip);
	return Chip;
}

void UIFStructureActionBarWidget::HandleCancelRecruitClicked()
{
	AIFStructure* const Structure = BoundStructure.Get();
	if (IsValid(Structure))
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
			{
				Recruit->CancelActiveRecruitment(Structure->GetGenericTeamId().GetId(), Structure);
			}
		}
	}
	ReturnFocusToViewport();
}

void UIFStructureActionBarWidget::HandleCancelQueuedRecruitClicked(int32 EntryId)
{
	AIFStructure* const Structure = BoundStructure.Get();
	if (IsValid(Structure))
	{
		if (const UWorld* const World = GetWorld())
		{
			if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
			{
				Recruit->CancelRecruitment(Structure->GetGenericTeamId().GetId(), Structure, EntryId);
			}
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

#undef LOCTEXT_NAMESPACE
