#include "UI/IFStructureActionBarWidget.h"

#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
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

	const bool bShowCombatUnitRecruit = bAliveStructure && Capability == EIFProductionCapability::Military;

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
	const UIFUIStyleDataAsset* const Style = CachedStyle.Get();
	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	const int32 BalanceSupplies = IsValid(Economy) ? Economy->GetBalance(TeamId, EIFResourceType::Supplies) : 0;
	const int32 BalancePower = IsValid(Economy) ? Economy->GetBalance(TeamId, EIFResourceType::Power) : 0;

	UImage* const RecruitIcons[4] = {
		RecruitIcon0.Get(), RecruitIcon1.Get(), RecruitIcon2.Get(), RecruitIcon3.Get()
	};
	UBorder* const RecruitFrames[4] = {
		RecruitFrame0.Get(), RecruitFrame1.Get(), RecruitFrame2.Get(), RecruitFrame3.Get()
	};
	UBorder* const RecruitOutlines[4] = {
		RecruitOutline0.Get(), RecruitOutline1.Get(), RecruitOutline2.Get(), RecruitOutline3.Get()
	};
	UTextBlock* const RecruitSuppliesTexts[4] = {
		RecruitSuppliesCost0.Get(), RecruitSuppliesCost1.Get(), RecruitSuppliesCost2.Get(), RecruitSuppliesCost3.Get()
	};
	UTextBlock* const RecruitPowerTexts[4] = {
		RecruitPowerCost0.Get(), RecruitPowerCost1.Get(), RecruitPowerCost2.Get(), RecruitPowerCost3.Get()
	};

	for (int32 i = 0; i < 4; ++i)
	{
		if (i < AvailableDefs.Num())
		{
			const FIFUnitProductionDefinition& Def = AvailableDefs[i];
			BoundRecruitUnitIds[i] = Def.UnitId;

			const int32 SuppliesShortfall = FMath::Max(0, Def.Cost.Supplies - BalanceSupplies);
			const int32 PowerShortfall = FMath::Max(0, Def.Cost.Power - BalancePower);
			const bool bAffordable = (SuppliesShortfall == 0 && PowerShortfall == 0);
			const float ContentOpacity = bAffordable ? 1.f : 0.55f;

			if (IsValid(RecruitButtons[i]))
			{
				RecruitButtons[i]->SetVisibility(ESlateVisibility::Visible);
				RecruitButtons[i]->SetIsEnabled(true);

				FString ShortfallLabel;
				if (SuppliesShortfall > 0)
				{
					ShortfallLabel = FString::Printf(TEXT("Need %d Supplies"), SuppliesShortfall);
				}
				if (PowerShortfall > 0)
				{
					if (!ShortfallLabel.IsEmpty())
					{
						ShortfallLabel.Append(TEXT(", "));
					}
					ShortfallLabel.Append(FString::Printf(TEXT("Need %d Power"), PowerShortfall));
				}
				RecruitButtons[i]->SetToolTipText(
					ShortfallLabel.IsEmpty() ? FText::GetEmpty() : FText::FromString(ShortfallLabel));
			}

			if (IsValid(RecruitLabels[i]))
			{
				const FString ConciseName = Def.DisplayName.IsEmpty()
					? Def.UnitId.ToString()
					: Def.DisplayName.ToString();
				RecruitLabels[i]->SetText(FText::FromString(ConciseName));
				RecruitLabels[i]->SetRenderOpacity(ContentOpacity);
				if (IsValid(Style))
				{
					RecruitLabels[i]->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 10.f, 0));
					RecruitLabels[i]->SetColorAndOpacity(FLinearColor::White);
				}
			}

			if (IsValid(Style))
			{
				if (IsValid(RecruitIcons[i]))
				{
					if (UTexture2D* const RoleIcon = Style->GetRoleIcon(Def.UnitRole); IsValid(RoleIcon))
					{
						RecruitIcons[i]->SetBrushFromTexture(RoleIcon, false);
						RecruitIcons[i]->SetVisibility(ESlateVisibility::HitTestInvisible);
					}
					else
					{
						RecruitIcons[i]->SetVisibility(ESlateVisibility::Collapsed);
					}
					RecruitIcons[i]->SetColorAndOpacity(FLinearColor::White);
					RecruitIcons[i]->SetRenderOpacity(ContentOpacity);
				}
				if (IsValid(RecruitFrames[i]))
				{
					RecruitFrames[i]->SetBrush(Style->MakeRoundedBrush(
						bAffordable ? Style->SurfaceIronElevated : Style->SurfaceDisabled, FLinearColor::Transparent));
				}
				if (IsValid(RecruitOutlines[i]))
				{
					RecruitOutlines[i]->SetBrush(Style->MakeRoundedBrush(FLinearColor::Transparent, Style->BorderIronSubtle));
				}
				if (IsValid(RecruitSuppliesTexts[i]))
				{
					RecruitSuppliesTexts[i]->SetVisibility(Def.Cost.Supplies > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
					RecruitSuppliesTexts[i]->SetText(FText::FromString(FString::Printf(TEXT("%dS"), Def.Cost.Supplies)));
					RecruitSuppliesTexts[i]->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
					RecruitSuppliesTexts[i]->SetColorAndOpacity(FSlateColor(
						SuppliesShortfall > 0 ? Style->NetNegativeColor : FLinearColor::White));
					RecruitSuppliesTexts[i]->SetRenderOpacity(1.f);
				}
				if (IsValid(RecruitPowerTexts[i]))
				{
					RecruitPowerTexts[i]->SetVisibility(Def.Cost.Power > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
					RecruitPowerTexts[i]->SetText(FText::FromString(FString::Printf(TEXT("%dP"), Def.Cost.Power)));
					RecruitPowerTexts[i]->SetFont(Style->MakeSansFont(TEXT("SemiBold"), 9.5f, 0));
					RecruitPowerTexts[i]->SetColorAndOpacity(FSlateColor(
						PowerShortfall > 0 ? Style->NetNegativeColor : FLinearColor::White));
					RecruitPowerTexts[i]->SetRenderOpacity(1.f);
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

#undef LOCTEXT_NAMESPACE
