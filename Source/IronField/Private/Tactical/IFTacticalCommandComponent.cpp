#include "Tactical/IFTacticalCommandComponent.h"

#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "Castle/IFBuildingComponent.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Core/IFLog.h"
#include "Core/IFPlayerController.h"
#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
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

UIFTacticalCommandComponent::UIFTacticalCommandComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	TacticalCameraRigClass = AIFTacticalCameraRig::StaticClass();
	FiringArcMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/IronField/VFX/M_IF_FiringArc.M_IF_FiringArc")));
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

	FormationPreviewISM = nullptr;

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
	PlayerInputComponent->BindKey(EKeys::H, IE_Pressed, this, &UIFTacticalCommandComponent::HandleHoldOrderInput);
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
	AddIfValid(FormationPreviewMesh);
	AddIfValid(FormationPreviewMaterial);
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
	ApplyFormationPreviewAssets();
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

	if (UIFBuildingComponent* const Building = GetBuildingComponent())
	{
		Building->EnsureBuildableStructuresLoaded();
	}
	ShowTacticalHUDWidget();
	OnTacticalModeChanged.Broadcast(true);
	RefreshFiringArcIndicators(false);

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
	bIsCommandPressed = false;
	bIsFormationDragging = false;
	bIsAttackMoveCommand = false;
	bLastPreviewIsAttackMove = false;
	bPreviewDirty = true;
	LastPreviewUnitCount = 0;
	PreviewFormationSlots.Reset();
	PreviewInstanceTransforms.Reset();

	if (IsValid(FormationPreviewISM))
	{
		FormationPreviewISM->ClearInstances();
		FormationPreviewISM->SetVisibility(false);
	}

	UpdateHUDFormationPreview(false);
	RefreshFiringArcIndicators(false);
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
		UpdateFormationDragPreview(FormationDragCurrentPoint);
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

UInstancedStaticMeshComponent* UIFTacticalCommandComponent::EnsureFormationPreviewComponent()
{
	if (IsValid(FormationPreviewISM))
	{
		return FormationPreviewISM;
	}

	AIFTacticalCameraRig* const Rig = EnsureCameraRigSpawned();
	if (!IsValid(Rig))
	{
		return nullptr;
	}

	FormationPreviewISM = NewObject<UInstancedStaticMeshComponent>(Rig, TEXT("FormationPreviewISM"));
	if (!IsValid(FormationPreviewISM))
	{
		return nullptr;
	}

	FormationPreviewISM->PrimaryComponentTick.bCanEverTick = false;
	FormationPreviewISM->SetUsingAbsoluteLocation(true);
	FormationPreviewISM->SetUsingAbsoluteRotation(true);
	FormationPreviewISM->SetUsingAbsoluteScale(true);
	FormationPreviewISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FormationPreviewISM->SetCollisionResponseToAllChannels(ECR_Ignore);
	FormationPreviewISM->SetGenerateOverlapEvents(false);
	FormationPreviewISM->SetCanEverAffectNavigation(false);
	FormationPreviewISM->SetCastShadow(false);
	FormationPreviewISM->bReceivesDecals = false;
	FormationPreviewISM->SetVisibility(false);
	FormationPreviewISM->SetupAttachment(Rig->GetRootComponent());
	FormationPreviewISM->RegisterComponent();

	ApplyFormationPreviewAssets();
	return FormationPreviewISM;
}

