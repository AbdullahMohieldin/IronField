#include "UI/IFTacticalHUDWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Castle/IFBuildingComponent.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFPlayerController.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Tactical/IFTacticalCommandComponent.h"
#include "TimerManager.h"
#include "UI/IFBuildPaletteWidget.h"
#include "UI/IFSquadCommandBarWidget.h"
#include "UI/IFStructureActionBarWidget.h"
#include "UI/IFUIStyleDataAsset.h"

void UIFTacticalHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(false);


	if (IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->OnStructureSelected.BindUObject(this, &UIFTacticalHUDWidget::HandleBuildCardSelected);
	}
	if (IsValid(SquadCommandBarWidget))
	{
		SquadCommandBarWidget->SetStyleAsset(StyleAsset);
		SquadCommandBarWidget->OnFormationRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleFormationRequested);
		SquadCommandBarWidget->OnBuildPaletteRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleOpenBuildPaletteRequested);
	}
	if (IsValid(StructureActionBarWidget))
	{
		StructureActionBarWidget->SetStyleAsset(StyleAsset);
		StructureActionBarWidget->OnMoveRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleMoveStructureRequested);
		StructureActionBarWidget->OnDemolishRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleDemolishStructureRequested);
		StructureActionBarWidget->OnRepairRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleRepairStructureRequested);
		StructureActionBarWidget->OnToggleGateRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleToggleGateRequested);
		StructureActionBarWidget->OnRecruitUnitRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleRecruitUnitRequested);
	}

	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			Recruit->OnRecruitmentQueueChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleRecruitmentQueueChanged);
			Recruit->OnRecruitmentProgressUpdated.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleRecruitmentProgressUpdated);
		}
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->OnResourceBalanceChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleResourceBalanceChanged);
		}
	}

	if (IsValid(StatusStripBorder))
	{
		StatusStripBorder->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (IsValid(StyleAsset))
	{
		if (IsValid(HintBannerBorder))
		{
			HintBannerBorder->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceShelfFill, StyleAsset->BorderIronSubtle));
			HintBannerBorder->SetBrushColor(FLinearColor::White);
		}
		UBorder* const HintBadges[3] = { HintBadge0.Get(), HintBadge1.Get(), HintBadge2.Get() };
		for (UBorder* const Badge : HintBadges)
		{
			if (IsValid(Badge))
			{
				Badge->SetBrush(StyleAsset->MakeRoundedBrush(StyleAsset->SurfaceIronElevated, StyleAsset->BorderIronSubtle));
				Badge->SetBrushColor(FLinearColor::White);
			}
		}
		UTextBlock* const HintKeys[3] = { HintKey0.Get(), HintKey1.Get(), HintKey2.Get() };
		for (UTextBlock* const KeyText : HintKeys)
		{
			if (IsValid(KeyText))
			{
				KeyText->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 9.f, 0));
				KeyText->SetColorAndOpacity(FLinearColor::White);
			}
		}
		UTextBlock* const HintLabels[3] = { HintLabel0.Get(), HintLabel1.Get(), HintLabel2.Get() };
		for (UTextBlock* const LabelText : HintLabels)
		{
			if (IsValid(LabelText))
			{
				LabelText->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 10.f, 0));
				LabelText->SetColorAndOpacity(FLinearColor::White);
			}
		}
		UTextBlock* const HintDividers[2] = { HintDiv0.Get(), HintDiv1.Get() };
		for (UTextBlock* const Divider : HintDividers)
		{
			if (IsValid(Divider))
			{
				Divider->SetFont(StyleAsset->MakeSansFont(TEXT("SemiBold"), 10.f, 0));
				Divider->SetColorAndOpacity(FSlateColor(StyleAsset->TextStoneSecondary));
			}
		}
	}

	RefreshBuildBar();
	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::NativeDestruct()
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			Recruit->OnRecruitmentQueueChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleRecruitmentQueueChanged);
			Recruit->OnRecruitmentProgressUpdated.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleRecruitmentProgressUpdated);
		}
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->OnResourceBalanceChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleResourceBalanceChanged);
		}
	}
	if (IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->OnStructureSelected.Unbind();
	}
	if (IsValid(SquadCommandBarWidget))
	{
		SquadCommandBarWidget->OnFormationRequested.Unbind();
		SquadCommandBarWidget->OnBuildPaletteRequested.Unbind();
	}
	if (IsValid(StructureActionBarWidget))
	{
		StructureActionBarWidget->OnMoveRequested.Unbind();
		StructureActionBarWidget->OnDemolishRequested.Unbind();
		StructureActionBarWidget->OnRepairRequested.Unbind();
		StructureActionBarWidget->OnToggleGateRequested.Unbind();
		StructureActionBarWidget->OnRecruitUnitRequested.Unbind();
	}
	HideOrderToast();
	UnbindFromBuildingComponent();
	UnbindFromTacticalComponent();
	Super::NativeDestruct();
}

