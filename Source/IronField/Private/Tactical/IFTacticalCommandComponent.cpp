#include "Tactical/IFTacticalCommandComponent.h"

#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Castle/IFBuildingComponent.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Core/IFLog.h"
#include "Core/IFPlayerController.h"
#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Tactical/IFTacticalCameraRig.h"
#include "Tactical/IFTacticalCursorQuery.h"
#include "TimerManager.h"
#include "UI/IFTacticalHUD.h"
#include "UI/IFTacticalHUDWidget.h"

namespace
{
	// These are the authored rim radii in the normalized decal mask.
	constexpr double ArcRimRatio = 0.985;
	constexpr double SlotRimRatio = 0.77;
}

UIFTacticalCommandComponent::UIFTacticalCommandComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	TacticalCameraRigClass = AIFTacticalCameraRig::StaticClass();
}

void UIFTacticalCommandComponent::BeginPlay()
{
	Super::BeginPlay();

	if (FSlateApplication::IsInitialized())
	{
		AppActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(
			this, &UIFTacticalCommandComponent::HandleApplicationActivationChanged);
	}

	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->OnBuildPlacementModeChanged.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleBuildPlacementModeChanged);
	}

	RequestTacticalAssets();
}

void UIFTacticalCommandComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AppActivationHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(AppActivationHandle);
		AppActivationHandle.Reset();
	}

	if (TacticalAssetsLoadHandle.IsValid())
	{
		TacticalAssetsLoadHandle->CancelHandle();
		TacticalAssetsLoadHandle.Reset();
	}

	CleanupOrderMarkerVFX();
	HideFiringArcIndicators();
	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->OnBuildPlacementModeChanged.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleBuildPlacementModeChanged);
		Building->CancelBuildPlacement();
		Building->ClearSelectedStructure();
	}
	CancelMarqueeSelection();
	CancelFormationDragPreview();
	bCommandHandledOnPress = false;
	ClearHighlightedHostileTarget();
	ClearHighlightedHostileStructure();
	ClearSelection();
	RemoveTacticalMappingContext();

	FormationPreviewDecals.Reset();
	FormationPreviewMaterial = nullptr;
	FiringArcDecals.Reset();

	if (IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->ForceResetTimeDilation();
		TacticalCameraRig->Destroy();
		TacticalCameraRig = nullptr;
	}
	else if (IsValid(GetWorld()))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}

	if (IsValid(TacticalHUDWidget))
	{
		TacticalHUDWidget->UnbindFromTacticalComponent();
		TacticalHUDWidget->RemoveFromParent();
		TacticalHUDWidget = nullptr;
	}

	BoundInputActions.Reset();
	bIsTacticalModeActive = false;

	Super::EndPlay(EndPlayReason);
}

void UIFTacticalCommandComponent::SetupControllerInput(UInputComponent* PlayerInputComponent)
{
	BoundInputActions.Reset();

	if (!IsValid(PlayerInputComponent))
	{
		return;
	}

	// Raw Tab acts only as fallback before IA_ToggleTacticalMode is assigned so it never double-binds.
	if (ToggleTacticalModeAction.IsNull())
	{
		PlayerInputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &UIFTacticalCommandComponent::ToggleTacticalMode);
	}
	if (RotateBuildAction.IsNull())
	{
		PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &UIFTacticalCommandComponent::HandleRotateBuildInput);
	}
	PlayerInputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &UIFTacticalCommandComponent::HandleEscapeCancelInput);

	BindTacticalInputActions();
}

void UIFTacticalCommandComponent::RequestTacticalAssets()
{
	TArray<FSoftObjectPath> AssetPaths;
	auto AddIfValid = [&AssetPaths](const auto& SoftRef)
	{
		if (!SoftRef.IsNull())
		{
			AssetPaths.AddUnique(SoftRef.ToSoftObjectPath());
		}
	};

	AddIfValid(TacticalMappingContext);
	AddIfValid(ToggleTacticalModeAction);
	AddIfValid(PanAction);
	AddIfValid(ZoomAction);
	AddIfValid(RotateAction);
	AddIfValid(SelectAction);
	AddIfValid(SelectModifierAction);
	AddIfValid(CommandAction);
	AddIfValid(FormationLineAction);
	AddIfValid(FormationSquareAction);
	AddIfValid(FormationCircleAction);
	AddIfValid(FiringArcMaterial);
	AddIfValid(MoveOrderCascadeVFX);
	AddIfValid(AttackOrderCascadeVFX);
	AddIfValid(FollowOrderCascadeVFX);
	AddIfValid(TacticalHUDWidgetClass);
	AddIfValid(RotateBuildAction);

	if (AssetPaths.IsEmpty())
	{
		return;
	}

	TacticalAssetsLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetPaths,
		FStreamableDelegate::CreateUObject(this, &UIFTacticalCommandComponent::HandleTacticalAssetsLoaded));
}

void UIFTacticalCommandComponent::HandleTacticalAssetsLoaded()
{
	// Retain TacticalAssetsLoadHandle until EndPlay so soft-referenced tactical inputs, meshes, and VFX stay resident.
	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->EnsureBuildableStructuresLoaded();
	}

	BindTacticalInputActions();
	EnsureTacticalHUDWidgetCreated();
	if (IsValid(TacticalHUDWidget))
	{
		TacticalHUDWidget->RefreshTacticalAndPromptVisibility(bIsTacticalModeActive);
	}
	if (const AIFPlayerController* const PC = GetOwningPlayerController())
	{
		if (AIFPlayerCharacter* const PlayerChar = Cast<AIFPlayerCharacter>(PC->GetPawn()))
		{
			PlayerChar->RefreshInteractionPrompt();
		}
	}
	bPreviewDirty = true;
	WarmFormationPreviewDecals();
	RefreshFiringArcIndicators();
}