void UIFTacticalCommandComponent::ApplyFormationPreviewAssets()
{
	if (!IsValid(FormationPreviewISM))
	{
		return;
	}

	if (UStaticMesh* const PreviewMesh = FormationPreviewMesh.Get())
	{
		FormationPreviewISM->SetStaticMesh(PreviewMesh);
	}
	if (UMaterialInterface* const PreviewMat = FormationPreviewMaterial.Get())
	{
		FormationPreviewISM->SetMaterial(0, PreviewMat);
	}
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

void UIFTacticalCommandComponent::HandleHoldOrderInput()
{
	if (!bIsTacticalModeActive)
	{
		return;
	}
	if (const UIFBuildingComponent* const Building = GetBuildingComponent(); IsValid(Building) && Building->IsInBuildPlacementMode())
	{
		return;
	}

	PruneInvalidUnits();
	if (SelectionState.IsSelectionEmpty())
	{
		return;
	}

	const AIFPlayerController* const PC = GetOwningPlayerController();
	const APawn* const PlayerPawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	UWorld* const World = GetWorld();
	if (!IsValid(PlayerPawn) || !IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> AliveSquad;
	TArray<FVector> AliveLocations;
	FVector SquadCentroid = FVector::ZeroVector;
	SelectionState.GatherAliveSelectedSquad(AliveSquad, AliveLocations, SquadCentroid);

	if (UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>())
	{
		if (SquadCmd->IssueHoldOrder(IFTeamUtils::GetActorTeamId(PlayerPawn), AliveSquad))
		{
			SpawnOrderMarkerVFX(EIFTacticalOrderType::HoldPosition, SquadCentroid + FVector(0.f, 0.f, 5.f));
			OnOrderIssued.Broadcast(EIFTacticalOrderType::HoldPosition, SquadCentroid);
		}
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
	if (SelectionState.HandleSelectedUnitDied(DeadUnit, [this](AIFUnitCharacter* S) { UnbindUnitDeath(S); }))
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
	if (SelectionState.PruneInvalidUnits([this](AIFUnitCharacter* S) { UnbindUnitDeath(S); }))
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
		HUD->SetFormationPreview(
			bActive,
			PreviewFormationSlots,
			bIsAttackMoveCommand);
	}
}

void UIFTacticalCommandComponent::BroadcastSelectionCount()
{
	OnSelectionChanged.Broadcast(GetSelectedUnitCount());
	RefreshFiringArcIndicators(false);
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
		TArray<FVector> AliveLocations;
		FVector UnusedCentroid = FVector::ZeroVector;
		SelectionState.GatherAliveSelectedSquad(AliveSquad, AliveLocations, UnusedCentroid);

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
			SquadCmd->IssueAttackTargetOrder(TeamId, AliveSquad, TargetActor);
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
		TArray<FVector> AliveLocations;
		FVector UnusedCentroid = FVector::ZeroVector;
		SelectionState.GatherAliveSelectedSquad(AliveSquad, AliveLocations, UnusedCentroid);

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

	const bool bCtrlDown = PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl);

	FHitResult SurfaceHit;
	if (FIFTacticalCursorQuery::TraceWalkableSurfaceUnderCursor(
		GetWorld(), RayOrigin, RayDir, CommandTraceDistance, TacticalCameraRig, SurfaceHit, &GroundTraceScratchHits))
	{
		bIsCommandPressed = true;
		bIsFormationDragging = false;
		bIsAttackMoveCommand = bCtrlDown;
		FormationDragStartPoint = SurfaceHit.ImpactPoint;
		FormationDragCurrentPoint = SurfaceHit.ImpactPoint;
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

	FVector RayOrigin = FVector::ZeroVector;
	FVector RayDir = FVector::ForwardVector;
	if (!PC->DeprojectMousePositionToWorld(RayOrigin, RayDir))
	{
		return;
	}

	FHitResult SurfaceHit;
	if (!FIFTacticalCursorQuery::TraceWalkableSurfaceUnderCursor(
		GetWorld(), RayOrigin, RayDir, CommandTraceDistance, TacticalCameraRig, SurfaceHit, &GroundTraceScratchHits))
	{
		return;
	}

	FormationDragCurrentPoint = SurfaceHit.ImpactPoint;
	const float EffectiveDragThreshold = FMath::Clamp(FormationDragThresholdCm, 20.f, 50.f);
	if (!bIsFormationDragging && FVector::Dist2D(FormationDragStartPoint, FormationDragCurrentPoint) >= EffectiveDragThreshold)
	{
		bIsFormationDragging = true;
	}

	if (bIsFormationDragging)
	{
		UpdateFormationDragPreview(FormationDragCurrentPoint);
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

	const bool bWasDragging = bIsFormationDragging;
	const bool bWasAttackMove = bIsAttackMoveCommand;
	const FVector AnchorPoint = FormationDragStartPoint;
	const FVector DragEndPoint = FormationDragCurrentPoint;

	CancelFormationDragPreview();
	IssueFormationMoveOrder(AnchorPoint, DragEndPoint, bWasDragging, bWasAttackMove);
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
	int32 UnitCount,
	bool bIsDrag) const
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = AnchorPoint;
	Request.DragEndPoint = DragEndPoint;
	Request.SquadCentroid = SquadCentroid;
	Request.FallbackForward = ResolvePreviewCameraForward().GetSafeNormal2D();
	Request.FormationType = ActiveFormationType;
	Request.UnitCount = UnitCount;
	Request.LateralSpacing = FormationLateralSpacing;
	Request.RankSpacing = FormationRankSpacing;
	Request.bIsDrag = bIsDrag;
	return Request;
}

void UIFTacticalCommandComponent::UpdateFormationDragPreview(const FVector& CurrentGroundPoint)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> ActiveSquad;
	TArray<FVector> UnitLocations;
	FVector SquadCentroid = FVector::ZeroVector;
	SelectionState.GatherAliveSelectedSquad(ActiveSquad, UnitLocations, SquadCentroid);

	if (ActiveSquad.IsEmpty())
	{
		CancelFormationDragPreview();
		return;
	}

	const bool bInputsUnchanged = !bPreviewDirty
		&& LastPreviewFormationType == ActiveFormationType
		&& LastPreviewUnitCount == ActiveSquad.Num()
		&& bLastPreviewIsAttackMove == bIsAttackMoveCommand
		&& FVector::DistSquared2D(FormationDragStartPoint, LastPreviewAnchorPoint) < FMath::Square(1.f)
		&& FVector::DistSquared2D(CurrentGroundPoint, LastPreviewGroundPoint) < FMath::Square(1.f)
		&& FMath::Abs(FormationDragStartPoint.Z - LastPreviewAnchorPoint.Z) < 1.f
		&& FMath::Abs(CurrentGroundPoint.Z - LastPreviewGroundPoint.Z) < 1.f;
	if (bInputsUnchanged)
	{
		return;
	}

	LastPreviewAnchorPoint = FormationDragStartPoint;
	LastPreviewGroundPoint = CurrentGroundPoint;
	LastPreviewFormationType = ActiveFormationType;
	LastPreviewUnitCount = ActiveSquad.Num();
	bLastPreviewIsAttackMove = bIsAttackMoveCommand;
	bPreviewDirty = false;

	const FIFFormationPlacementRequest Request = BuildFormationRequest(
		FormationDragStartPoint,
		CurrentGroundPoint,
		SquadCentroid,
		ActiveSquad.Num(),
		true);

	FVector PreviewCenter = FormationDragStartPoint;
	float PreviewYaw = 0.f;
	UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>();
	if (!IsValid(SquadCmd) || !SquadCmd->ComputeFormationSlots(
		Request,
		PreviewFormationSlots,
		PreviewCenter,
		PreviewYaw))
	{
		return;
	}

	LastPreviewFacingYaw = PreviewYaw;

	if (UInstancedStaticMeshComponent* const PreviewISM = EnsureFormationPreviewComponent())
	{
		PreviewInstanceTransforms.Reset();
		PreviewInstanceTransforms.Reserve(PreviewFormationSlots.Num());
		for (const FIFFormationSlot& Slot : PreviewFormationSlots)
		{
			FVector RingPos = Slot.Location + FVector(0.f, 0.f, FormationPreviewGroundOffset);
			FVector SurfaceNormal = FVector::UpVector;

			FHitResult GroundHit;
			FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(IFFormationPreviewSlope), false);
			if (IsValid(TacticalCameraRig))
			{
				GroundParams.AddIgnoredActor(TacticalCameraRig);
			}
			const FVector TraceStart = Slot.Location + FVector(0.f, 0.f, 140.f);
			const FVector TraceEnd = Slot.Location - FVector(0.f, 0.f, 220.f);
			if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_WorldStatic, GroundParams)
				&& GroundHit.bBlockingHit
				&& GroundHit.ImpactNormal.Z > 0.35f)
			{
				SurfaceNormal = GroundHit.ImpactNormal.GetSafeNormal();
				RingPos = GroundHit.ImpactPoint + SurfaceNormal * FMath::Max(FormationPreviewGroundOffset, 5.f);
			}

			const float YawRad = FMath::DegreesToRadians(Slot.FacingYaw);
			const FVector FlatFwd(FMath::Cos(YawRad), FMath::Sin(YawRad), 0.f);
			FVector ProjectedFwd = FVector::VectorPlaneProject(FlatFwd, SurfaceNormal).GetSafeNormal();
			if (ProjectedFwd.IsNearlyZero())
			{
				ProjectedFwd = FlatFwd;
			}
			const FRotator RingRot = FRotationMatrix::MakeFromZX(SurfaceNormal, ProjectedFwd).Rotator();
			PreviewInstanceTransforms.Emplace(RingRot, RingPos, FormationPreviewScale);
		}

		// Update ISM transforms in-place when slot count is unchanged to avoid rebuilding instance buffers each frame.
		if (PreviewISM->GetInstanceCount() == PreviewInstanceTransforms.Num())
		{
			PreviewISM->BatchUpdateInstancesTransforms(0, PreviewInstanceTransforms, true, true, true);
		}
		else
		{
			PreviewISM->ClearInstances();
			PreviewISM->AddInstances(PreviewInstanceTransforms, false, true);
		}
		PreviewISM->SetVisibility(true);
	}

	UpdateHUDFormationPreview(true);
	RefreshFiringArcIndicators(true);
}

