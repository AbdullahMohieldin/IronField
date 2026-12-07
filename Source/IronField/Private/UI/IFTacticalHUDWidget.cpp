#include "UI/IFTacticalHUDWidget.h"

#include "Animation/WidgetAnimation.h"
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

	if (IsValid(ModeStatusText))
	{
		ModeStatusText->SetText(NSLOCTEXT("IronFieldTactical", "ModeTitle", "TACTICAL COMMAND  ·  [Tab] Return"));
	}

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
		StructureActionBarWidget->OnToggleGateRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleToggleGateRequested);
		StructureActionBarWidget->OnRecruitWorkerRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleRecruitWorkerRequested);
		StructureActionBarWidget->OnRecruitCombatUnitRequested.BindUObject(this, &UIFTacticalHUDWidget::HandleRecruitCombatUnitRequested);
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
		SquadCommandBarWidget->SetSelectedSoldierCount(InTacticalComponent->GetSelectedSoldierCount());
		SquadCommandBarWidget->SetActiveFormation(InTacticalComponent->GetActiveFormationType());
	}

	RefreshActiveDockTab();
	UpdateControlsHintText();
}

void UIFTacticalHUDWidget::UnbindFromTacticalComponent()
{
	HideOrderToast();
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

	Building->EnsureBuildableStructuresLoaded();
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

	if (IsValid(SquadCommandBarWidget))
	{
		SquadCommandBarWidget->SetSelectedSoldierCount(SelectedUnitCount);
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
		case EIFPlacementSnapState::SnappedToCorner:  StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapCorner", "SNAPPED TO CORNER"); break;
		case EIFPlacementSnapState::SnappedToWall:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapWall", "SNAPPED TO WALL"); break;
		case EIFPlacementSnapState::SnappedToWalkway: StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapWalkway", "SNAPPED TO WALKWAY"); break;
		case EIFPlacementSnapState::SnappedToGate:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildSnapGate", "SNAPPED TO GATE ARCHWAY"); break;
		default:                                      StatusText = NSLOCTEXT("IronFieldTactical", "BuildReady", "READY TO PLACE"); break;
		}
	}
	else
	{
		switch (Building->GetLastInvalidReason())
		{
		case EIFPlacementInvalidReason::RequiresWallAttachment:   StatusText = NSLOCTEXT("IronFieldTactical", "BuildReqWall", "ATTACH TO AN EXISTING WALL"); break;
		case EIFPlacementInvalidReason::RequiresCornerAttachment: StatusText = NSLOCTEXT("IronFieldTactical", "BuildReqCorner", "ATTACH TO A WALL CORNER"); break;
		case EIFPlacementInvalidReason::RequiresGateArchway:      StatusText = NSLOCTEXT("IronFieldTactical", "BuildReqGate", "ATTACH INSIDE A GATE ARCHWAY"); break;
		case EIFPlacementInvalidReason::GateAlreadyHasDoor:       StatusText = NSLOCTEXT("IronFieldTactical", "BuildGateHasDoor", "GATE ALREADY HAS A DOOR"); break;
		case EIFPlacementInvalidReason::HostHasMountedChildren:   StatusText = NSLOCTEXT("IronFieldTactical", "BuildHostHasChildren", "REMOVE MOUNTED PIECES FIRST"); break;
		case EIFPlacementInvalidReason::OutsideOwnedTerritory:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildOutsideTerr", "OUTSIDE TERRITORY"); break;
		case EIFPlacementInvalidReason::HeroNotInTerritory:       StatusText = NSLOCTEXT("IronFieldTactical", "BuildHeroOut", "MOVE COMMANDER INTO TERRITORY"); break;
		case EIFPlacementInvalidReason::KeepAlreadyExists:        StatusText = NSLOCTEXT("IronFieldTactical", "BuildKeepExists", "TERRITORY ALREADY HAS A KEEP"); break;
		case EIFPlacementInvalidReason::TooCloseToFlag:           StatusText = NSLOCTEXT("IronFieldTactical", "BuildFlag", "TOO CLOSE TO FLAG"); break;
		case EIFPlacementInvalidReason::SlopeTooSteep:            StatusText = NSLOCTEXT("IronFieldTactical", "BuildSlopeSteep", "TERRAIN TOO STEEP"); break;
		case EIFPlacementInvalidReason::BlockedByObstacle:        StatusText = NSLOCTEXT("IronFieldTactical", "BuildBlockedStruct", "BLOCKED BY STRUCTURE"); break;
		case EIFPlacementInvalidReason::BlockedByUnit:            StatusText = NSLOCTEXT("IronFieldTactical", "BuildBlockedUnit", "UNIT IN THE WAY"); break;
		case EIFPlacementInvalidReason::InsufficientResources:    StatusText = NSLOCTEXT("IronFieldTactical", "BuildNoResources", "NOT ENOUGH RESOURCES"); break;
		default:                                                  StatusText = NSLOCTEXT("IronFieldTactical", "BuildInvalidLoc", "INVALID LOCATION"); break;
		}
	}

	bOrderToastVisible = false;
	if (IsValid(StyleAsset))
	{
		ApplyStatusStripVisual(
			StatusText,
			bIsValidPlacement ? StyleAsset->StateValidSageFill : StyleAsset->StateInvalidTerracottaFill,
			bIsValidPlacement ? StyleAsset->StateValidSageBorder : StyleAsset->StateInvalidTerracottaBorder,
			bIsValidPlacement ? StyleAsset->StateValidSageText : StyleAsset->StateInvalidTerracottaText);
	}
	else if (IsValid(StatusStripText) && IsValid(StatusStripBorder))
	{
		StatusStripText->SetText(StatusText);
		StatusStripBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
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
		const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
		AIFGateDoor* const GateDoor = IsValid(Building) ? Building->ResolveGateDoorForStructure(SelectedStructure) : nullptr;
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

void UIFTacticalHUDWidget::HandleToggleGateRequested()
{
	if (const UIFBuildingComponent* const Building = BoundBuildingComponent.Get())
	{
		if (AIFGateDoor* const GateDoor = Building->ResolveGateDoorForStructure(Building->GetSelectedStructure()))
		{
			GateDoor->ToggleGateOpen();
			if (IsValid(StructureActionBarWidget))
			{
				StructureActionBarWidget->RefreshGateDoorLabel(GateDoor);
			}
		}
	}
}

void UIFTacticalHUDWidget::HandleRecruitWorkerRequested()
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			AIFStructure* const SelectedKeep = BoundBuildingComponent.IsValid()
				? BoundBuildingComponent->GetSelectedStructure()
				: nullptr;
			Recruit->RequestRecruit(IFTeamIds::TeamA, EIFRecruitUnitType::Worker, SelectedKeep);
		}
	}
}