void UIFTacticalCommandComponent::BindTacticalInputActions()
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	UEnhancedInputComponent* const EnhancedInput = IsValid(PC) ? Cast<UEnhancedInputComponent>(PC->InputComponent) : nullptr;
	if (!IsValid(EnhancedInput))
	{
		return;
	}

	auto ClaimAction = [this](UInputAction* Action) -> bool
	{
		if (!IsValid(Action))
		{
			return false;
		}
		const TObjectKey<UInputAction> Key(Action);
		if (BoundInputActions.Contains(Key))
		{
			return false;
		}
		BoundInputActions.Add(Key);
		return true;
	};

	if (UInputAction* const ToggleAction = ToggleTacticalModeAction.Get(); ClaimAction(ToggleAction))
	{
		EnhancedInput->BindAction(ToggleAction, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::ToggleTacticalMode);
	}

	if (UInputAction* const Pan = PanAction.Get(); ClaimAction(Pan))
	{
		EnhancedInput->BindAction(Pan, ETriggerEvent::Triggered, this, &UIFTacticalCommandComponent::HandlePanInput);
		EnhancedInput->BindAction(Pan, ETriggerEvent::Completed, this, &UIFTacticalCommandComponent::HandlePanStopped);
		EnhancedInput->BindAction(Pan, ETriggerEvent::Canceled, this, &UIFTacticalCommandComponent::HandlePanStopped);
	}

	if (UInputAction* const Zoom = ZoomAction.Get(); ClaimAction(Zoom))
	{
		EnhancedInput->BindAction(Zoom, ETriggerEvent::Triggered, this, &UIFTacticalCommandComponent::HandleZoomInput);
	}

	if (UInputAction* const Rotate = RotateAction.Get(); ClaimAction(Rotate))
	{
		EnhancedInput->BindAction(Rotate, ETriggerEvent::Triggered, this, &UIFTacticalCommandComponent::HandleRotateInput);
		EnhancedInput->BindAction(Rotate, ETriggerEvent::Completed, this, &UIFTacticalCommandComponent::HandleRotateStopped);
		EnhancedInput->BindAction(Rotate, ETriggerEvent::Canceled, this, &UIFTacticalCommandComponent::HandleRotateStopped);
	}

	if (UInputAction* const Select = SelectAction.Get(); ClaimAction(Select))
	{
		EnhancedInput->BindAction(Select, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleSelectStarted);
		EnhancedInput->BindAction(Select, ETriggerEvent::Triggered, this, &UIFTacticalCommandComponent::HandleSelectTriggered);
		EnhancedInput->BindAction(Select, ETriggerEvent::Completed, this, &UIFTacticalCommandComponent::HandleSelectCompleted);
		EnhancedInput->BindAction(Select, ETriggerEvent::Canceled, this, &UIFTacticalCommandComponent::CancelMarqueeSelection);
	}

	if (UInputAction* const SelectMod = SelectModifierAction.Get(); ClaimAction(SelectMod))
	{
		EnhancedInput->BindAction(SelectMod, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleSelectModifierStarted);
		EnhancedInput->BindAction(SelectMod, ETriggerEvent::Completed, this, &UIFTacticalCommandComponent::HandleSelectModifierCompleted);
		EnhancedInput->BindAction(SelectMod, ETriggerEvent::Canceled, this, &UIFTacticalCommandComponent::HandleSelectModifierCompleted);
	}

	if (UInputAction* const Command = CommandAction.Get(); ClaimAction(Command))
	{
		EnhancedInput->BindAction(Command, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleCommandStarted);
		EnhancedInput->BindAction(Command, ETriggerEvent::Triggered, this, &UIFTacticalCommandComponent::HandleCommandTriggered);
		EnhancedInput->BindAction(Command, ETriggerEvent::Completed, this, &UIFTacticalCommandComponent::HandleCommandCompleted);
		EnhancedInput->BindAction(Command, ETriggerEvent::Canceled, this, &UIFTacticalCommandComponent::CancelFormationDragPreview);
	}

	if (UInputAction* const LineAct = FormationLineAction.Get(); ClaimAction(LineAct))
	{
		EnhancedInput->BindAction(LineAct, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleFormationLineInput);
	}

	if (UInputAction* const SquareAct = FormationSquareAction.Get(); ClaimAction(SquareAct))
	{
		EnhancedInput->BindAction(SquareAct, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleFormationSquareInput);
	}

	if (UInputAction* const CircleAct = FormationCircleAction.Get(); ClaimAction(CircleAct))
	{
		EnhancedInput->BindAction(CircleAct, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleFormationCircleInput);
	}

	if (UInputAction* const RotateBuildAct = RotateBuildAction.Get(); ClaimAction(RotateBuildAct))
	{
		EnhancedInput->BindAction(RotateBuildAct, ETriggerEvent::Started, this, &UIFTacticalCommandComponent::HandleRotateBuildInput);
	}
}

void UIFTacticalCommandComponent::ToggleTacticalMode()
{
	if (bIsTacticalModeActive)
	{
		ExitTacticalMode(false);
	}
	else
	{
		EnterTacticalMode();
	}
}

void UIFTacticalCommandComponent::EnterTacticalMode()
{
	if (bIsTacticalModeActive)
	{
		return;
	}

	AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC) || PC->IsGameOverActive() || UGameplayStatics::IsGamePaused(this))
	{
		return;
	}

	AIFPlayerCharacter* const PlayerChar = Cast<AIFPlayerCharacter>(PC->GetPawn());
	if (!IsValid(PlayerChar) || PlayerChar->IsDead())
	{
		return;
	}

	AIFTacticalCameraRig* const Rig = EnsureCameraRigSpawned();
	if (!IsValid(Rig))
	{
		return;
	}

	bIsTacticalModeActive = true;
	bIsSelectModifierHeld = false;
	bCommandHandledOnPress = false;

	PlayerChar->EnterTacticalStandby();
	AddTacticalMappingContext();
	PC->ApplyTacticalInputMode();

	const float StartDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	const float TargetDilation = FMath::Clamp(TacticalTimeDilation, 0.1f, 1.f);
	Rig->ActivateTacticalCamera(PlayerChar, PC->GetControlRotation().Yaw, TargetDilation, TimeDilationRampSeconds);
	SyncOrderMarkerTimeDilation(TargetDilation);

	const float CompensatedBlendIn = ComputeDilatedBlendTime(CameraBlendInSeconds, StartDilation, TargetDilation);
	PC->SetViewTargetWithBlend(Rig, CompensatedBlendIn, EViewTargetBlendFunction::VTBlend_Cubic);

	PruneInvalidUnits();
	SelectionState.SetSelectedUnitRingsVisible(true);
	WarmFormationPreviewDecals();

	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->EnsureBuildableStructuresLoaded();
	}
	ShowTacticalHUDWidget();
	OnTacticalModeChanged.Broadcast(true);
	RefreshFiringArcIndicators();

	UE_LOG(LogIronField, Log, TEXT("[IF-Tactical] Entered Tactical Command Mode (dilation=%.2f)."), TargetDilation);
}

void UIFTacticalCommandComponent::ExitTacticalMode(bool bImmediateSnap)
{
	if (!bIsTacticalModeActive)
	{
		if (bImmediateSnap && IsValid(TacticalCameraRig))
		{
			TacticalCameraRig->ForceResetTimeDilation();
		}
		return;
	}

	bIsTacticalModeActive = false;
	bIsSelectModifierHeld = false;
	bCommandHandledOnPress = false;
	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->CancelBuildPlacement();
		Building->ClearSelectedStructure();
	}
	CancelMarqueeSelection();
	CancelFormationDragPreview();
	HideFiringArcIndicators();
	ClearHighlightedHostileTarget();
	ClearHighlightedHostileStructure();
	SelectionState.SetSelectedUnitRingsVisible(false);

	AIFPlayerController* const PC = GetOwningPlayerController();
	AIFPlayerCharacter* const PlayerChar = IsValid(PC) ? Cast<AIFPlayerCharacter>(PC->GetPawn()) : nullptr;

	RemoveTacticalMappingContext();

	if (IsValid(TacticalCameraRig))
	{
		if (bImmediateSnap)
		{
			TacticalCameraRig->ForceResetTimeDilation();
		}
		else
		{
			TacticalCameraRig->DeactivateTacticalCamera(TimeDilationRampSeconds);
		}
	}
	else if (IsValid(GetWorld()))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}
	SyncOrderMarkerTimeDilation(1.f);

	if (IsValid(PlayerChar))
	{
		PlayerChar->ExitTacticalStandby();
		if (IsValid(PC))
		{
			const float StartDilation = UGameplayStatics::GetGlobalTimeDilation(this);
			const float BlendOut = bImmediateSnap ? 0.f : ComputeDilatedBlendTime(CameraBlendOutSeconds, StartDilation, 1.f);
			PC->SetViewTargetWithBlend(PlayerChar, BlendOut, EViewTargetBlendFunction::VTBlend_Cubic);
		}
	}

	if (IsValid(PC) && !PC->IsGameOverActive() && !UGameplayStatics::IsGamePaused(this))
	{
		// Do not flush keys on Tab exit so holding Tab cannot re-trigger Started.
		PC->ApplyGameplayInputMode(false);
	}

	HideTacticalHUDWidget();
	OnTacticalModeChanged.Broadcast(false);

	UE_LOG(LogIronField, Log, TEXT("[IF-Tactical] Exited Tactical Command Mode."));
}

void UIFTacticalCommandComponent::HandleMatchPausedChanged(bool bIsPaused)
{
	bIsSelectModifierHeld = false;
	if (bIsPaused)
	{
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->CancelBuildPlacement();
		}
		CancelMarqueeSelection();
		CancelFormationDragPreview();
		if (IsValid(TacticalCameraRig))
		{
			TacticalCameraRig->ClearControlInputs();
		}
	}
}