void UIFTacticalCommandComponent::IssueFormationMoveOrder(
	const FVector& AnchorPoint,
	const FVector& DragEndPoint,
	bool bIsDrag,
	bool bAttackMove)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	ClearHighlightedHostileTarget();

	TArray<AIFUnitCharacter*> ActiveSquad;
	TArray<FVector> UnitLocations;
	FVector SquadCentroid = FVector::ZeroVector;
	SelectionState.GatherAliveSelectedSquad(ActiveSquad, UnitLocations, SquadCentroid);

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

	const FGenericTeamId TeamId = IFTeamUtils::GetActorTeamId(PlayerPawn);
	bool bIssued = false;
	if (!bIsDrag)
	{
		bIssued = SquadCmd->IssuePreservedMoveOrder(
			TeamId,
			ActiveSquad,
			AnchorPoint,
			bAttackMove,
			ActiveFormationType,
			FormationLateralSpacing);
	}
	else
	{
		const FIFFormationPlacementRequest Request = BuildFormationRequest(
			AnchorPoint,
			DragEndPoint,
			SquadCentroid,
			ActiveSquad.Num(),
			true);
		bIssued = bAttackMove
			? SquadCmd->IssueAttackMoveOrder(TeamId, ActiveSquad, Request)
			: SquadCmd->IssueMoveOrder(TeamId, ActiveSquad, Request);
	}

	if (!bIssued)
	{
		return;
	}

	const bool bFrontageCenteredDrag = bIsDrag
		&& (ActiveFormationType == EIFTacticalFormationType::Line || ActiveFormationType == EIFTacticalFormationType::Square);
	const FVector FormationCenter = bFrontageCenteredDrag
		? 0.5f * (AnchorPoint + DragEndPoint)
		: AnchorPoint;
	const EIFTacticalOrderType OrderType = bAttackMove ? EIFTacticalOrderType::AttackMove : EIFTacticalOrderType::MoveTo;

	SpawnOrderMarkerVFX(OrderType, FormationCenter + FVector(0.f, 0.f, 5.f));
	OnOrderIssued.Broadcast(OrderType, FormationCenter);
	RefreshFiringArcIndicators(false);
}

