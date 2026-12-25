#include "Tactical/IFTacticalCommandComponent.h"

#include "AI/IFOrderTypes.h"
#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "Castle/IFBuildingComponent.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFBatteringRam.h"
#include "Character/IFPlayerCharacter.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFSiegeTower.h"
#include "Character/IFUnitCharacter.h"
#include "Siege/IFSiegeEngine.h"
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
#include "CascadeFunctionLibrary.h"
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
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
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
	ClearHighlightedHostileSiegeEngine();
	ClearHighlightedHostileStructure();
	ClearSelection();
	RemoveTacticalMappingContext();

	FormationPreviewDecals.Reset();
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
	AddIfValid(SlotPreviewMaterial);
	AddIfValid(RangedRangeConeMaterial);
	AddIfValid(SiegeRangeConeMaterial);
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
	if (!IsValid(PlayerChar))
	{
		return;
	}
	// Command parity: Tactical Mode stays available while awaiting respawn (match-over is gated above).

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
	Rig->ActivateTacticalCamera(PlayerChar, PC->GetControlRotation().Yaw, TargetDilation, TimeDilationRampSeconds, PC);
	SyncOrderMarkerTimeDilation(TargetDilation);

	const float CompensatedBlendIn = ComputeDilatedBlendTime(CameraBlendInSeconds, StartDilation, TargetDilation);
	PC->SetViewTargetWithBlend(Rig, CompensatedBlendIn, EViewTargetBlendFunction::VTBlend_Cubic);

	PruneInvalidUnits();
	SelectionState.SetSelectedUnitRingsVisible(true);
	WarmFormationPreviewDecals();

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
	ClearHighlightedHostileSiegeEngine();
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
	SetComponentTickEnabled(false);
	if (IsValid(TacticalCameraRig))
	{
		TacticalCameraRig->SetMarqueeSelectionActive(false);
	}
	UpdateHUDMarqueeRect(false);
}

void UIFTacticalCommandComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bIsTacticalModeActive || !SelectionState.IsSelectPressed())
	{
		SetComponentTickEnabled(false);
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
		if (IsValid(TacticalCameraRig))
		{
			TacticalCameraRig->SetMarqueeSelectionActive(true);
		}
		UpdateHUDMarqueeRect(true);
	}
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
	if (SelectionState.ClearSelection(
		[this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); },
		[this](AIFSiegeEngine* Engine) { UnbindSiegeDestroyed(Engine); }))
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

	for (const TWeakObjectPtr<AIFUnitCharacter>& UnitPtr : SelectionState.GetSelectedUnits())
	{
		if (AIFUnitCharacter* const Unit = UnitPtr.Get(); IsValid(Unit) && Unit->IsAlive())
		{
			Unit->SetActiveFormation(ActiveFormationType);
		}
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
	SetComponentTickEnabled(true);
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
		if (IsValid(TacticalCameraRig))
		{
			TacticalCameraRig->SetMarqueeSelectionActive(true);
		}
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
			if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Candidate))
			{
				return Engine->IsAlive() && IFTeamUtils::AreFriendly(PlayerPawn, Engine);
			}
			return false;
		});

	AIFUnitCharacter* const HitUnit = Cast<AIFUnitCharacter>(HitActor);
	AIFSiegeEngine* const HitEngine = Cast<AIFSiegeEngine>(HitActor);
	const bool bShiftDown = IsSelectModifierDown();

	if (IsValid(HitUnit))
	{
		LastClickedSiegeEngine.Reset();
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
			SelectionState.ReplaceSiegeSelection(
				{},
				bIsTacticalModeActive,
				[this](AIFSiegeEngine* E) { BindSiegeDestroyed(E); },
				[this](AIFSiegeEngine* E) { UnbindSiegeDestroyed(E); });
			SelectionState.ReplaceSelection(
				{ HitUnit },
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); },
				[this](AIFUnitCharacter* S) { UnbindUnitDeath(S); });
			BroadcastSelectionCount();
		}
	}
	else if (IsValid(HitEngine))
	{
		LastClickedUnit.Reset();
		const double Now = FPlatformTime::Seconds();
		constexpr double DoubleClickSeconds = 0.36;
		if (!bShiftDown && LastClickedSiegeEngine.Get() == HitEngine && Now - LastUnitClickSeconds <= DoubleClickSeconds)
		{
			LastClickedSiegeEngine.Reset();
			SelectVisibleSiegeEnginesOfType(HitEngine);
			return;
		}
		LastClickedSiegeEngine = bShiftDown ? nullptr : HitEngine;
		LastUnitClickSeconds = Now;
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->ClearSelectedStructure();
		}

		if (bShiftDown)
		{
			if (SelectionState.ToggleSiegeInSelection(
				HitEngine,
				bIsTacticalModeActive,
				[this](AIFSiegeEngine* E) { BindSiegeDestroyed(E); },
				[this](AIFSiegeEngine* E) { UnbindSiegeDestroyed(E); }))
			{
				BroadcastSelectionCount();
			}
		}
		else
		{
			SelectionState.ReplaceSelection(
				{},
				bIsTacticalModeActive,
				[this](AIFUnitCharacter* S) { BindUnitDeath(S); },
				[this](AIFUnitCharacter* S) { UnbindUnitDeath(S); });
			SelectionState.ReplaceSiegeSelection(
				{ HitEngine },
				bIsTacticalModeActive,
				[this](AIFSiegeEngine* E) { BindSiegeDestroyed(E); },
				[this](AIFSiegeEngine* E) { UnbindSiegeDestroyed(E); });
			BroadcastSelectionCount();
		}
	}
	else if (!bShiftDown)
	{
		LastClickedUnit.Reset();
		LastClickedSiegeEngine.Reset();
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
	LastClickedSiegeEngine.Reset();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	UWorld* const World = GetWorld();
	if (!IsValid(PC) || !IsValid(PlayerPawn) || !IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> BoxedUnits;
	TArray<AIFSiegeEngine*> BoxedEngines;
	FIFTacticalSelectionState::GatherUnitsInMarqueeBox(World, PC, PlayerPawn, StartPos, EndPos, BoxedUnits, BoxedEngines);

	const bool bShiftDown = IsSelectModifierDown();
	const bool bHasAnyBoxed = !BoxedUnits.IsEmpty() || !BoxedEngines.IsEmpty();
	if (bHasAnyBoxed || !bShiftDown)
	{
		if (UIFBuildingComponent* const Building = GetBuildingComponent())
		{
			Building->ClearSelectedStructure();
		}
	}

	if (bHasAnyBoxed)
	{
		ApplyMixedSelection(BoxedUnits, BoxedEngines, bShiftDown);
	}
	else if (!bShiftDown)
	{
		ClearSelection();
	}
}

void UIFTacticalCommandComponent::ApplyUnitSelection(const TArray<AIFUnitCharacter*>& Units, bool bAdd)
{
	ApplyMixedSelection(Units, {}, bAdd);
}

void UIFTacticalCommandComponent::ApplyMixedSelection(
	const TArray<AIFUnitCharacter*>& Units,
	const TArray<AIFSiegeEngine*>& Engines,
	bool bAdd)
{
	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->ClearSelectedStructure();
	}
	const auto BindUnit = [this](AIFUnitCharacter* Unit) { BindUnitDeath(Unit); };
	const auto BindSiege = [this](AIFSiegeEngine* Engine) { BindSiegeDestroyed(Engine); };
	if (bAdd)
	{
		const bool bUnitsChanged = SelectionState.AddToSelection(Units, bIsTacticalModeActive, BindUnit);
		const bool bSiegeChanged = SelectionState.AddSiegeToSelection(Engines, bIsTacticalModeActive, BindSiege);
		if (!bUnitsChanged && !bSiegeChanged)
		{
			return;
		}
	}
	else
	{
		SelectionState.ReplaceSelection(Units, bIsTacticalModeActive, BindUnit,
			[this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); });
		SelectionState.ReplaceSiegeSelection(Engines, bIsTacticalModeActive, BindSiege,
			[this](AIFSiegeEngine* Engine) { UnbindSiegeDestroyed(Engine); });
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
	TArray<AIFSiegeEngine*> MatchingEngines;
	for (const TWeakObjectPtr<AIFSiegeEngine>& Selected : SelectionState.GetSelectedSiegeEngines())
	{
		if (AIFSiegeEngine* const Engine = Selected.Get(); IsValid(Engine) && Engine->IsAlive() && Engine->GetSiegeRole() == Role)
		{
			MatchingEngines.Add(Engine);
		}
	}
	if (!MatchingUnits.IsEmpty() || !MatchingEngines.IsEmpty())
	{
		LastClickedUnit.Reset();
		LastClickedSiegeEngine.Reset();
		ApplyMixedSelection(MatchingUnits, MatchingEngines, false);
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
	ApplyMixedSelection(MatchingUnits, {}, false);
}

void UIFTacticalCommandComponent::SelectVisibleSiegeEnginesOfType(AIFSiegeEngine* HitEngine)
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	if (!IsValid(PC) || !IsValid(HitEngine))
	{
		return;
	}
	int32 Width = 0;
	int32 Height = 0;
	PC->GetViewportSize(Width, Height);
	const FBox2D Viewport(FVector2D::ZeroVector, FVector2D(Width, Height));
	TArray<AIFSiegeEngine*> MatchingEngines{ HitEngine };
	for (TActorIterator<AIFSiegeEngine> It(GetWorld()); It; ++It)
	{
		AIFSiegeEngine* const Engine = *It;
		FVector2D Screen;
		if (Engine != HitEngine && IsValid(Engine) && Engine->IsAlive() && Engine->GetSiegeRole() == HitEngine->GetSiegeRole()
			&& IFTeamUtils::AreFriendly(HitEngine, Engine)
			&& PC->ProjectWorldLocationToScreen(Engine->GetActorLocation(), Screen, true) && Viewport.IsInside(Screen))
		{
			MatchingEngines.Add(Engine);
		}
	}
	ApplyMixedSelection({}, MatchingEngines, false);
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

void UIFTacticalCommandComponent::SetHighlightedHostileSiegeEngine(AIFSiegeEngine* HostileEngine)
{
	SelectionState.SetHighlightedHostileSiegeEngine(
		HostileEngine,
		[this](AIFSiegeEngine* E) { BindHostileSiegeDestroyed(E); },
		[this](AIFSiegeEngine* E) { UnbindHostileSiegeDestroyed(E); });
}

void UIFTacticalCommandComponent::ClearHighlightedHostileSiegeEngine()
{
	SelectionState.ClearHighlightedHostileSiegeEngine([this](AIFSiegeEngine* E) { UnbindHostileSiegeDestroyed(E); });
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

void UIFTacticalCommandComponent::BindSiegeDestroyed(AIFSiegeEngine* Engine)
{
	if (IsValid(Engine))
	{
		Engine->OnSiegeEngineDestroyed.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleSelectedSiegeDestroyed);
	}
}

void UIFTacticalCommandComponent::UnbindSiegeDestroyed(AIFSiegeEngine* Engine)
{
	if (IsValid(Engine))
	{
		Engine->OnSiegeEngineDestroyed.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleSelectedSiegeDestroyed);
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

void UIFTacticalCommandComponent::BindHostileSiegeDestroyed(AIFSiegeEngine* Hostile)
{
	if (IsValid(Hostile))
	{
		Hostile->OnSiegeEngineDestroyed.AddUniqueDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedHostileSiegeDestroyed);
	}
}

void UIFTacticalCommandComponent::UnbindHostileSiegeDestroyed(AIFSiegeEngine* Hostile)
{
	if (IsValid(Hostile))
	{
		Hostile->OnSiegeEngineDestroyed.RemoveDynamic(this, &UIFTacticalCommandComponent::HandleHighlightedHostileSiegeDestroyed);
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

void UIFTacticalCommandComponent::HandleSelectedSiegeDestroyed(AIFSiegeEngine* DestroyedEngine)
{
	if (SelectionState.HandleSelectedSiegeDestroyed(DestroyedEngine, [this](AIFSiegeEngine* Engine) { UnbindSiegeDestroyed(Engine); }))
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

void UIFTacticalCommandComponent::HandleHighlightedHostileSiegeDestroyed(AIFSiegeEngine* DestroyedEngine)
{
	if (SelectionState.GetHighlightedHostileSiegeEngine() == DestroyedEngine)
	{
		ClearHighlightedHostileSiegeEngine();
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
	if (SelectionState.PruneInvalidUnits(
		[this](AIFUnitCharacter* Unit) { UnbindUnitDeath(Unit); },
		[this](AIFSiegeEngine* Engine) { UnbindSiegeDestroyed(Engine); }))
	{
		BroadcastSelectionCount();
	}
}

void UIFTacticalCommandComponent::UpdateHUDMarqueeRect(bool bActive)
{
	if (!IsValid(TacticalHUDWidget))
	{
		return;
	}

	const AIFTacticalHUD* const HUD = GetTacticalHUD();
	const FLinearColor& FillColor = IsValid(HUD) ? HUD->GetMarqueeFillColor() : DefaultMarqueeFillColor;
	const FLinearColor& BorderColor = IsValid(HUD) ? HUD->GetMarqueeBorderColor() : DefaultMarqueeBorderColor;
	const float BorderThickness = IsValid(HUD) ? HUD->GetMarqueeBorderThickness() : DefaultMarqueeBorderThickness;

	TacticalHUDWidget->SetMarqueeSelectionRect(
		bActive,
		SelectionState.GetMarqueeStartScreenPos(),
		SelectionState.GetMarqueeCurrentScreenPos(),
		FillColor,
		BorderColor,
		BorderThickness);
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
			if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(Candidate))
			{
				if (!BaseChar->IsAlive())
				{
					return false;
				}
				return (BaseChar == PlayerPawn) || IFTeamUtils::AreHostile(PlayerPawn, BaseChar);
			}
			if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Candidate))
			{
				if (!Engine->IsAlive())
				{
					return false;
				}
				return IFTeamUtils::AreFriendly(PlayerPawn, Engine) || IFTeamUtils::AreHostile(PlayerPawn, Engine);
			}
			return false;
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
			ClearHighlightedHostileSiegeEngine();
			if (IsValid(SquadCmd) && !AliveSquad.IsEmpty())
			{
				TArray<AActor*> Recipients;
				Recipients.Reserve(AliveSquad.Num());
				for (AIFUnitCharacter* const Unit : AliveSquad)
				{
					Recipients.Add(Unit);
				}
				FIFTacticalOrder Order;
				Order.Source = EIFTacticalOrderSource::PlayerInput;
				Order.Type = EIFOrderType::FollowActor;
				Order.Formation = ActiveFormationType;
				Order.TargetActor = PlayerPawn;
				Order.TargetLocation = PlayerPawn->GetActorLocation();
				SquadCmd->DispatchOrder(TeamId, Recipients, Order);
			}

			const FVector MarkerLoc = PlayerPawn->GetActorLocation();
			SpawnOrderMarkerVFX(EIFTacticalOrderType::FollowCommander, MarkerLoc, PlayerPawn);
			OnOrderIssued.Broadcast(EIFTacticalOrderType::FollowCommander, MarkerLoc);
			return;
		}

		// Right-clicking a friendly siege engine assigns selected Melee infantry as crew.
		if (AIFSiegeEngine* const FriendlySiege = Cast<AIFSiegeEngine>(TargetActor);
			IsValid(FriendlySiege) && IFTeamUtils::AreFriendly(PlayerPawn, FriendlySiege))
		{
			bool bAssignedAny = false;
			if (IsValid(SquadCmd) && !AliveSquad.IsEmpty())
			{
				TArray<AActor*> Recipients;
				Recipients.Reserve(AliveSquad.Num());
				for (AIFUnitCharacter* const Unit : AliveSquad)
				{
					Recipients.Add(Unit);
				}
				FIFTacticalOrder Order;
				Order.Source = EIFTacticalOrderSource::PlayerInput;
				Order.Type = EIFOrderType::CrewSiegeEngine;
				Order.TargetActor = FriendlySiege;
				Order.TargetLocation = FriendlySiege->GetActorLocation();
				const FIFOrderDispatchResult DispatchResult = SquadCmd->DispatchOrder(TeamId, Recipients, Order);
				bAssignedAny = (DispatchResult.AcceptedCount > 0);
			}
			if (bAssignedAny)
			{
				ClearHighlightedHostileTarget();
				ClearHighlightedHostileSiegeEngine();
				const FVector MarkerLoc = FriendlySiege->GetActorLocation();
				SpawnOrderMarkerVFX(EIFTacticalOrderType::MoveTo, MarkerLoc, FriendlySiege);
				OnOrderIssued.Broadcast(EIFTacticalOrderType::MoveTo, MarkerLoc);
			}
			return;
		}

		if (IsValid(SquadCmd) && !AliveSquad.IsEmpty())
		{
			TArray<AActor*> Recipients;
			Recipients.Reserve(AliveSquad.Num());
			for (AIFUnitCharacter* const Unit : AliveSquad)
			{
				Recipients.Add(Unit);
			}
			FIFTacticalOrder Order;
			Order.Source = EIFTacticalOrderSource::PlayerInput;
			Order.Type = EIFOrderType::AttackTarget;
			Order.TargetActor = TargetActor;
			Order.TargetLocation = TargetActor->GetActorLocation();
			SquadCmd->DispatchOrder(TeamId, Recipients, Order);
		}

		if (AIFSiegeEngine* const HostileSiege = Cast<AIFSiegeEngine>(TargetActor))
		{
			ClearHighlightedHostileTarget();
			SetHighlightedHostileSiegeEngine(HostileSiege);
		}
		else
		{
			ClearHighlightedHostileSiegeEngine();
			SetHighlightedHostileTarget(Cast<AIFUnitCharacter>(TargetActor));
		}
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
		ClearHighlightedHostileSiegeEngine();
		bCommandHandledOnPress = true;

		TArray<AIFUnitCharacter*> AliveSquad;
		SelectionState.GatherAliveSelectedSquad(AliveSquad);
		TArray<AIFSiegeEngine*> AliveSiege;
		SelectionState.GatherAliveSelectedSiegeEngines(AliveSiege);

		UIFSquadCommandSubsystem* const SquadCmd = IsValid(GetWorld()) ? GetWorld()->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr;
		const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);

		// Check if right-clicking the top walkable deck of an enemy WallSegment with infantry selected.
		bool bIssuedWallDeckMove = false;
		if (!AliveSquad.IsEmpty() && HostileStructure->GetStructureType() == EIFStructureType::WallSegment)
		{
			FCollisionObjectQueryParams DeckObjParams;
			DeckObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
			DeckObjParams.AddObjectTypesToQuery(IFCollision::Damageable);
			FCollisionQueryParams DeckQueryParams(SCENE_QUERY_STAT(IFWallDeckMoveTrace), false);
			if (IsValid(TacticalCameraRig))
			{
				DeckQueryParams.AddIgnoredActor(TacticalCameraRig);
			}
			FHitResult DeckHit;
			if (GetWorld()->LineTraceSingleByObjectType(
				DeckHit,
				RayOrigin,
				RayOrigin + RayDir * CommandTraceDistance,
				DeckObjParams,
				DeckQueryParams)
				&& DeckHit.GetActor() == HostileStructure
				&& DeckHit.ImpactNormal.Z > 0.7f
				&& DeckHit.ImpactPoint.Z >= HostileStructure->GetActorLocation().Z + 380.f)
			{
				bIssuedWallDeckMove = true;
				if (IsValid(SquadCmd))
				{
					const FVector SquadCentroid = SelectionState.GatherAliveSelectedSquad(AliveSquad);
					const FIFFormationPlacementRequest Request = BuildFormationRequest(
						DeckHit.ImpactPoint, DeckHit.ImpactPoint, SquadCentroid, false);
					TArray<AActor*> Recipients;
					Recipients.Reserve(AliveSquad.Num());
					for (AIFUnitCharacter* const Unit : AliveSquad)
					{
						Recipients.Add(Unit);
					}
					FIFTacticalOrder Order;
					Order.Source = EIFTacticalOrderSource::PlayerInput;
					Order.Type = EIFOrderType::MoveTo;
					Order.Formation = ActiveFormationType;
					Order.TargetLocation = DeckHit.ImpactPoint;
					SquadCmd->DispatchOrder(TeamId, Recipients, Order, &Request);
				}
				SpawnOrderMarkerVFX(EIFTacticalOrderType::MoveTo, DeckHit.ImpactPoint + FVector(0.f, 0.f, 5.f));
				OnOrderIssued.Broadcast(EIFTacticalOrderType::MoveTo, DeckHit.ImpactPoint);
			}
		}

		if (IsValid(SquadCmd) && !AliveSiege.IsEmpty())
		{
			TArray<AActor*> DockRecipients;
			TArray<AActor*> AttackRecipients;
			for (AIFSiegeEngine* const Engine : AliveSiege)
			{
				if (Engine->GetSiegeRole() == EIFUnitRole::SiegeTower && HostileStructure->GetStructureType() == EIFStructureType::WallSegment)
				{
					DockRecipients.Add(Engine);
				}
				else
				{
					AttackRecipients.Add(Engine);
				}
			}
			if (!DockRecipients.IsEmpty())
			{
				FIFTacticalOrder DockOrder;
				DockOrder.Source = EIFTacticalOrderSource::PlayerInput;
				DockOrder.Type = EIFOrderType::DockWall;
				DockOrder.TargetActor = HostileStructure;
				DockOrder.TargetLocation = HostileStructure->GetActorLocation();
				SquadCmd->DispatchOrder(TeamId, DockRecipients, DockOrder);
			}
			if (!AttackRecipients.IsEmpty())
			{
				FIFTacticalOrder AttackOrder;
				AttackOrder.Source = EIFTacticalOrderSource::PlayerInput;
				AttackOrder.Type = EIFOrderType::AttackTarget;
				AttackOrder.TargetActor = HostileStructure;
				AttackOrder.TargetLocation = HostileStructure->GetActorLocation();
				SquadCmd->DispatchOrder(TeamId, AttackRecipients, AttackOrder);
			}
		}

		if (!bIssuedWallDeckMove)
		{
			if (IsValid(SquadCmd) && !AliveSquad.IsEmpty())
			{
				TArray<AActor*> Recipients;
				Recipients.Reserve(AliveSquad.Num());
				for (AIFUnitCharacter* const Unit : AliveSquad)
				{
					Recipients.Add(Unit);
				}
				FIFTacticalOrder AttackOrder;
				AttackOrder.Source = EIFTacticalOrderSource::PlayerInput;
				AttackOrder.Type = EIFOrderType::AttackTarget;
				AttackOrder.TargetActor = HostileStructure;
				AttackOrder.TargetLocation = HostileStructure->GetActorLocation();
				SquadCmd->DispatchOrder(TeamId, Recipients, AttackOrder);
			}
			SetHighlightedHostileStructure(HostileStructure);

			const FVector MarkerLoc = HostileStructure->GetActorLocation();
			SpawnOrderMarkerVFX(EIFTacticalOrderType::AttackTarget, MarkerLoc);
			OnOrderIssued.Broadcast(EIFTacticalOrderType::AttackTarget, MarkerLoc);
		}
		return;
	}

	// Route selected builder Workers to friendly structures needing construction or repair.
	if (AIFStructure* const FriendlyStructure = FIFTacticalCursorQuery::FindBestStructureUnderCursor(
		GetWorld(), RayOrigin, RayDir, CommandTraceDistance, PlayerPawn, TacticalCameraRig, false))
	{
		TArray<AIFUnitCharacter*> AliveSquad;
		SelectionState.GatherAliveSelectedSquad(AliveSquad);
		TArray<AActor*> WorkerRecipients;
		for (AIFUnitCharacter* const Unit : AliveSquad)
		{
			if (IsValid(Unit) && Unit->IsAlive() && Unit->IsWorkerUnit())
			{
				WorkerRecipients.Add(Unit);
			}
		}

		UIFSquadCommandSubsystem* const SquadCmd = IsValid(GetWorld()) ? GetWorld()->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr;
		if (!WorkerRecipients.IsEmpty() && IsValid(SquadCmd))
		{
			const bool bNeedsWork = FriendlyStructure->NeedsAnyWorker();
			const bool bCanRepair = !bNeedsWork && FriendlyStructure->CanStartRepair();
			if (bNeedsWork || bCanRepair)
			{
				CancelFormationDragPreview();
				ClearHighlightedHostileTarget();
				ClearHighlightedHostileStructure();
				bCommandHandledOnPress = true;

				const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);
				FIFTacticalOrder WorkOrder;
				WorkOrder.Source = EIFTacticalOrderSource::PlayerInput;
				WorkOrder.Type = EIFOrderType::WorkStructure;
				WorkOrder.TargetActor = FriendlyStructure;
				WorkOrder.TargetLocation = FriendlyStructure->GetActorLocation();
				SquadCmd->DispatchOrder(TeamId, WorkerRecipients, WorkOrder);

				const FVector MarkerLoc = FriendlyStructure->GetActorLocation();
				SpawnOrderMarkerVFX(EIFTacticalOrderType::MoveTo, MarkerLoc);
				OnOrderIssued.Broadcast(EIFTacticalOrderType::MoveTo, MarkerLoc);
				return;
			}
		}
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
			Decal->SetWorldTransform(FTransform(FRotator(-90.f, Slot.FacingYaw, 0.f), Slot.Location, FVector(48.0, Radius, Radius)));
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
	ClearHighlightedHostileSiegeEngine();
	ClearHighlightedHostileStructure();

	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (!IsValid(SquadCmd) || !IsValid(PlayerPawn))
	{
		return;
	}

	const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);
	FVector FormationCenter = FormationDragStartPoint;
	bool bIssued = false;

	TArray<AIFUnitCharacter*> ActiveSquad;
	const FVector SquadCentroid = SelectionState.GatherAliveSelectedSquad(ActiveSquad);
	TArray<AIFSiegeEngine*> ActiveSiege;
	SelectionState.GatherAliveSelectedSiegeEngines(ActiveSiege);

	TArray<AActor*> Recipients;
	Recipients.Reserve(ActiveSquad.Num() + ActiveSiege.Num());
	for (AIFUnitCharacter* const Unit : ActiveSquad)
	{
		Recipients.Add(Unit);
	}
	for (AIFSiegeEngine* const Engine : ActiveSiege)
	{
		Recipients.Add(Engine);
	}

	if (!Recipients.IsEmpty())
	{
		const bool bHasDragPreview = (bIsFormationDragging && !PreviewPlan.Slots.IsEmpty());
		const FIFFormationPlacementRequest Request = BuildFormationRequest(
			FormationDragStartPoint,
			bHasDragPreview ? FormationDragCurrentPoint : FormationDragStartPoint,
			SquadCentroid,
			bHasDragPreview);

		FIFTacticalOrder MoveOrder;
		MoveOrder.Source = EIFTacticalOrderSource::PlayerInput;
		MoveOrder.Type = EIFOrderType::MoveTo;
		MoveOrder.Formation = ActiveFormationType;
		MoveOrder.TargetLocation = FormationDragStartPoint;
		MoveOrder.FacingYaw = static_cast<float>(ResolvePreviewCameraForward().GetSafeNormal2D().Rotation().Yaw);

		const FIFOrderDispatchResult DispatchResult = SquadCmd->DispatchOrder(
			TeamId,
			Recipients,
			MoveOrder,
			ActiveSquad.IsEmpty() ? nullptr : &Request);
		bIssued = (DispatchResult.AcceptedCount > 0);
		if (bIssued)
		{
			FormationCenter = DispatchResult.ResolvedCenter;
		}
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

		SpawnedPSC = UCascadeFunctionLibrary::SpawnEmitterAttached(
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

		SpawnedPSC = UCascadeFunctionLibrary::SpawnEmitterAtLocation(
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
	if (!bIsTacticalModeActive || !IsValid(TacticalCameraRig) || !SlotPreviewMaterial.IsValid())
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

	UMaterialInterface* const Material = bSlotPreview
		? SlotPreviewMaterial.Get()
		: RangedRangeConeMaterial.Get();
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
	UMaterialInterface* const IndicatorMaterial = bSlotPreview
		? Material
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
			UMaterialInterface* const DesiredConeMat = Unit->IsSiegeUnit()
				? SiegeRangeConeMaterial.Get()
				: RangedRangeConeMaterial.Get();
			if (IsValid(DesiredConeMat))
			{
				UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial());
				if (!IsValid(MID) || MID->Parent != DesiredConeMat)
				{
					MID = UMaterialInstanceDynamic::Create(DesiredConeMat, Decal);
					Decal->SetDecalMaterial(MID);
				}
				if (IsValid(MID))
				{
					MID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), FMath::DegreesToRadians(Unit->GetFireArcHalfAngleDeg()));
					MID->SetScalarParameterValue(TEXT("InnerRangeRatio"), Unit->GetMinAttackRange() / Range);
				}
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

void UIFTacticalCommandComponent::FocusCameraOnWorldLocation(const FVector& WorldLocation, bool bSnapImmediate)
{
	if (!bIsTacticalModeActive)
	{
		EnterTacticalMode();
	}

	if (!bIsTacticalModeActive || !IsValid(TacticalCameraRig))
	{
		return;
	}

	CancelMarqueeSelection();
	CancelFormationDragPreview();

	if (bSnapImmediate)
	{
		TacticalCameraRig->SnapFocusToLocation(WorldLocation);
	}
	else
	{
		TacticalCameraRig->FocusOnLocation(WorldLocation);
	}
}

bool UIFTacticalCommandComponent::IssueMinimapMoveOrder(const FVector& WorldXYLocation)
{
	if (!bIsTacticalModeActive)
	{
		return false;
	}

	PruneInvalidUnits();
	if (SelectionState.IsSelectionEmpty())
	{
		return false;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	FVector ResolvedLocation = WorldXYLocation;
	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	if (IsValid(PlayerPawn))
	{
		ResolvedLocation.Z = PlayerPawn->GetActorLocation().Z;
	}

	// Project XY onto terrain/world static surface so orders land on valid ground height.
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFMinimapMoveGround), false);
	if (IsValid(TacticalCameraRig))
	{
		QueryParams.AddIgnoredActor(TacticalCameraRig);
	}
	FCollisionObjectQueryParams GroundParams;
	GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);

	FHitResult Hit;
	const FVector TraceStart(WorldXYLocation.X, WorldXYLocation.Y, 6000.f);
	const FVector TraceEnd(WorldXYLocation.X, WorldXYLocation.Y, -4000.f);
	if (World->LineTraceSingleByObjectType(Hit, TraceStart, TraceEnd, GroundParams, QueryParams) && Hit.bBlockingHit)
	{
		ResolvedLocation = Hit.ImpactPoint;
	}

	CancelFormationDragPreview();
	FormationDragStartPoint = ResolvedLocation;
	FormationDragCurrentPoint = ResolvedLocation;
	bIsFormationDragging = false;
	IssueFormationMoveOrder();
	return true;
}

UIFBuildingComponent* UIFTacticalCommandComponent::GetBuildingComponent() const
{
	const AIFPlayerController* const PC = GetOwningPlayerController();
	return IsValid(PC) ? PC->GetBuildingComponent() : nullptr;
}