void UIFTacticalCommandComponent::CancelMarqueeSelection()
{
	SelectionState.CancelMarquee();
	UpdateHUDMarqueeRect(false);
}

void UIFTacticalCommandComponent::CancelFormationDragPreview()
{
	const bool bWasDragging = bIsFormationDragging;
	bIsCommandPressed = false;
	bIsFormationDragging = false;
	bHasCommandRay = false;
	bPreviewDirty = true;
	PreviewMembers.Reset();
	PreviewPlan.Reset();
	if (bWasDragging)
	{
		HideIndicatorDecals(FormationPreviewDecals);
		UpdateHUDFormationPreview(false);
		RefreshFiringArcIndicators();
	}
}

void UIFTacticalCommandComponent::ClearSelection()
{
	if (SelectionState.ClearSelection([this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); }))
	{
		BroadcastSelectionCount();
	}
	HideFiringArcIndicators();
}

void UIFTacticalCommandComponent::SetActiveFormationType(EIFTacticalFormationType NewFormationType)
{
	const bool bChanged = (ActiveFormationType != NewFormationType);
	ActiveFormationType = NewFormationType;
	if (bChanged)
	{
		OnFormationTypeChanged.Broadcast(ActiveFormationType);
	}

	if (bIsTacticalModeActive && bIsFormationDragging)
	{
		UpdateFormationDragPreview();
	}
	else if (bIsTacticalModeActive && SelectionState.GetSelectedUnitCount() > 0)
	{
		ReformSelectedSquadInActiveFormation();
	}
}

int32 UIFTacticalCommandComponent::GetSelectedUnitCount() const
{
	return SelectionState.GetSelectedUnitCount();
}

AIFTacticalCameraRig* UIFTacticalCommandComponent::EnsureCameraRigSpawned()
{
	if (IsValid(TacticalCameraRig))
	{
		return TacticalCameraRig;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return nullptr;
	}

	UClass* RigClass = TacticalCameraRigClass.Get();
	if (!IsValid(RigClass))
	{
		RigClass = AIFTacticalCameraRig::StaticClass();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TacticalCameraRig = World->SpawnActor<AIFTacticalCameraRig>(RigClass, FTransform::Identity, SpawnParams);
	return TacticalCameraRig;
}

void UIFTacticalCommandComponent::EnsureTacticalHUDWidgetCreated()
{
	if (IsValid(TacticalHUDWidget))
	{
		return;
	}

	AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC) || !PC->IsLocalController())
	{
		return;
	}

	UClass* const WidgetClass = TacticalHUDWidgetClass.Get();
	if (!IsValid(WidgetClass))
	{
		return;
	}

	TacticalHUDWidget = CreateWidget<UIFTacticalHUDWidget>(PC, WidgetClass);
	if (IsValid(TacticalHUDWidget))
	{
		TacticalHUDWidget->BindToTacticalComponent(this);
		TacticalHUDWidget->AddToViewport();
		TacticalHUDWidget->RefreshTacticalAndPromptVisibility(bIsTacticalModeActive);
	}
}

void UIFTacticalCommandComponent::ShowTacticalHUDWidget()
{
	EnsureTacticalHUDWidgetCreated();
	if (IsValid(TacticalHUDWidget))
	{
		TacticalHUDWidget->RefreshTacticalAndPromptVisibility(true);
	}
}

void UIFTacticalCommandComponent::HideTacticalHUDWidget()
{
	if (IsValid(TacticalHUDWidget))
	{
		TacticalHUDWidget->RefreshTacticalAndPromptVisibility(false);
	}
}

void UIFTacticalCommandComponent::AddTacticalMappingContext()
{
	UInputMappingContext* const MappingContext = TacticalMappingContext.Get();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(MappingContext) || !IsValid(PC))
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* const InputSubsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		InputSubsystem->AddMappingContext(MappingContext, TacticalMappingPriority);
	}
}

void UIFTacticalCommandComponent::RemoveTacticalMappingContext()
{
	UInputMappingContext* const MappingContext = TacticalMappingContext.Get();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(MappingContext) || !IsValid(PC))
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* const InputSubsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		InputSubsystem->RemoveMappingContext(MappingContext);
	}
}

void UIFTacticalCommandComponent::HandlePanInput(const FInputActionValue& Value)
{
	if (bIsTacticalModeActive && IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->SetPanInput(Value.Get<FVector2D>());
	}
}

void UIFTacticalCommandComponent::HandlePanStopped()
{
	if (IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->SetPanInput(FVector2D::ZeroVector);
	}
}

void UIFTacticalCommandComponent::HandleZoomInput(const FInputActionValue& Value)
{
	if (bIsTacticalModeActive && IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->AddZoomInput(Value.Get<float>());
	}
}

void UIFTacticalCommandComponent::HandleRotateInput(const FInputActionValue& Value)
{
	if (bIsTacticalModeActive && IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->SetYawInput(Value.Get<float>());
	}
}

void UIFTacticalCommandComponent::HandleRotateStopped()
{
	if (IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->SetYawInput(0.f);
	}
}

void UIFTacticalCommandComponent::HandleSelectStarted()
{
	if (!bIsTacticalModeActive)
	{
		return;
	}

	if (UIFBuildingComponent* const Building = GetBuildingComponent(); IsValid(Building) && Building->IsInBuildPlacementMode())
	{
		Building->TryConfirmPlacement();
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC))
	{
		return;
	}

	float MouseX = 0.f;
	float MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}

	SelectionState.BeginMarqueePress(FVector2D(MouseX, MouseY));
	UpdateHUDMarqueeRect(false);
}

void UIFTacticalCommandComponent::HandleSelectTriggered()
{
	if (!bIsTacticalModeActive || !SelectionState.IsSelectPressed())
	{
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC))
	{
		return;
	}

	float MouseX = 0.f;
	float MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY))
	{
		return;
	}

	if (SelectionState.UpdateMarqueeDrag(FVector2D(MouseX, MouseY), MarqueeDragThresholdPixels))
	{
		UpdateHUDMarqueeRect(true);
	}
}

void UIFTacticalCommandComponent::HandleSelectCompleted()
{
	if (!bIsTacticalModeActive || !SelectionState.IsSelectPressed())
	{
		CancelMarqueeSelection();
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	float MouseX = SelectionState.GetMarqueeCurrentScreenPos().X;
	float MouseY = SelectionState.GetMarqueeCurrentScreenPos().Y;
	if (IsValid(PC))
	{
		PC->GetMousePosition(MouseX, MouseY);
	}

	const bool bWasMarquee = SelectionState.IsMarqueeDragging();
	const FVector2D StartPos = SelectionState.GetMarqueeStartScreenPos();
	const FVector2D EndPos(MouseX, MouseY);

	CancelMarqueeSelection();

	if (bWasMarquee)
	{
		PerformMarqueeSelection(StartPos, EndPos);
	}
	else
	{
		PerformSingleClickSelection();
	}
}

void UIFTacticalCommandComponent::HandleSelectModifierStarted()
{
	bIsSelectModifierHeld = true;
}

void UIFTacticalCommandComponent::HandleSelectModifierCompleted()
{
	bIsSelectModifierHeld = false;
}

void UIFTacticalCommandComponent::HandleFormationLineInput()
{
	const UIFBuildingComponent* const Building = GetBuildingComponent();
	if (bIsTacticalModeActive && (!IsValid(Building) || !Building->IsInBuildPlacementMode()))
	{
		SetActiveFormationType(EIFTacticalFormationType::Line);
	}
}

void UIFTacticalCommandComponent::HandleFormationSquareInput()
{
	const UIFBuildingComponent* const Building = GetBuildingComponent();
	if (bIsTacticalModeActive && (!IsValid(Building) || !Building->IsInBuildPlacementMode()))
	{
		SetActiveFormationType(EIFTacticalFormationType::Square);
	}
}

void UIFTacticalCommandComponent::HandleFormationCircleInput()
{
	const UIFBuildingComponent* const Building = GetBuildingComponent();
	if (bIsTacticalModeActive && (!IsValid(Building) || !Building->IsInBuildPlacementMode()))
	{
		SetActiveFormationType(EIFTacticalFormationType::Circle);
	}
}

void UIFTacticalCommandComponent::HandleRotateBuildInput()
{
	if (UIFBuildingComponent* const Building = GetBuildingComponent(); bIsTacticalModeActive && IsValid(Building) && Building->IsInBuildPlacementMode())
	{
		Building->RotateBuildPreview(IsSelectModifierDown());
	}
}

void UIFTacticalCommandComponent::HandleEscapeCancelInput()
{
	if (UIFBuildingComponent* const Building = GetBuildingComponent(); bIsTacticalModeActive && IsValid(Building) && Building->IsInBuildPlacementMode())
	{
		Building->CancelBuildPlacement();
	}
}

void UIFTacticalCommandComponent::HandleApplicationActivationChanged(bool bIsAppActive)
{
	if (!bIsAppActive)
	{
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->CancelBuildPlacement();
		}
		CancelMarqueeSelection();
		CancelFormationDragPreview();
		bIsSelectModifierHeld = false;
		if (IsValid(TacticalCameraRig))
		{
			TacticalCameraRig->ClearControlInputs();
		}
	}
}