void UIFTacticalCommandComponent::SpawnOrderMarkerVFX(EIFTacticalOrderType OrderType, const FVector& Location, AActor* AttachTarget)
{
	CleanupOrderMarkerVFX();

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	auto ResolveVFX = [](const TSoftObjectPtr<UParticleSystem>& SoftVFX) -> UParticleSystem*
	{
		if (SoftVFX.IsNull())
		{
			return nullptr;
		}
		UParticleSystem* Asset = SoftVFX.Get();
		return IsValid(Asset) ? Asset : SoftVFX.LoadSynchronous();
	};

	UParticleSystem* ParticleAsset = nullptr;
	switch (OrderType)
	{
	case EIFTacticalOrderType::AttackTarget:
	case EIFTacticalOrderType::AttackMove:
		ParticleAsset = ResolveVFX(AttackOrderCascadeVFX);
		break;
	case EIFTacticalOrderType::FollowCommander:
		ParticleAsset = ResolveVFX(FollowOrderCascadeVFX);
		break;
	case EIFTacticalOrderType::MoveTo:
	case EIFTacticalOrderType::HoldPosition:
	default:
		ParticleAsset = ResolveVFX(MoveOrderCascadeVFX);
		break;
	}

	if (!IsValid(ParticleAsset))
	{
		ParticleAsset = ResolveVFX(MoveOrderCascadeVFX);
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

void UIFTacticalCommandComponent::EnsureFiringArcDecals()
{
	// Attach decals to TacticalCameraRig (visible world actor) — never to APlayerController,
	// because AController sets bHidden = true which suppresses rendering of all owned components.
	AIFTacticalCameraRig* const Rig = EnsureCameraRigSpawned();
	if (!IsValid(Rig))
	{
		return;
	}

	UMaterialInterface* BaseMat = FiringArcMaterial.Get();
	if (!IsValid(BaseMat) && !FiringArcMaterial.IsNull())
	{
		BaseMat = FiringArcMaterial.LoadSynchronous();
	}

	auto InitDecal = [Rig, BaseMat](TObjectPtr<UDecalComponent>& DecalPtr, TObjectPtr<UMaterialInstanceDynamic>& MIDPtr, const TCHAR* Name)
	{
		if (!IsValid(DecalPtr))
		{
			DecalPtr = NewObject<UDecalComponent>(Rig, Name);
			if (IsValid(DecalPtr))
			{
				DecalPtr->PrimaryComponentTick.bCanEverTick = false;
				DecalPtr->SetUsingAbsoluteLocation(true);
				DecalPtr->SetUsingAbsoluteRotation(true);
				DecalPtr->SetUsingAbsoluteScale(true);
				DecalPtr->FadeScreenSize = 0.0f;
				DecalPtr->SetVisibility(false);
				DecalPtr->SortOrder = 2;
				DecalPtr->SetupAttachment(Rig->GetRootComponent());
				DecalPtr->RegisterComponent();
			}
		}
		if (IsValid(DecalPtr) && IsValid(BaseMat) && (!IsValid(MIDPtr) || MIDPtr->Parent != BaseMat))
		{
			MIDPtr = UMaterialInstanceDynamic::Create(BaseMat, DecalPtr);
			if (IsValid(MIDPtr))
			{
				DecalPtr->SetDecalMaterial(MIDPtr);
			}
		}
	};

	InitDecal(RangedFiringArcDecal, RangedFiringArcMID, TEXT("RangedFiringArcDecal"));
	InitDecal(SiegeFiringArcDecal, SiegeFiringArcMID, TEXT("SiegeFiringArcDecal"));
}

void UIFTacticalCommandComponent::HideFiringArcIndicators()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FiringArcRefreshTimerHandle);
	}
	if (IsValid(RangedFiringArcDecal))
	{
		RangedFiringArcDecal->SetVisibility(false);
	}
	if (IsValid(SiegeFiringArcDecal))
	{
		SiegeFiringArcDecal->SetVisibility(false);
	}
}