void UIFTacticalHUDWidget::HandleRecruitCombatUnitRequested()
{
	if (const UWorld* const World = GetWorld())
	{
		if (UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>())
		{
			AIFStructure* const SelectedKeep = BoundBuildingComponent.IsValid()
				? BoundBuildingComponent->GetSelectedStructure()
				: nullptr;
			Recruit->RequestRecruit(IFTeamIds::TeamA, EIFRecruitUnitType::CombatUnit, SelectedKeep);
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
	const bool bSquadSelected = !bPlacing && !bStructSelected && IsValid(Tactical) && Tactical->GetSelectedSoldierCount() > 0;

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
	if (!IsValid(ControlsHintText))
	{
		return;
	}

	const UIFBuildingComponent* const Building = BoundBuildingComponent.Get();
	const UIFTacticalCommandComponent* const Tactical = BoundTacticalComponent.Get();
	const bool bPlacing = IsValid(Building) && Building->IsInBuildPlacementMode();
	const bool bRelocating = bPlacing && Building->IsRelocatingStructure();
	const int32 SelectedCount = IsValid(Tactical) ? Tactical->GetSelectedSoldierCount() : 0;

	if (bRelocating)
	{
		ControlsHintText->SetText(NSLOCTEXT("IronFieldTactical", "HintRelocate", "[LMB] Confirm Relocate  ·  [R] Rotate  ·  [RMB / Esc] Cancel"));
	}
	else if (bPlacing)
	{
		const UIFStructureDataAsset* const ActiveDA = Building->GetActiveBuildData();
		const bool bCanRotate = !IsValid(ActiveDA)
			|| (ActiveDA->PlacementRule != EIFPlacementRule::CornerWalkwayOnly
				&& ActiveDA->PlacementRule != EIFPlacementRule::GateOpeningOnly);
		ControlsHintText->SetText(bCanRotate
			? NSLOCTEXT("IronFieldTactical", "HintPlaceRotate", "[LMB] Place  ·  [R] Rotate  ·  [RMB / Esc] Cancel")
			: NSLOCTEXT("IronFieldTactical", "HintPlaceSimple", "[LMB] Place  ·  [RMB / Esc] Cancel"));
	}
	else if (ActiveDockIndex == DockIndex_StructureAction)
	{
		ControlsHintText->SetText(NSLOCTEXT("IronFieldTactical", "HintStructure", "[LMB] Deselect  ·  [WASD / Wheel / Q·E] Camera"));
	}
	else if (SelectedCount > 0)
	{
		ControlsHintText->SetText(NSLOCTEXT("IronFieldTactical", "HintSquad", "[RMB] Move & Face  ·  [RMB Enemy] Attack  ·  [1/2/3] Formation"));
	}
	else
	{
		ControlsHintText->SetText(NSLOCTEXT("IronFieldTactical", "HintIdle", "[LMB / Drag] Select  ·  [WASD / Wheel / Q·E] Camera"));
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
	case EIFTacticalOrderType::GatherResource:    Label = NSLOCTEXT("IronFieldTactical", "OrderGather", "Gathering Resource"); break;
	default:                                      HideOrderToast(); return;
	}

	bOrderToastVisible = true;
	if (IsValid(StyleAsset))
	{
		ApplyStatusStripVisual(Label, StyleAsset->SurfaceSelectedWash, StyleAsset->BorderBrassMuted, StyleAsset->BorderGoldActive);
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