void UIFTacticalCommandComponent::PerformSingleClickSelection()
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(PC) || !IsValid(PlayerPawn))
	{
		return;
	}

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDir = FVector::ForwardVector;
	if (!PC->DeprojectMousePositionToWorld(RayOrigin, RayDir))
	{
		return;
	}

	AActor* const HitActor = FIFTacticalCursorQuery::FindBestPawnUnderCursor(
		GetWorld(),
		RayOrigin,
		RayDir,
		CommandTraceDistance,
		PawnClickToleranceRadius,
		TacticalCameraRig,
		[PlayerPawn](const AActor* Candidate)
		{
			if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Candidate))
			{
				return Unit->IsAlive() && IFTeamUtils::AreFriendly(PlayerPawn, Unit);
			}
			return false;
		});

	AIFUnitCharacter* const HitUnit = Cast<AIFUnitCharacter>(HitActor);
	const bool bShiftDown = IsSelectModifierDown();

	if (IsValid(HitUnit))
	{
		const double Now = FPlatformTime::Seconds();
		constexpr double DoubleClickSeconds = 0.36;
		if (!bShiftDown && LastClickedUnit.Get() == HitUnit && Now - LastUnitClickSeconds <= DoubleClickSeconds)
		{
			LastClickedUnit.Reset();
			SelectVisibleUnitsOfType(HitUnit);
			return;
		}
		LastClickedUnit = bShiftDown ? nullptr : HitUnit;
		LastUnitClickSeconds = Now;
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->ClearSelectedStructure();
		}

		// Pure unit-level RTS selection: single click selects only the clicked unit.
		if (bShiftDown)
		{
			if (SelectionState.ToggleUnitInSelection(
				HitUnit,
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); },
				[this](AIFUnitCharacter* S) { UnbindUnitDeath(S); }))
			{
				BroadcastSelectionCount();
			}
		}
		else
		{
			SelectionState.ReplaceSelection(
				{ HitUnit },
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); },
				[this](AIFUnitCharacter* S) { UnbindUnitDeath(S); });
			BroadcastSelectionCount();
		}
	}
	else if (!bShiftDown)
	{
		LastClickedUnit.Reset();
		ClearSelection();
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			if (AIFStructure* const FriendlyStruct = FIFTacticalCursorQuery::FindBestStructureUnderCursor(
				GetWorld(), RayOrigin, RayDir, CommandTraceDistance, PlayerPawn, TacticalCameraRig, false))
			{
				Building->SelectFriendlyStructure(FriendlyStruct);
			}
			else
			{
				Building->ClearSelectedStructure();
			}
		}
	}
}

void UIFTacticalCommandComponent::PerformMarqueeSelection(const FVector2D& StartPos, const FVector2D& EndPos)
{
	LastClickedUnit.Reset();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	UWorld* const World = GetWorld();
	if (!IsValid(PC) || !IsValid(PlayerPawn) || !IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> BoxedUnits;
	FIFTacticalSelectionState::GatherUnitsInMarqueeBox(World, PC, PlayerPawn, StartPos, EndPos, BoxedUnits);

	const bool bShiftDown = IsSelectModifierDown();
	if (!BoxedUnits.IsEmpty() || !bShiftDown)
	{
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->ClearSelectedStructure();
		}
	}

	if (!BoxedUnits.IsEmpty())
	{
		if (bShiftDown)
		{
			if (SelectionState.AddToSelection(
				BoxedUnits,
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); }))
			{
				BroadcastSelectionCount();
			}
		}
		else
		{
			SelectionState.ReplaceSelection(
				BoxedUnits,
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); },
				[this](AIFUnitCharacter* S) { UnbindUnitDeath(S); });
			BroadcastSelectionCount();
		}
	}
	else if (!bShiftDown)
	{
		ClearSelection();
	}
}

void UIFTacticalCommandComponent::ApplyUnitSelection(const TArray<AIFUnitCharacter*>& Units, bool bAdd)
{
	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->ClearSelectedStructure();
	}
	const auto Bind = [this](AIFUnitCharacter* Unit) { BindUnitDeath(Unit); };
	if (bAdd)
	{
		if (!SelectionState.AddToSelection(Units, bIsTacticalModeActive, Bind))
		{
			return;
		}
	}
	else
	{
		SelectionState.ReplaceSelection(Units, bIsTacticalModeActive, Bind,
			[this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); });
	}
	BroadcastSelectionCount();
}

void UIFTacticalCommandComponent::SelectUnitType(EIFUnitRole Role)
{
	if (!bIsTacticalModeActive)
	{
		return;
	}
	TArray<AIFUnitCharacter*> MatchingUnits;
	for (const TWeakObjectPtr<AIFUnitCharacter>& Selected : SelectionState.GetSelectedUnits())
	{
		if (AIFUnitCharacter* const Unit = Selected.Get(); IsValid(Unit) && Unit->IsAlive() && Unit->GetUnitRole() == Role)
		{
			MatchingUnits.Add(Unit);
		}
	}
	if (!MatchingUnits.IsEmpty())
	{
		LastClickedUnit.Reset();
		ApplyUnitSelection(MatchingUnits, false);
	}
}

void UIFTacticalCommandComponent::SelectVisibleUnitsOfType(AIFUnitCharacter* HitUnit)
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	int32 Width = 0;
	int32 Height = 0;
	PC->GetViewportSize(Width, Height);
	const FBox2D Viewport(FVector2D::ZeroVector, FVector2D(Width, Height));
	TArray<AIFUnitCharacter*> MatchingUnits{ HitUnit };
	for (TActorIterator<AIFUnitCharacter> It(GetWorld()); It; ++It)
	{
		AIFUnitCharacter* const Unit = *It;
		FVector2D Screen;
		if (Unit != HitUnit && IsValid(Unit) && Unit->IsAlive() && Unit->GetUnitRole() == HitUnit->GetUnitRole()
			&& IFTeamUtils::AreFriendly(HitUnit, Unit)
			&& PC->ProjectWorldLocationToScreen(Unit->GetActorLocation(), Screen, true) && Viewport.IsInside(Screen))
		{
			MatchingUnits.Add(Unit);
		}
	}
	ApplyUnitSelection(MatchingUnits, false);
}

void UIFTacticalCommandComponent::SetHighlightedHostileTarget(AIFUnitCharacter* HostileUnit)
{
	SelectionState.SetHighlightedHostileTarget(
		HostileUnit,
		[this](AIFUnitCharacter* H) { BindHostileDeath(H); },
		[this](AIFUnitCharacter* H) { UnbindHostileDeath(H); });
}