void UIFTacticalCommandComponent::OnFiringArcRefreshTimer()
{
	if (!bIsTacticalModeActive || bIsFormationDragging)
	{
		return;
	}
	RefreshFiringArcIndicators(false);
}

void UIFTacticalCommandComponent::RefreshFiringArcIndicators(bool bFromDragPreview)
{
	UWorld* const World = GetWorld();
	if (!bIsTacticalModeActive || !IsValid(World))
	{
		HideFiringArcIndicators();
		return;
	}

	TArray<AIFUnitCharacter*> ActiveSquad;
	TArray<FVector> UnitLocations;
	FVector SquadCentroid = FVector::ZeroVector;
	SelectionState.GatherAliveSelectedSquad(ActiveSquad, UnitLocations, SquadCentroid);

	TArray<AIFUnitCharacter*> RangedUnits;
	TArray<AIFUnitCharacter*> SiegeUnits;
	for (AIFUnitCharacter* const Unit : ActiveSquad)
	{
		if (Unit->GetUnitRole() == EIFUnitRole::Ranged)
		{
			RangedUnits.Add(Unit);
		}
		else if (Unit->GetUnitRole() == EIFUnitRole::Siege)
		{
			SiegeUnits.Add(Unit);
		}
	}

	if (RangedUnits.IsEmpty() && SiegeUnits.IsEmpty())
	{
		HideFiringArcIndicators();
		return;
	}

	EnsureFiringArcDecals();

	auto UpdateRoleArc = [this, bFromDragPreview](
		const TArray<AIFUnitCharacter*>& RoleUnits,
		UDecalComponent* Decal,
		UMaterialInstanceDynamic* MID,
		const FLinearColor& ArcColor)
	{
		if (!IsValid(Decal) || RoleUnits.IsEmpty())
		{
			if (IsValid(Decal))
			{
				Decal->SetVisibility(false);
			}
			return;
		}

		float MaxRange = 0.f;
		float MinRange = 0.f;
		float HalfAngleDeg = 45.f;
		FVector GroupCentroid = FVector::ZeroVector;
		FVector AvgDir = FVector::ZeroVector;

		for (const AIFUnitCharacter* const Unit : RoleUnits)
		{
			MaxRange = FMath::Max(MaxRange, Unit->GetBaseAttackRange());
			MinRange = FMath::Max(MinRange, Unit->GetMinAttackRange());
			HalfAngleDeg = FMath::Max(HalfAngleDeg, Unit->GetFireArcHalfAngleDeg());
			GroupCentroid += Unit->GetActorLocation();

			const AIFUnitAIController* const AI = Unit->GetUnitController();
			const bool bIsMoving = IsValid(AI)
				&& (AI->GetUnitAIState() == EIFUnitAIState::Moving || AI->GetUnitAIState() == EIFUnitAIState::AttackMoving);
			const float Yaw = bIsMoving ? AI->GetDesiredFacingYaw() : Unit->GetActorRotation().Yaw;
			const float Rad = FMath::DegreesToRadians(Yaw);
			AvgDir += FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f);
		}
		GroupCentroid /= static_cast<float>(RoleUnits.Num());

		FVector AnchorLoc = GroupCentroid;
		float FacingYaw = !AvgDir.IsNearlyZero() ? AvgDir.GetSafeNormal2D().Rotation().Yaw : 0.f;

		if (bFromDragPreview && !PreviewFormationSlots.IsEmpty())
		{
			FVector PreviewCenter = FVector::ZeroVector;
			for (const FIFFormationSlot& Slot : PreviewFormationSlots)
			{
				PreviewCenter += Slot.Location;
			}
			PreviewCenter /= static_cast<float>(PreviewFormationSlots.Num());
			AnchorLoc = PreviewCenter;
			FacingYaw = LastPreviewFacingYaw;
		}

		if (IsValid(MID))
		{
			MID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), FMath::DegreesToRadians(FMath::Clamp(HalfAngleDeg, 5.f, 179.f)));
			MID->SetScalarParameterValue(TEXT("InnerRangeRatio"), (MaxRange > 1.f) ? FMath::Clamp(MinRange / MaxRange, 0.f, 0.9f) : 0.f);
			MID->SetVectorParameterValue(TEXT("ArcColor"), ArcColor);
			MID->SetScalarParameterValue(TEXT("BorderIntensity"), 1.6f);
			MID->SetScalarParameterValue(TEXT("FillOpacity"), bFromDragPreview ? 0.24f : 0.16f);
		}

		Decal->DecalSize = FVector(FiringArcProjectionDepthCm, MaxRange, MaxRange);
		Decal->SetWorldLocation(AnchorLoc);
		Decal->SetWorldRotation(FRotator(-90.f, FacingYaw, 0.f));
		Decal->MarkRenderStateDirty();
		Decal->SetVisibility(true);
	};

	UpdateRoleArc(RangedUnits, RangedFiringArcDecal.Get(), RangedFiringArcMID.Get(), RangedFiringArcColor);
	UpdateRoleArc(SiegeUnits, SiegeFiringArcDecal.Get(), SiegeFiringArcMID.Get(), SiegeFiringArcColor);

	if (!World->GetTimerManager().IsTimerActive(FiringArcRefreshTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			FiringArcRefreshTimerHandle,
			this,
			&UIFTacticalCommandComponent::OnFiringArcRefreshTimer,
			0.15f,
			true);
	}
}

void UIFTacticalCommandComponent::ReformSelectedSquadInActiveFormation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	TArray<AIFUnitCharacter*> ActiveSquad;
	TArray<FVector> UnitLocations;
	FVector SquadCentroid = FVector::ZeroVector;
	SelectionState.GatherAliveSelectedSquad(ActiveSquad, UnitLocations, SquadCentroid);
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
	RefreshFiringArcIndicators(false);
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