void UIFTacticalHUDWidget::BindToTacticalComponent(UIFTacticalCommandComponent* InTacticalComponent)
{
	UnbindFromTacticalComponent();
	if (!IsValid(InTacticalComponent))
	{
		return;
	}

	BoundTacticalComponent = InTacticalComponent;
	InTacticalComponent->OnTacticalModeChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleTacticalModeChanged);
	InTacticalComponent->OnSelectionChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleSelectionChanged);
	InTacticalComponent->OnOrderIssued.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleOrderIssued);
	InTacticalComponent->OnFormationTypeChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleFormationTypeChanged);

	if (const AIFPlayerController* const PC = Cast<AIFPlayerController>(InTacticalComponent->GetOwner()))
	{
		if (UIFBuildingComponent* const Building = PC->GetBuildingComponent())
		{
			BindToBuildingComponent(Building);
		}
	}

	if (IsValid(SquadCommandBarWidget))
	{
		SquadCommandBarWidget->RefreshSelectionControls(*InTacticalComponent);
		SquadCommandBarWidget->SetActiveFormation(InTacticalComponent->GetActiveFormationType());
	}

	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::UnbindFromTacticalComponent()
{
	HideOrderToast();
	if (bIsMarqueeActive)
	{
		bIsMarqueeActive = false;
		ForceVolatile(false);
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		Tactical->OnTacticalModeChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleTacticalModeChanged);
		Tactical->OnSelectionChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleSelectionChanged);
		Tactical->OnOrderIssued.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleOrderIssued);
		Tactical->OnFormationTypeChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleFormationTypeChanged);
	}
	BoundTacticalComponent.Reset();
}

void UIFTacticalHUDWidget::BindToBuildingComponent(UIFBuildingComponent* InBuildingComponent)
{
	UnbindFromBuildingComponent();
	if (!IsValid(InBuildingComponent))
	{
		return;
	}

	BoundBuildingComponent = InBuildingComponent;
	InBuildingComponent->OnBuildPlacementModeChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementModeChanged);
	InBuildingComponent->OnBuildPlacementValidityChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementValidityChanged);
	InBuildingComponent->OnBuildPlacementRejected.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementRejected);
	InBuildingComponent->OnSelectedStructureChanged.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleSelectedStructureChanged);
	InBuildingComponent->OnStructureActionCompleted.AddUniqueDynamic(this, &UIFTacticalHUDWidget::HandleOrderIssued);

	RefreshBuildBar();
	HandleSelectedStructureChanged(InBuildingComponent->GetSelectedStructure());
	if (IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->UpdateActiveStructure(
			InBuildingComponent->IsInBuildPlacementMode() && !InBuildingComponent->IsRelocatingStructure(),
			InBuildingComponent->GetActiveBuildData());
	}
}

void UIFTacticalHUDWidget::UnbindFromBuildingComponent()
{
	if (UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		Building->OnBuildPlacementModeChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementModeChanged);
		Building->OnBuildPlacementValidityChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementValidityChanged);
		Building->OnBuildPlacementRejected.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleBuildPlacementRejected);
		Building->OnSelectedStructureChanged.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleSelectedStructureChanged);
		Building->OnStructureActionCompleted.RemoveDynamic(this, &UIFTacticalHUDWidget::HandleOrderIssued);
	}
	BoundBuildingComponent.Reset();
}

void UIFTacticalHUDWidget::RefreshBuildBar()
{
	UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	if (!IsValid(Building) || !IsValid(BuildPaletteWidget))
	{
		return;
	}

	BuildPaletteWidget->PopulateFromBuildables(Building->GetLoadedBuildableStructures(), StyleAsset);
	BuildPaletteWidget->UpdateActiveStructure(
		Building->IsInBuildPlacementMode() && !Building->IsRelocatingStructure(),
		Building->GetActiveBuildData());
}