void UIFTacticalCommandComponent::ClearHighlightedHostileTarget()
{
	SelectionState.ClearHighlightedHostileTarget([this](AIFUnitCharacter* H) { UnbindHostileDeath(H); });
}

void UIFTacticalCommandComponent::SetHighlightedHostileStructure(AIFStructure* HostileStructure)
{
	SelectionState.SetHighlightedHostileStructure(
		HostileStructure,
		[this](AIFStructure* S) { BindStructureDestroyed(S); },
		[this](AIFStructure* S) { UnbindStructureDestroyed(S); });
}

void UIFTacticalCommandComponent::ClearHighlightedHostileStructure()
{
	SelectionState.ClearHighlightedHostileStructure([this](AIFStructure* S) { UnbindStructureDestroyed(S); });
}

void UIFTacticalCommandComponent::BindUnitDeath(AIFUnitCharacter* Unit)
{
	if (IsValid(Unit))
	{
		Unit->OnCharacterDied.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleSelectedUnitDied);
	}
}

void UIFTacticalCommandComponent::UnbindUnitDeath(AIFUnitCharacter* Unit)
{
	if (IsValid(Unit))
	{
		Unit->OnCharacterDied.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleSelectedUnitDied);
	}
}

void UIFTacticalCommandComponent::BindHostileDeath(AIFUnitCharacter* Hostile)
{
	if (IsValid(Hostile))
	{
		Hostile->OnCharacterDied.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedHostileDied);
	}
}

void UIFTacticalCommandComponent::UnbindHostileDeath(AIFUnitCharacter* Hostile)
{
	if (IsValid(Hostile))
	{
		Hostile->OnCharacterDied.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedHostileDied);
	}
}

void UIFTacticalCommandComponent::BindStructureDestroyed(AIFStructure* Structure)
{
	if (IsValid(Structure))
	{
		Structure->OnStructureDestroyed.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedStructureDestroyed);
		if (AIFTerritory* const Territory = Structure->GetOwningTerritory(); IsValid(Territory))
		{
			HighlightedStructureTerritory = Territory;
			Territory->OnTerritoryOwnershipChanged.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedTerritoryOwnershipChanged);
		}
	}
}

void UIFTacticalCommandComponent::UnbindStructureDestroyed(AIFStructure* Structure)
{
	if (AIFTerritory* const PrevTerritory = HighlightedStructureTerritory.Get(); IsValid(PrevTerritory))
	{
		PrevTerritory->OnTerritoryOwnershipChanged.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedTerritoryOwnershipChanged);
	}
	HighlightedStructureTerritory.Reset();

	if (IsValid(Structure))
	{
		Structure->OnStructureDestroyed.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedStructureDestroyed);
	}
}

void UIFTacticalCommandComponent::HandleSelectedUnitDied(AIFBaseCharacter* DeadCharacter)
{
	AIFUnitCharacter* const DeadUnit = Cast<AIFUnitCharacter>(DeadCharacter);
	if (SelectionState.HandleSelectedUnitDied(DeadUnit, [this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); }))
	{
		BroadcastSelectionCount();
	}
}

void UIFTacticalCommandComponent::HandleHighlightedHostileDied(AIFBaseCharacter* DeadCharacter)
{
	if (SelectionState.GetHighlightedHostileTarget() == DeadCharacter)
	{
		ClearHighlightedHostileTarget();
	}
}

void UIFTacticalCommandComponent::HandleHighlightedStructureDestroyed(AIFStructure* DestroyedStructure, AActor*)
{
	if (SelectionState.GetHighlightedHostileStructure() == DestroyedStructure)
	{
		ClearHighlightedHostileStructure();
	}
}

void UIFTacticalCommandComponent::HandleHighlightedTerritoryOwnershipChanged(AIFTerritory*, uint8, uint8)
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (const AIFStructure* const Highlighted = SelectionState.GetHighlightedHostileStructure();
		!IsValid(Highlighted) || !Highlighted->IsStructureAlive() || !IsValid(PlayerPawn) || !IFTeamUtils::AreHostile(PlayerPawn, Highlighted))
	{
		ClearHighlightedHostileStructure();
	}
}

void UIFTacticalCommandComponent::HandleBuildPlacementModeChanged(bool bIsPlacementActive, UIFStructureDataAsset*)
{
	if (bIsPlacementActive)
	{
		CancelMarqueeSelection();
		CancelFormationDragPreview();
	}
}

void UIFTacticalCommandComponent::PruneInvalidUnits()
{
	if (SelectionState.PruneInvalidUnits([this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); }))
	{
		BroadcastSelectionCount();
	}
}

void UIFTacticalCommandComponent::UpdateHUDMarqueeRect(bool bActive)
{
	if (AIFTacticalHUD* const HUD = GetTacticalHUD())
	{
		HUD->SetMarqueeSelectionRect(
			bActive,
			SelectionState.GetMarqueeStartScreenPos(),
			SelectionState.GetMarqueeCurrentScreenPos());
	}
}

void UIFTacticalCommandComponent::UpdateHUDFormationPreview(bool bActive)
{
	if (AIFTacticalHUD* const HUD = GetTacticalHUD())
	{
		HUD->SetFormationPreview(bActive, PreviewPlan.Slots);
	}
}

void UIFTacticalCommandComponent::BroadcastSelectionCount()
{
	bPreviewDirty = true;
	PreviewMembers.Reset();
	OnSelectionChanged.Broadcast(GetSelectedUnitCount());
	WarmFormationPreviewDecals();
	RefreshFiringArcIndicators();
}

void UIFTacticalCommandComponent::HandleCommandStarted()
{
	if (!bIsTacticalModeActive)
	{
		return;
	}

	bCommandHandledOnPress = false;

	if (UIFBuildingComponent* const Building = GetBuildingComponent(); IsValid(Building) && Building->IsInBuildPlacementMode())
	{
		Building->CancelBuildPlacement();
		bCommandHandledOnPress = true;
		return;
	}

	PruneInvalidUnits();
	if (SelectionState.IsSelectionEmpty())
	{
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(PC) || !IsValid(PlayerPawn))
	{
		return;
	}

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDir = FVector::ForwardVector;
	if (!PC->DeprojectMousePositionToWorld(RayOrigin, RayDir))
	{
		return;
	}

	AActor* const TargetActor = FIFTacticalCursorQuery::FindBestPawnUnderCursor(
		GetWorld(),
		RayOrigin,
		RayDir,
		CommandTraceDistance,
		PawnClickToleranceRadius,
		TacticalCameraRig,
		[PlayerPawn](const AActor* Candidate)
		{
			const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(Candidate);
			if (!IsValid(BaseChar) || !BaseChar->IsAlive())
			{
				return false;
			}
			return (BaseChar == PlayerPawn) || IFTeamUtils::AreHostile(PlayerPawn, BaseChar);
		});

	if (IsValid(TargetActor))
	{
		CancelFormationDragPreview();
		ClearHighlightedHostileStructure();
		bCommandHandledOnPress = true;

		TArray<AIFUnitCharacter*> AliveSquad;
		SelectionState.GatherAliveSelectedSquad(AliveSquad);

		UIFSquadCommandSubsystem* const SquadCmd = IsValid(GetWorld()) ? GetWorld()->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr;
		const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);

		if (TargetActor == PlayerPawn)
		{
			ClearHighlightedHostileTarget();
			if (IsValid(SquadCmd))
			{
				SquadCmd->IssueFollowOrder(TeamId, AliveSquad, PlayerPawn, ActiveFormationType, FormationLateralSpacing);
			}

			const FVector MarkerLoc = PlayerPawn->GetActorLocation();
			SpawnOrderMarkerVFX(EIFTacticalOrderType::FollowCommander, MarkerLoc, PlayerPawn);
			OnOrderIssued.Broadcast(EIFTacticalOrderType::FollowCommander, MarkerLoc);
			return;
		}

		if (IsValid(SquadCmd))
		{
			SquadCmd->IssueAttackTargetOrder(TeamId, AliveSquad, TargetActor, false);
		}

		SetHighlightedHostileTarget(Cast<AIFUnitCharacter>(TargetActor));
		const FVector MarkerLoc = TargetActor->GetActorLocation();
		SpawnOrderMarkerVFX(EIFTacticalOrderType::AttackTarget, MarkerLoc, TargetActor);
		OnOrderIssued.Broadcast(EIFTacticalOrderType::AttackTarget, MarkerLoc);
		return;
	}

	if (AIFStructure* const HostileStructure = FIFTacticalCursorQuery::FindBestStructureUnderCursor(
		GetWorld(), RayOrigin, RayDir, CommandTraceDistance, PlayerPawn, TacticalCameraRig, true))
	{
		CancelFormationDragPreview();
		ClearHighlightedHostileTarget();
		bCommandHandledOnPress = true;

		TArray<AIFUnitCharacter*> AliveSquad;
		SelectionState.GatherAliveSelectedSquad(AliveSquad);

		if (UIFSquadCommandSubsystem* const SquadCmd = IsValid(GetWorld()) ? GetWorld()->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr)
		{
			SquadCmd->IssueAttackTargetOrder(IFTeamUtils::GetActorTeamId(PlayerPawn), AliveSquad, HostileStructure);
		}
		SetHighlightedHostileStructure(HostileStructure);

		const FVector MarkerLoc = HostileStructure->GetActorLocation();
		SpawnOrderMarkerVFX(EIFTacticalOrderType::AttackTarget, MarkerLoc);
		OnOrderIssued.Broadcast(EIFTacticalOrderType::AttackTarget, MarkerLoc);
		return;
	}

	FHitResult SurfaceHit;
	if (FIFTacticalCursorQuery::TraceWalkableSurfaceUnderCursor(
		GetWorld(), RayOrigin, RayDir, CommandTraceDistance, TacticalCameraRig, SurfaceHit, &GroundTraceScratchHits))
	{
		bIsCommandPressed = true;
		bIsFormationDragging = false;
		bHasCommandRay = true;
		LastCommandRayOrigin = RayOrigin;
		LastCommandRayDirection = RayDir;
		FormationDragStartPoint = SurfaceHit.ImpactPoint;
		FormationDragCurrentPoint = SurfaceHit.ImpactPoint;
		PC->GetMousePosition(FormationDragStartCursor.X, FormationDragStartCursor.Y);
	}
}

void UIFTacticalCommandComponent::HandleCommandTriggered()
{
	if (!bIsTacticalModeActive || !bIsCommandPressed || bCommandHandledOnPress)
	{
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC))
	{
		return;
	}

	FVector2D Mouse;
	if (!PC->GetMousePosition(Mouse.X, Mouse.Y))
	{
		return;
	}
	if (!bIsFormationDragging && FVector2D::DistSquared(Mouse, FormationDragStartCursor) < FMath::Square(6.0))
	{
		return;
	}
	FVector RayOrigin;
	FVector RayDir;
	if (PC->DeprojectScreenPositionToWorld(Mouse.X, Mouse.Y, RayOrigin, RayDir)
		&& (!bHasCommandRay || !RayOrigin.Equals(LastCommandRayOrigin, 0.01) || !RayDir.Equals(LastCommandRayDirection, 1.e-6)))
	{
		bHasCommandRay = true;
		LastCommandRayOrigin = RayOrigin;
		LastCommandRayDirection = RayDir;
		FHitResult SurfaceHit;
		if (FIFTacticalCursorQuery::TraceWalkableSurfaceUnderCursor(
			GetWorld(), RayOrigin, RayDir, CommandTraceDistance, TacticalCameraRig, SurfaceHit, &GroundTraceScratchHits))
		{
			FormationDragCurrentPoint = SurfaceHit.ImpactPoint;
			if (!bIsFormationDragging && FVector::Dist2D(FormationDragStartPoint, FormationDragCurrentPoint) >= FormationDragThresholdCm)
			{
				bIsFormationDragging = true;
				HideFiringArcIndicators();
			}
		}
	}

	if (bIsFormationDragging)
	{
		UpdateFormationDragPreview();
	}
}

void UIFTacticalCommandComponent::HandleCommandCompleted()
{
	if (bCommandHandledOnPress)
	{
		bCommandHandledOnPress = false;
		bIsCommandPressed = false;
		return;
	}

	if (!bIsTacticalModeActive || !bIsCommandPressed)
	{
		CancelFormationDragPreview();
		return;
	}

	// Use the actual release sample, then commit the same placements used by the preview.
	HandleCommandTriggered();
	if (bIsCommandPressed)
	{
		IssueFormationMoveOrder();
	}
	CancelFormationDragPreview();
}

FVector UIFTacticalCommandComponent::ResolvePreviewCameraForward() const
{
	if (IsValid(TacticalCameraRig))
	{
		return TacticalCameraRig->GetActorForwardVector();
	}

	if (const AIFPlayerController* const PC = GetOwningPlayerController())
	{
		if (const APawn* const PlayerPawn = PC->GetPawn())
		{
			return PlayerPawn->GetActorForwardVector();
		}
	}

	return FVector::ForwardVector;
}

FIFFormationPlacementRequest UIFTacticalCommandComponent::BuildFormationRequest(
	const FVector& AnchorPoint,
	const FVector& DragEndPoint,
	const FVector& SquadCentroid,
	bool bIsDrag) const
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = AnchorPoint;
	Request.DragEndPoint = DragEndPoint;
	Request.SquadCentroid = SquadCentroid;
	Request.FallbackForward = ResolvePreviewCameraForward().GetSafeNormal2D();
	Request.FormationType = ActiveFormationType;
	Request.LateralSpacing = FormationLateralSpacing;
	Request.RankSpacing = FormationRankSpacing;
	Request.bIsDrag = bIsDrag;
	return Request;
}

void UIFTacticalCommandComponent::UpdateFormationDragPreview()
{
	UWorld* const World = GetWorld();
	UIFSquadCommandSubsystem* const SquadCmd = IsValid(World) ? World->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr;
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const Pawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(SquadCmd) || !IsValid(Pawn))
	{
		return;
	}
	const UIFUnitCrowdSubsystem* Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>();
	const uint32 NavigationRevision = IsValid(Crowd) ? Crowd->GetNavigationRevision() : 0;
	if (!bPreviewDirty && LastPreviewFormationType == ActiveFormationType && LastPreviewNavigationRevision == NavigationRevision
		&& FormationDragCurrentPoint.Equals(LastPreviewGroundPoint, 0.1))
	{
		return;
	}
	if (PreviewMembers.IsEmpty())
	{
		TArray<AIFUnitCharacter*> ActiveSquad;
		SelectionState.GatherAliveSelectedSquad(ActiveSquad);
		PreviewSquadCentroid = SquadCmd->SnapshotFormationMembers(IFTeamUtils::GetActorTeamId(Pawn), ActiveSquad, PreviewMembers);
	}
	if (PreviewMembers.IsEmpty())
	{
		CancelFormationDragPreview();
		return;
	}

	LastPreviewGroundPoint = FormationDragCurrentPoint;
	LastPreviewFormationType = ActiveFormationType;
	LastPreviewNavigationRevision = NavigationRevision;
	bPreviewDirty = false;

	const FIFFormationPlacementRequest Request = BuildFormationRequest(
		FormationDragStartPoint, FormationDragCurrentPoint, PreviewSquadCentroid, true);
	SquadCmd->BuildFormationPlan(Request, PreviewMembers, PreviewPlan);
	for (int32 SlotIndex = 0; SlotIndex < PreviewPlan.Slots.Num() && FormationPreviewDecals.IsValidIndex(SlotIndex); ++SlotIndex)
	{
		if (UDecalComponent* const Decal = FormationPreviewDecals[SlotIndex]; IsValid(Decal))
		{
			const FIFFormationSlot& Slot = PreviewPlan.Slots[SlotIndex];
			const double Radius = FMath::Max(FormationPreviewRadiusCm, PreviewPlan.Members[SlotIndex].Radius) / SlotRimRatio;
			Decal->SetWorldTransform(FTransform(FRotator(-90.f, Slot.FacingYaw, 0.f), Slot.Location, FVector(84.0, Radius, Radius)));
			Decal->SetVisibility(true);
		}
	}
	HideIndicatorDecals(FormationPreviewDecals, PreviewPlan.Slots.Num());
	UpdateHUDFormationPreview(!PreviewPlan.Slots.IsEmpty());
}