void UIFTacticalHUDWidget::RefreshTacticalAndPromptVisibility(bool bTacticalActive)
{
	const bool bWasActive = bIsTacticalOverlayActive;
	bIsTacticalOverlayActive = bTacticalActive;

	SetVisibility(bTacticalActive ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (bTacticalActive)
	{
		bUserForcedBuildTab = false;
		RefreshActiveDockTab();
		UpdateControlsHintText();
		if (!bWasActive && IsValid(Anim_DockEnter))
		{
			PlayAnimationForward(Anim_DockEnter);
		}
	}
	else
	{
		HideOrderToast();
		if (bIsMarqueeActive)
		{
			bIsMarqueeActive = false;
			ForceVolatile(false);
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}
}

void UIFTacticalHUDWidget::HandleTacticalModeChanged(bool bIsTacticalModeActive)
{
	RefreshTacticalAndPromptVisibility(bIsTacticalModeActive);
}

void UIFTacticalHUDWidget::HandleSelectionChanged(int32 SelectedUnitCount)
{
	if (SelectedUnitCount > 0)
	{
		bUserForcedBuildTab = false;
	}

	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		if (IsValid(SquadCommandBarWidget))
		{
			SquadCommandBarWidget->RefreshSelectionControls(*Tactical);
		}
	}

	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::HandleOrderIssued(EIFTacticalOrderType OrderType, FVector)
{
	ShowOrderToast(OrderType);
}

void UIFTacticalHUDWidget::HandleFormationTypeChanged(EIFTacticalFormationType NewFormationType)
{
	if (IsValid(SquadCommandBarWidget))
	{
		SquadCommandBarWidget->SetActiveFormation(NewFormationType);
	}
}

void UIFTacticalHUDWidget::HandleBuildPlacementModeChanged(bool bIsPlacementActive, UIFStructureDataAsset* ActiveStructureData)
{
	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	const bool bIsRelocating = bIsPlacementActive && IsValid(Building) && Building->IsRelocatingStructure();

	if (IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->UpdateActiveStructure(bIsPlacementActive && !bIsRelocating, ActiveStructureData);
	}

	if (!bIsPlacementActive && !bOrderToastVisible && IsValid(StatusStripBorder))
	{
		StatusStripBorder->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (!bIsPlacementActive && IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->HidePlacementVerdict();
	}

	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::HandleBuildPlacementValidityChanged(bool bIsValidPlacement, EIFPlacementInvalidReason)
{
	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	if (!IsValid(Building) || !Building->IsInBuildPlacementMode())
	{
		if (!bOrderToastVisible && IsValid(StatusStripBorder))
		{
			StatusStripBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	UpdateControlsHintText();

	FText StatusText;
	if (Building->IsCurrentPlacementValid())
	{
		switch (Building->GetCurrentSnapState())
		{
		case EIFPlacementSnapState::SnappedToCorner:
			StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapCorner", "SNAPPED TO BASTION");
			break;
		case EIFPlacementSnapState::SnappedToWall:
			StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapWall", "SNAPPED TO WALL");
			break;
		case EIFPlacementSnapState::SnappedToBonusPad:
		{
			const float Mult = Building->GetSnappedBonusPadMultiplier();
			const float RoundedInt = FMath::RoundToFloat(Mult);
			const FString MultStr = FMath::IsNearlyEqual(Mult, RoundedInt, 0.05f)
				? FString::Printf(TEXT("%dx"), FMath::RoundToInt(RoundedInt))
				: FString::Printf(TEXT("%.1fx"), Mult);
			const FText ResourceLabel = (Building->GetSnappedBonusPadResourceType() == EIFResourceType::Power)
				? NSLOCTEXT("IronFieldTactical", "BonusPadPower", "POWER")
				: NSLOCTEXT("IronFieldTactical", "BonusPadSupplies", "SUPPLIES");
			StatusText = FText::Format(
				NSLOCTEXT("IronFieldTactical", "BuildSnapBonusPad", "{0} {1} BONUS"),
				FText::FromString(MultStr),
				ResourceLabel);
			break;
		}
		default:
			StatusText = NSLOCTEXT("IronFieldTactical", "BuildReady", "READY TO PLACE");
			break;
		}
	}
	else
	{
		switch (Building->GetLastInvalidReason())
		{
		case EIFPlacementInvalidReason::OutsideOwnedTerritory:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildOutsideTerr", "OUTSIDE TERRITORY"); break;
		case EIFPlacementInvalidReason::NoStandingKeep:           StatusText = NSLOCTEXT("IronFieldTactical", "BuildNoKeep", "REQUIRES STANDING KEEP"); break;
		case EIFPlacementInvalidReason::HeroNotInTerritory:       StatusText = NSLOCTEXT("IronFieldTactical", "BuildHeroOut", "KEEP COMMANDER OR UNITS IN TERRITORY"); break;
		case EIFPlacementInvalidReason::KeepAlreadyExists:        StatusText = NSLOCTEXT("IronFieldTactical", "BuildKeepExists", "TERRITORY ALREADY HAS A KEEP"); break;
		case EIFPlacementInvalidReason::TooCloseToFlag:           StatusText = NSLOCTEXT("IronFieldTactical", "BuildFlag", "TOO CLOSE TO FLAG"); break;
		case EIFPlacementInvalidReason::SlopeTooSteep:            StatusText = NSLOCTEXT("IronFieldTactical", "BuildSlopeSteep", "TERRAIN TOO STEEP"); break;
		case EIFPlacementInvalidReason::BlockedByObstacle:        StatusText = NSLOCTEXT("IronFieldTactical", "BuildBlockedStruct", "BLOCKED BY STRUCTURE"); break;
		case EIFPlacementInvalidReason::BlockedByUnit:            StatusText = NSLOCTEXT("IronFieldTactical", "BuildBlockedUnit", "UNIT IN THE WAY"); break;
		case EIFPlacementInvalidReason::InsufficientResources:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildNoResources", "NOT ENOUGH RESOURCES"); break;
		default:                                                  StatusText = NSLOCTEXT("IronFieldTactical", "BuildInvalidLoc", "INVALID LOCATION"); break;
		}
	}

	// Placement feedback lives in the palette verdict pill; the dock strip is reserved for order toasts.
	if (IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->ShowPlacementVerdict(StatusText, bIsValidPlacement);
	}

	if (!bOrderToastVisible && IsValid(StatusStripBorder))
	{
		StatusStripBorder->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFTacticalHUDWidget::HandleBuildPlacementRejected(EIFPlacementInvalidReason)
{
	if (IsValid(Anim_PlacementReject))
	{
		PlayAnimationForward(Anim_PlacementReject);
	}
}

void UIFTacticalHUDWidget::HandleSelectedStructureChanged(AIFStructure* SelectedStructure)
{
	if (IsValid(SelectedStructure))
	{
		bUserForcedBuildTab = false;
	}

	if (IsValid(StructureActionBarWidget))
	{
		AIFGateDoor* const GateDoor = IsValid(SelectedStructure) ? Cast<AIFGateDoor>(SelectedStructure) : nullptr;
		StructureActionBarWidget->BindToStructure(SelectedStructure, GateDoor);
	}

	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::HandleBuildCardSelected(UIFStructureDataAsset* StructureData)
{
	if (UIFBuildingComponent* const Building = BoundBuildingComponent.Get(); IsValid(Building) && IsValid(StructureData))
	{
		if (Building->IsInBuildPlacementMode() && !Building->IsRelocatingStructure() && Building->GetActiveBuildData() == StructureData)
		{
			Building->CancelBuildPlacement();
		}
		else
		{
			Building->BeginBuildPlacement(StructureData);
		}
	}
}

void UIFTacticalHUDWidget::HandleFormationRequested(EIFTacticalFormationType FormationType)
{
	if (UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get())
	{
		Tactical->SetActiveFormationType(FormationType);
	}
}

void UIFTacticalHUDWidget::HandleOpenBuildPaletteRequested()
{
	bUserForcedBuildTab = true;
	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::HandleMoveStructureRequested()
{
	if (UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		Building->BeginRelocateSelectedStructure();
	}
}

void UIFTacticalHUDWidget::HandleDemolishStructureRequested()
{
	if (UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		Building->DemolishSelectedStructure();
	}
}

void UIFTacticalHUDWidget::HandleRepairStructureRequested()
{
	if (UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		Building->RepairSelectedStructure();
	}
}

void UIFTacticalHUDWidget::HandleToggleGateRequested()
{
	if (const UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		if (AIFGateDoor* const GateDoor = Cast<AIFGateDoor>(Building->GetSelectedStructure()); IsValid(GateDoor) && GateDoor->IsStructureAlive())
		{
			GateDoor->ToggleGateOpen();
			if (IsValid(StructureActionBarWidget))
			{
				StructureActionBarWidget->RefreshGateDoorLabel(GateDoor);
			}
		}
	}
}

void UIFTacticalHUDWidget::HandleRecruitUnitRequested(FName UnitId)
{
	if (UnitId.IsNone())
	{
		return;
	}

	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			AIFStructure* const SelectedStructure = BoundBuildingComponent.IsValid()
				? BoundBuildingComponent->GetSelectedStructure()
				: nullptr;
			Recruit->RequestRecruitById(IFTeamIds::TeamA, UnitId, SelectedStructure);
		}
	}
}

void UIFTacticalHUDWidget::HandleRecruitmentQueueChanged(uint8 TeamId)
{
	if (TeamId == IFTeamIds::TeamA && IsValid(StructureActionBarWidget))
	{
		StructureActionBarWidget->RefreshRecruitmentStatus();
	}
}

void UIFTacticalHUDWidget::HandleRecruitmentProgressUpdated(AIFStructure*, uint8 TeamId, float)
{
	if (TeamId == IFTeamIds::TeamA && IsValid(StructureActionBarWidget))
	{
		StructureActionBarWidget->RefreshRecruitmentStatus();
	}
}

void UIFTacticalHUDWidget::HandleResourceBalanceChanged(uint8 TeamId, EIFResourceType, int32, int32)
{
	if (TeamId == IFTeamIds::TeamA && IsValid(StructureActionBarWidget))
	{
		StructureActionBarWidget->RefreshRecruitmentStatus();
		StructureActionBarWidget->RefreshRepairStatus();
	}

	if (TeamId == IFTeamIds::TeamA && IsValid(BuildPaletteWidget))
	{
		BuildPaletteWidget->RefreshAffordability();
	}
}

void UIFTacticalHUDWidget::RefreshActiveDockTab()
{
	if (!IsValid(ContextDockSwitcher))
	{
		return;
	}

	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	const UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get();

	const bool bPlacing = IsValid(Building) && Building->IsInBuildPlacementMode();
	const bool bStructSelected = !bPlacing && IsValid(Building) && IsValid(Building->GetSelectedStructure()) && Building->GetSelectedStructure()->IsStructureAlive();
	const bool bSquadSelected = !bPlacing && !bStructSelected && IsValid(Tactical) && Tactical->GetSelectedUnitCount() > 0;

	int32 TargetIndex = DockIndex_BuildPalette;
	if (bPlacing || bUserForcedBuildTab)
	{
		TargetIndex = DockIndex_BuildPalette;
	}
	else if (bStructSelected)
	{
		TargetIndex = DockIndex_StructureAction;
	}
	else if (bSquadSelected)
	{
		TargetIndex = DockIndex_SquadCommand;
	}

	if (TargetIndex != ActiveDockIndex)
	{
		ActiveDockIndex = TargetIndex;
		ContextDockSwitcher->SetActiveWidgetIndex(TargetIndex);
		if (bIsTacticalOverlayActive && IsValid(Anim_DockEnter))
		{
			PlayAnimationForward(Anim_DockEnter);
		}
	}
}

void UIFTacticalHUDWidget::UpdateControlsHintText()
{
	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	const UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get();
	const bool bPlacing = IsValid(Building) && Building->IsInBuildPlacementMode();
	const bool bRelocating = bPlacing && Building->IsRelocatingStructure();
	const int32 SelectedCount = IsValid(Tactical) ? Tactical->GetSelectedUnitCount() : 0;

	UWidget* const Segments[3] = { HintSeg0.Get(), HintSeg1.Get(), HintSeg2.Get() };
	UTextBlock* const Keys[3] = { HintKey0.Get(), HintKey1.Get(), HintKey2.Get() };
	UTextBlock* const Labels[3] = { HintLabel0.Get(), HintLabel1.Get(), HintLabel2.Get() };

	auto ApplySegment = [&](const int32 Index, const FText& KeyText, const FText& LabelText)
	{
		if (IsValid(Segments[Index]))
		{
			Segments[Index]->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (IsValid(Keys[Index]))
		{
			Keys[Index]->SetText(KeyText);
		}
		if (IsValid(Labels[Index]))
		{
			Labels[Index]->SetText(LabelText);
		}
	};
	auto HideSegment = [&](const int32 Index)
	{
		if (IsValid(Segments[Index]))
		{
			Segments[Index]->SetVisibility(ESlateVisibility::Collapsed);
		}
	};
	auto SetDividerVisible = [&](UTextBlock* Divider, const bool bVisible)
	{
		if (IsValid(Divider))
		{
			Divider->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	};

	if (bRelocating)
	{
		ApplySegment(0, NSLOCTEXT("IronFieldTactical", "HintKeyConfirm", "LMB"), NSLOCTEXT("IronFieldTactical", "HintLabConfirmRelocate", "Confirm Relocate"));
		ApplySegment(1, NSLOCTEXT("IronFieldTactical", "HintKeyRotate", "R"), NSLOCTEXT("IronFieldTactical", "HintLabRotate", "Rotate"));
		ApplySegment(2, NSLOCTEXT("IronFieldTactical", "HintKeyCancel", "RMB / Esc"), NSLOCTEXT("IronFieldTactical", "HintLabCancel", "Cancel"));
		SetDividerVisible(HintDiv0.Get(), true);
		SetDividerVisible(HintDiv1.Get(), true);
	}
	else if (bPlacing)
	{
		ApplySegment(0, NSLOCTEXT("IronFieldTactical", "HintKeyConfirm", "LMB"), NSLOCTEXT("IronFieldTactical", "HintLabPlace", "Place"));
		ApplySegment(1, NSLOCTEXT("IronFieldTactical", "HintKeyRotate", "R"), NSLOCTEXT("IronFieldTactical", "HintLabRotate", "Rotate"));
		ApplySegment(2, NSLOCTEXT("IronFieldTactical", "HintKeyCancel", "RMB / Esc"), NSLOCTEXT("IronFieldTactical", "HintLabCancel", "Cancel"));
		SetDividerVisible(HintDiv0.Get(), true);
		SetDividerVisible(HintDiv1.Get(), true);
	}
	else if (ActiveDockIndex == DockIndex_StructureAction)
	{
		ApplySegment(0, NSLOCTEXT("IronFieldTactical", "HintKeyConfirm", "LMB"), NSLOCTEXT("IronFieldTactical", "HintLabDeselect", "Deselect"));
		ApplySegment(1, NSLOCTEXT("IronFieldTactical", "HintKeyCamera", "WASD · MMB · Wheel"), NSLOCTEXT("IronFieldTactical", "HintLabCamera", "Move · Tilt · Zoom"));
		ApplySegment(2, NSLOCTEXT("IronFieldTactical", "HintKeyHero", "Tab"), NSLOCTEXT("IronFieldTactical", "HintLabHero", "Hero"));
		SetDividerVisible(HintDiv0.Get(), true);
		SetDividerVisible(HintDiv1.Get(), true);
	}
	else if (SelectedCount > 0)
	{
		ApplySegment(0, NSLOCTEXT("IronFieldTactical", "HintKeyMove", "RMB / Drag"), NSLOCTEXT("IronFieldTactical", "HintLabMoveFormation", "Move / Formation"));
		ApplySegment(1, NSLOCTEXT("IronFieldTactical", "HintKeyAttack", "RMB Enemy"), NSLOCTEXT("IronFieldTactical", "HintLabAttack", "Attack"));
		ApplySegment(2, NSLOCTEXT("IronFieldTactical", "HintKeyHero", "Tab"), NSLOCTEXT("IronFieldTactical", "HintLabHero", "Hero"));
		SetDividerVisible(HintDiv0.Get(), true);
		SetDividerVisible(HintDiv1.Get(), true);
	}
	else
	{
		ApplySegment(0, NSLOCTEXT("IronFieldTactical", "HintKeySelect", "LMB / Drag"), NSLOCTEXT("IronFieldTactical", "HintLabSelect", "Select"));
		ApplySegment(1, NSLOCTEXT("IronFieldTactical", "HintKeyCamera", "WASD · MMB · Wheel"), NSLOCTEXT("IronFieldTactical", "HintLabCamera", "Move · Tilt · Zoom"));
		ApplySegment(2, NSLOCTEXT("IronFieldTactical", "HintKeyHero", "Tab"), NSLOCTEXT("IronFieldTactical", "HintLabHero", "Hero"));
		SetDividerVisible(HintDiv0.Get(), true);
		SetDividerVisible(HintDiv1.Get(), true);
	}
}

void UIFTacticalHUDWidget::ShowOrderToast(EIFTacticalOrderType OrderType)
{
	if (OrderType == EIFTacticalOrderType::None)
	{
		HideOrderToast();
		return;
	}

	FText Label;
	switch (OrderType)
	{
	case EIFTacticalOrderType::MoveTo:            Label = NSLOCTEXT("IronFieldTactical", "OrderMoveTo", "Moving in Formation"); break;
	case EIFTacticalOrderType::AttackTarget:      Label = NSLOCTEXT("IronFieldTactical", "OrderAttack", "Attacking Target"); break;
	case EIFTacticalOrderType::FollowCommander:   Label = NSLOCTEXT("IronFieldTactical", "OrderFollow", "Escorting Commander"); break;
	case EIFTacticalOrderType::BuildStructure:    Label = NSLOCTEXT("IronFieldTactical", "OrderBuild", "Structure Constructed"); break;
	case EIFTacticalOrderType::RelocateStructure: Label = NSLOCTEXT("IronFieldTactical", "OrderRelocate", "Structure Relocated"); break;
	case EIFTacticalOrderType::DemolishStructure: Label = NSLOCTEXT("IronFieldTactical", "OrderDemolish", "Structure Demolished"); break;
	case EIFTacticalOrderType::RepairStructure:   Label = NSLOCTEXT("IronFieldTactical", "OrderRepair", "Repairing Structure"); break;
	default:                                      HideOrderToast(); return;
	}

	bOrderToastVisible = true;
	if (IsValid(StyleAsset))
	{
		ApplyStatusStripVisual(Label, StyleAsset->SurfaceSelectedWash, StyleAsset->BorderIronSubtle, StyleAsset->ModeActiveUnderlineColor);
	}
	else if (IsValid(StatusStripText) && IsValid(StatusStripBorder))
	{
		StatusStripText->SetText(Label);
		StatusStripBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	if (IsValid(Anim_ToastSlide))
	{
		PlayAnimationForward(Anim_ToastSlide);
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OrderToastTimerHandle);
		// Scale delay by global time dilation so toast real-time duration stays consistent during Tactical slow-mo.
		const float EffectiveDilation = FMath::Max(UGameplayStatics::GetGlobalTimeDilation(this), 0.1f);
		const float TimerDelay = FMath::Max(0.05f, OrderToastDurationSeconds * EffectiveDilation);
		World->GetTimerManager().SetTimer(OrderToastTimerHandle, this, &UIFTacticalHUDWidget::HideOrderToast, TimerDelay, false);
	}
}

void UIFTacticalHUDWidget::HideOrderToast()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OrderToastTimerHandle);
	}

	bOrderToastVisible = false;
	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	if ((!IsValid(Building) || !Building->IsInBuildPlacementMode()) && IsValid(StatusStripBorder))
	{
		StatusStripBorder->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UIFTacticalHUDWidget::SetMarqueeSelectionRect(
	bool bInActive,
	const FVector2D& InStartScreenPos,
	const FVector2D& InCurrentScreenPos,
	const FLinearColor& InFillColor,
	const FLinearColor& InBorderColor,
	float InBorderThickness)
{
	const float ClampedThickness = FMath::Max(0.5f, InBorderThickness);
	const bool bActiveChanged = (bIsMarqueeActive != bInActive);
	const bool bVisualChanged = !MarqueeFillColor.Equals(InFillColor, 0.001f)
		|| !MarqueeBorderColor.Equals(InBorderColor, 0.001f)
		|| !FMath::IsNearlyEqual(MarqueeBorderThickness, ClampedThickness, 0.01f);
	const bool bChanged = bActiveChanged
		|| (bInActive && (bVisualChanged
			|| !MarqueeStartScreenPos.Equals(InStartScreenPos, 0.25f)
			|| !MarqueeCurrentScreenPos.Equals(InCurrentScreenPos, 0.25f)));

	bIsMarqueeActive = bInActive;
	MarqueeStartScreenPos = InStartScreenPos;
	MarqueeCurrentScreenPos = InCurrentScreenPos;
	MarqueeFillColor = InFillColor;
	MarqueeBorderColor = InBorderColor;
	MarqueeBorderThickness = ClampedThickness;

	if (bActiveChanged)
	{
		ForceVolatile(bInActive);
	}

	if (bChanged)
	{
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FVector2D UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(const FVector2D& ViewportPixelPos, float ViewportScale)
{
	return ViewportPixelPos / FMath::Max(0.01f, ViewportScale);
}

int32 UIFTacticalHUDWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	int32 OutLayerId = Super::NativePaint(
		Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (!bIsMarqueeActive)
	{
		return OutLayerId;
	}

	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FVector2D ViewportPixelSize = UWidgetLayoutLibrary::GetViewportSize(this);
	const float FallbackScale = UWidgetLayoutLibrary::GetViewportScale(this);
	const float EffectiveScaleX = (ViewportPixelSize.X > 1.f && LocalSize.X > 1.f)
		? static_cast<float>(ViewportPixelSize.X / LocalSize.X)
		: FallbackScale;
	const float EffectiveScaleY = (ViewportPixelSize.Y > 1.f && LocalSize.Y > 1.f)
		? static_cast<float>(ViewportPixelSize.Y / LocalSize.Y)
		: FallbackScale;
	const FVector2D LocalStart(
		ViewportPixelToWidgetLocal(MarqueeStartScreenPos, EffectiveScaleX).X,
		ViewportPixelToWidgetLocal(MarqueeStartScreenPos, EffectiveScaleY).Y);
	const FVector2D LocalCurrent(
		ViewportPixelToWidgetLocal(MarqueeCurrentScreenPos, EffectiveScaleX).X,
		ViewportPixelToWidgetLocal(MarqueeCurrentScreenPos, EffectiveScaleY).Y);

	const float MinX = FMath::Min(LocalStart.X, LocalCurrent.X);
	const float MinY = FMath::Min(LocalStart.Y, LocalCurrent.Y);
	const float Width = FMath::Abs(LocalCurrent.X - LocalStart.X);
	const float Height = FMath::Abs(LocalCurrent.Y - LocalStart.Y);
	if (Width < 2.f && Height < 2.f)
	{
		return OutLayerId;
	}

	const FSlateBrush* const WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	if (!WhiteBrush)
	{
		return OutLayerId;
	}
	const FVector2D BoxTopLeft(MinX, MinY);
	const FVector2D BoxSize(Width, Height);
	const int32 FillLayer = OutLayerId + 10;
	const int32 BorderLayer = FillLayer + 1;

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		FillLayer,
		AllottedGeometry.ToPaintGeometry(BoxSize, FSlateLayoutTransform(BoxTopLeft)),
		WhiteBrush,
		ESlateDrawEffect::None,
		MarqueeFillColor);

	const float T = FMath::Max(0.5f, MarqueeBorderThickness);
	const float EdgeWidth = FMath::Min(T, FMath::Max(Width, 0.5f));
	const float EdgeHeight = FMath::Min(T, FMath::Max(Height, 0.5f));

	// Top
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BorderLayer,
		AllottedGeometry.ToPaintGeometry(FVector2D(Width, EdgeHeight), FSlateLayoutTransform(BoxTopLeft)),
		WhiteBrush,
		ESlateDrawEffect::None,
		MarqueeBorderColor);
	// Bottom
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BorderLayer,
		AllottedGeometry.ToPaintGeometry(FVector2D(Width, EdgeHeight), FSlateLayoutTransform(FVector2D(MinX, MinY + FMath::Max(0.f, Height - EdgeHeight)))),
		WhiteBrush,
		ESlateDrawEffect::None,
		MarqueeBorderColor);
	// Left
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BorderLayer,
		AllottedGeometry.ToPaintGeometry(FVector2D(EdgeWidth, Height), FSlateLayoutTransform(BoxTopLeft)),
		WhiteBrush,
		ESlateDrawEffect::None,
		MarqueeBorderColor);
	// Right
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BorderLayer,
		AllottedGeometry.ToPaintGeometry(FVector2D(EdgeWidth, Height), FSlateLayoutTransform(FVector2D(MinX + FMath::Max(0.f, Width - EdgeWidth), MinY))),
		WhiteBrush,
		ESlateDrawEffect::None,
		MarqueeBorderColor);

	return BorderLayer;
}

void UIFTacticalHUDWidget::ApplyStatusStripVisual(
	const FText& Label,
	const FLinearColor& Fill,
	const FLinearColor& Border,
	const FLinearColor& TextColor)
{
	if (IsValid(StatusStripText))
	{
		StatusStripText->SetText(Label);
		StatusStripText->SetColorAndOpacity(FSlateColor(TextColor));
	}
	if (IsValid(StatusStripBorder) && IsValid(StyleAsset))
	{
		StatusStripBorder->SetBrush(StyleAsset->MakeFrameBrush(Fill));
		StatusStripBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (IsValid(StatusStripOutline) && IsValid(StyleAsset))
	{
		StatusStripOutline->SetBrush(StyleAsset->MakeBorderBrush(Border));
	}
}