void UIFTacticalCommandComponent::IssueFormationMoveOrder()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	ClearHighlightedHostileTarget();
	ClearHighlightedHostileStructure();

	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(SquadCmd) || !IsValid(PlayerPawn))
	{
		return;
	}

	const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);
	FVector FormationCenter = PreviewPlan.Center;
	bool bIssued;
	if (bIsFormationDragging)
	{
		bIssued = SquadCmd->CommitFormationPlan(TeamId, PreviewPlan);
	}
	else
	{
		TArray<AIFUnitCharacter*> ActiveSquad;
		const FVector SquadCentroid = SelectionState.GatherAliveSelectedSquad(ActiveSquad);
		const FIFFormationPlacementRequest Request = BuildFormationRequest(
			FormationDragStartPoint, FormationDragStartPoint, SquadCentroid, false);
		bIssued = SquadCmd->IssueMoveOrder(TeamId, ActiveSquad, Request, &FormationCenter);
	}
	if (bIssued)
	{
		SpawnOrderMarkerVFX(EIFTacticalOrderType::MoveTo, FormationCenter + FVector(0.f, 0.f, 5.f));
		OnOrderIssued.Broadcast(EIFTacticalOrderType::MoveTo, FormationCenter);
	}
}

void UIFTacticalCommandComponent::SpawnOrderMarkerVFX(EIFTacticalOrderType OrderType, const FVector& Location, AActor* AttachTarget)
{
	CleanupOrderMarkerVFX();

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	UParticleSystem* ParticleAsset = nullptr;
	switch (OrderType)
	{
	case EIFTacticalOrderType::AttackTarget:
		ParticleAsset = AttackOrderCascadeVFX.Get();
		break;
	case EIFTacticalOrderType::FollowCommander:
		ParticleAsset = FollowOrderCascadeVFX.Get();
		break;
	case EIFTacticalOrderType::MoveTo:
	default:
		ParticleAsset = MoveOrderCascadeVFX.Get();
		break;
	}

	if (!IsValid(ParticleAsset))
	{
		ParticleAsset = MoveOrderCascadeVFX.Get();
	}
	if (!IsValid(ParticleAsset))
	{
		return;
	}

	UParticleSystemComponent* SpawnedPSC = nullptr;
	if (IsValid(AttachTarget) && IsValid(AttachTarget->GetRootComponent()))
	{
		float OverheadZ = 115.f + OrderMarkerOverheadOffsetCm;
		if (const ACharacter* const TargetChar = Cast<ACharacter>(AttachTarget))
		{
			if (const UCapsuleComponent* const Capsule = TargetChar->GetCapsuleComponent())
			{
				OverheadZ = Capsule->GetScaledCapsuleHalfHeight() + OrderMarkerOverheadOffsetCm;
			}
		}

		SpawnedPSC = UGameplayStatics::SpawnEmitterAttached(
			ParticleAsset,
			AttachTarget->GetRootComponent(),
			NAME_None,
			FVector(0.f, 0.f, OverheadZ),
			FRotator::ZeroRotator,
			FVector(OrderMarkerScale),
			EAttachLocation::KeepRelativeOffset,
			false,
			EPSCPoolMethod::ManualRelease,
			true);

		if (IsValid(SpawnedPSC))
		{
			// Keep world orientation fixed so the attached marker tracks overhead without spinning as the actor turns.
			SpawnedPSC->SetUsingAbsoluteRotation(true);
			SpawnedPSC->SetWorldRotation(FRotator::ZeroRotator);
		}
	}
	else
	{
		FVector SpawnLocation = Location;
		FHitResult SurfaceHit;
		if (FIFTacticalCursorQuery::TraceWalkableSurfaceUnderCursor(
			World,
			Location + FVector(0.f, 0.f, 150.f),
			FVector::DownVector,
			450.f,
			TacticalCameraRig,
			SurfaceHit,
			&GroundTraceScratchHits))
		{
			SpawnLocation = SurfaceHit.ImpactPoint + FVector(0.f, 0.f, 5.f);
		}

		SpawnedPSC = UGameplayStatics::SpawnEmitterAtLocation(
			World,
			ParticleAsset,
			SpawnLocation,
			FRotator::ZeroRotator,
			FVector(OrderMarkerScale),
			false,
			EPSCPoolMethod::ManualRelease,
			true);
	}

	if (IsValid(SpawnedPSC))
	{
		ActiveOrderMarkerPSC = SpawnedPSC;
		OrderMarkerExpireRealTime = FPlatformTime::Seconds() + static_cast<double>(OrderMarkerDurationSeconds);
		SyncOrderMarkerTimeDilation(UGameplayStatics::GetGlobalTimeDilation(this));
	}
}

void UIFTacticalCommandComponent::SyncOrderMarkerTimeDilation(float EffectiveWorldDilation)
{
	UParticleSystemComponent* const PSC = ActiveOrderMarkerPSC.Get();
	UWorld* const World = GetWorld();
	if (!IsValid(PSC) || !IsValid(World))
	{
		return;
	}

	const double RemainingRealSeconds = OrderMarkerExpireRealTime - FPlatformTime::Seconds();
	if (RemainingRealSeconds <= 0.0)
	{
		CleanupOrderMarkerVFX();
		return;
	}

	const float ClampedDilation = FMath::Max(EffectiveWorldDilation, 0.05f);
	PSC->CustomTimeDilation = 1.f / ClampedDilation;
	const float TimerDelay = FMath::Max(0.05f, static_cast<float>(RemainingRealSeconds) * ClampedDilation);
	World->GetTimerManager().SetTimer(
		OrderMarkerTimerHandle,
		this,
		&UIFTacticalCommandComponent::CleanupOrderMarkerVFX,
		TimerDelay,
		false);
}

void UIFTacticalCommandComponent::CleanupOrderMarkerVFX()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OrderMarkerTimerHandle);
	}

	if (UParticleSystemComponent* const PSC = ActiveOrderMarkerPSC.Get())
	{
		PSC->CustomTimeDilation = 1.f;
		PSC->SetUsingAbsoluteRotation(false);
		PSC->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		PSC->ReleaseToPool();
	}
	ActiveOrderMarkerPSC.Reset();
	OrderMarkerExpireRealTime = 0.0;
}

void UIFTacticalCommandComponent::WarmFormationPreviewDecals()
{
	if (!bIsTacticalModeActive || !IsValid(TacticalCameraRig) || !FiringArcMaterial.IsValid())
	{
		return;
	}
	const int32 SlotCount = GetSelectedUnitCount();
	for (int32 Index = FormationPreviewDecals.Num(); Index < SlotCount; ++Index)
	{
		if (!GetOrCreateIndicatorDecal(FormationPreviewDecals, Index, true))
		{
			break;
		}
	}
}

UDecalComponent* UIFTacticalCommandComponent::GetOrCreateIndicatorDecal(
	TArray<TObjectPtr<UDecalComponent>>& Decals, int32 Index, bool bSlotPreview)
{
	if (Decals.IsValidIndex(Index) && IsValid(Decals[Index]))
	{
		return Decals[Index];
	}

	UMaterialInterface* const Material = FiringArcMaterial.Get();
	AIFTacticalCameraRig* const Rig = TacticalCameraRig;
	if (!IsValid(Material) || !IsValid(Rig))
	{
		return nullptr;
	}

	// The visible camera rig owns the pooled decals; a controller hides its own components.
	const FName BaseName = bSlotPreview ? TEXT("FormationSlotDecal") : TEXT("UnitRangeDecal");
	UDecalComponent* const Decal = NewObject<UDecalComponent>(
		Rig, MakeUniqueObjectName(Rig, UDecalComponent::StaticClass(), BaseName));
	Decal->DecalSize = FVector::OneVector;
	Decal->SetAbsolute(bSlotPreview, bSlotPreview, true);
	Decal->FadeScreenSize = 0.f;
	Decal->SortOrder = bSlotPreview ? 3 : 2;
	Decal->SetVisibility(false);
	Decal->SetupAttachment(Rig->GetRootComponent());
	if (bSlotPreview && !IsValid(FormationPreviewMaterial))
	{
		FormationPreviewMaterial = UMaterialInstanceDynamic::Create(Material, this);
		if (IsValid(FormationPreviewMaterial))
		{
			FormationPreviewMaterial->SetScalarParameterValue(TEXT("SlotPreview"), 1.f);
			FormationPreviewMaterial->SetScalarParameterValue(TEXT("FillOpacity"), 0.28f);
			FormationPreviewMaterial->SetScalarParameterValue(TEXT("BorderIntensity"), 0.95f);
			FormationPreviewMaterial->SetVectorParameterValue(TEXT("ArcColor"), FLinearColor(0.34f, 0.85f, 1.f));
		}
	}
	UMaterialInterface* const IndicatorMaterial = bSlotPreview ? FormationPreviewMaterial.Get()
		: UMaterialInstanceDynamic::Create(Material, Decal);
	if (!IsValid(IndicatorMaterial))
	{
		Decal->DestroyComponent();
		return nullptr;
	}
	Decal->SetDecalMaterial(IndicatorMaterial);
	Decal->RegisterComponent();
	if (!Decals.IsValidIndex(Index))
	{
		Decals.SetNum(Index + 1);
	}
	Decals[Index] = Decal;
	return Decal;
}

void UIFTacticalCommandComponent::HideIndicatorDecals(const TArray<TObjectPtr<UDecalComponent>>& Decals, int32 FirstIndex)
{
	for (int32 Index = FirstIndex; Index < Decals.Num(); ++Index)
	{
		if (IsValid(Decals[Index]) && Decals[Index]->IsVisible())
		{
			Decals[Index]->SetVisibility(false);
		}
	}
}

void UIFTacticalCommandComponent::HideFiringArcIndicators()
{
	HideIndicatorDecals(FiringArcDecals);
}

void UIFTacticalCommandComponent::RefreshFiringArcIndicators()
{
	if (!bIsTacticalModeActive || bIsFormationDragging)
	{
		HideFiringArcIndicators();
		return;
	}

	int32 ArcCount = 0;
	for (const TWeakObjectPtr<AIFUnitCharacter>& Selected : SelectionState.GetSelectedUnits())
	{
		AIFUnitCharacter* const Unit = Selected.Get();
		if (!IsValid(Unit) || !Unit->IsAlive() || !Unit->IsRangedUnit()
			|| Unit->GetBaseAttackRange() <= FMath::Max(1.f, Unit->GetMinAttackRange()))
		{
			continue;
		}
		const int32 Index = ArcCount++;
		if (UDecalComponent* const Decal = GetOrCreateIndicatorDecal(FiringArcDecals, Index, false))
		{
			const float Range = Unit->GetBaseAttackRange();
			if (Decal->GetAttachParent() != Unit->GetRootComponent())
			{
				// Attachment tracks the capsule every frame without a polling timer.
				Decal->AttachToComponent(Unit->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
				Decal->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -Unit->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()),
					FRotator(-90.f, 0.f, 0.f));
			}
			const double ProjectionRadius = Range / ArcRimRatio;
			Decal->SetWorldScale3D(FVector(FiringArcProjectionDepthCm, ProjectionRadius, ProjectionRadius));
			if (UMaterialInstanceDynamic* const MID = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial()))
			{
				MID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), FMath::DegreesToRadians(Unit->GetFireArcHalfAngleDeg()));
				MID->SetScalarParameterValue(TEXT("InnerRangeRatio"), Unit->GetMinAttackRange() / Range);
				MID->SetScalarParameterValue(TEXT("FillOpacity"), Unit->IsSiegeUnit() ? 0.065f : 0.035f);
				MID->SetScalarParameterValue(TEXT("BorderIntensity"), Unit->IsSiegeUnit() ? 0.38f : 0.10f);
				MID->SetVectorParameterValue(TEXT("ArcColor"), Unit->IsSiegeUnit() ? SiegeFiringArcColor : RangedFiringArcColor);
			}
			Decal->SetVisibility(true);
		}
	}

	HideIndicatorDecals(FiringArcDecals, ArcCount);
}

void UIFTacticalCommandComponent::ReformSelectedSquadInActiveFormation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> ActiveSquad;
	const FVector SquadCentroid = SelectionState.GatherAliveSelectedSquad(ActiveSquad);
	if (ActiveSquad.IsEmpty())
	{
		return;
	}

	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(SquadCmd) || !IsValid(PlayerPawn))
	{
		return;
	}

	FVector AvgDir = FVector::ZeroVector;
	for (const AIFUnitCharacter* const Unit : ActiveSquad)
	{
		const AIFUnitAIController* const AI = Unit->GetUnitController();
		const float Yaw = IsValid(AI) ? AI->GetDesiredFacingYaw() : Unit->GetActorRotation().Yaw;
		const float Rad = FMath::DegreesToRadians(Yaw);
		AvgDir += FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f);
	}
	const float AvgYaw = !AvgDir.IsNearlyZero() ? AvgDir.GetSafeNormal2D().Rotation().Yaw : 0.f;

	SquadCmd->IssueMoveOrder(
		IFTeamUtils::GetActorTeamId(PlayerPawn),
		ActiveSquad,
		SquadCentroid,
		AvgYaw,
		ActiveFormationType,
		FormationLateralSpacing);
	RefreshFiringArcIndicators();
}

bool UIFTacticalCommandComponent::IsSelectModifierDown() const
{
	if (bIsSelectModifierHeld)
	{
		return true;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	return IsValid(PC) && (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift));
}

float UIFTacticalCommandComponent::ComputeDilatedBlendTime(float DesiredRealSeconds, float StartDilation, float EndDilation) const
{
	if (DesiredRealSeconds <= 0.f)
	{
		return 0.f;
	}

	const float RampPortion = FMath::Min(DesiredRealSeconds, TimeDilationRampSeconds);
	const float PostRampPortion = FMath::Max(0.f, DesiredRealSeconds - TimeDilationRampSeconds);
	const float AvgRampDilation = 0.5f * (StartDilation + EndDilation);
	return FMath::Max(0.01f, (RampPortion * AvgRampDilation) + (PostRampPortion * EndDilation));
}

AIFPlayerController* UIFTacticalCommandComponent::GetOwningPlayerController() const
{
	return Cast<AIFPlayerController>(GetOwner());
}

AIFTacticalHUD* UIFTacticalCommandComponent::GetTacticalHUD() const
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	return IsValid(PC) ? Cast<AIFTacticalHUD>(PC->GetHUD()) : nullptr;
}

AActor* UIFTacticalCommandComponent::GetTacticalCameraRigActor() const
{
	return TacticalCameraRig;
}

UIFBuildingComponent* UIFTacticalCommandComponent::GetBuildingComponent() const
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	return IsValid(PC) ? PC->GetBuildingComponent() : nullptr;
}
