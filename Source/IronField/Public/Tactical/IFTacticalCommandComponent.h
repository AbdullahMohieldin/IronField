#pragma once

#include "CoreMinimal.h"
#include "Character/IFUnitCharacter.h"
#include "Components/ActorComponent.h"
#include "InputActionValue.h"
#include "Tactical/IFTacticalSelectionState.h"
#include "Tactical/IFTacticalTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPtr.h"
#include "IFTacticalCommandComponent.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFPlayerController;
class AIFSiegeEngine;
class AIFUnitCharacter;
class AIFStructure;
class AIFTacticalCameraRig;
class AIFTacticalHUD;
class AIFTerritory;
class UIFBuildingComponent;
class UIFStructureDataAsset;
class UIFTacticalHUDWidget;
class UDecalComponent;
class UInputAction;
class UInputComponent;
class UInputMappingContext;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UParticleSystem;
class UParticleSystemComponent;
class UStaticMesh;
struct FHitResult;
struct FStreamableHandle;

/**
 * Controller-owned Tactical Command coordinator (zero tick).
 * Orchestrates Tab mode swapping, IMC lifecycle, RTS camera rig, formation preview,
 * order confirmation VFX, and delegates cursor queries, selection state, and order dispatch
 * to focused C++ helper modules.
 */
UCLASS(ClassGroup = (IronField), meta = (BlueprintSpawnableComponent))
class IRONFIELD_API UIFTacticalCommandComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UIFTacticalCommandComponent();

	UPROPERTY(BlueprintAssignable, Category = "IronField|Tactical|Events")
	FOnTacticalModeChanged OnTacticalModeChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Tactical|Events")
	FOnTacticalSelectionChanged OnSelectionChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Tactical|Events")
	FOnTacticalOrderIssued OnOrderIssued;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Tactical|Events")
	FOnTacticalFormationChanged OnFormationTypeChanged;

	void SetupControllerInput(UInputComponent* PlayerInputComponent);

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Flow")
	void ToggleTacticalMode();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Flow")
	void EnterTacticalMode();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Flow")
	void ExitTacticalMode(bool bImmediateSnap = false);

	void HandleMatchPausedChanged(bool bIsPaused);
	void CancelMarqueeSelection();
	void CancelFormationDragPreview();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Selection")
	void ClearSelection();

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Formation")
	void SetActiveFormationType(EIFTacticalFormationType NewFormationType);

	UFUNCTION(BlueprintPure, Category = "IronField|Tactical|Formation")
	EIFTacticalFormationType GetActiveFormationType() const { return ActiveFormationType; }

	UFUNCTION(BlueprintPure, Category = "IronField|Tactical|State")
	bool IsTacticalModeActive() const { return bIsTacticalModeActive; }

	UFUNCTION(BlueprintPure, Category = "IronField|Tactical|Selection")
	int32 GetSelectedUnitCount() const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Selection")
	void SelectUnitType(EIFUnitRole Role);

	const TArray<TWeakObjectPtr<AIFUnitCharacter>>& GetSelectedUnits() const { return SelectionState.GetSelectedUnits(); }
	const TArray<TWeakObjectPtr<AIFSiegeEngine>>& GetSelectedSiegeEngines() const { return SelectionState.GetSelectedSiegeEngines(); }

	AActor* GetTacticalCameraRigActor() const;
	AIFTacticalCameraRig* GetTacticalCameraRig() const { return TacticalCameraRig; }
	UIFTacticalHUDWidget* GetTacticalHUDWidget() const { return TacticalHUDWidget; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Camera")
	void FocusCameraOnWorldLocation(const FVector& WorldLocation, bool bSnapImmediate = false);

	UFUNCTION(BlueprintCallable, Category = "IronField|Tactical|Orders")
	bool IssueMinimapMoveOrder(const FVector& WorldXYLocation);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Time", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float TacticalTimeDilation = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Time", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TimeDilationRampSeconds = 0.20f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera", meta = (ClampMin = "0.0"))
	float CameraBlendInSeconds = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera", meta = (ClampMin = "0.0"))
	float CameraBlendOutSeconds = 0.30f;

	/** Initial yaw when entering Tactical Mode (90 = North-Up aligned 1:1 with the minimap). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera", meta = (ClampMin = "-180.0", ClampMax = "180.0", UIMin = "-180.0", UIMax = "180.0"))
	float DefaultTacticalYawDegrees = 90.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera")
	TSubclassOf<AIFTacticalCameraRig> TacticalCameraRigClass;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputMappingContext> TacticalMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input", meta = (ClampMin = "0"))
	int32 TacticalMappingPriority = 1;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> ToggleTacticalModeAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> PanAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> ZoomAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> RotateAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> SelectAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> SelectModifierAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> CommandAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> FormationLineAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> FormationSquareAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Input")
	TSoftObjectPtr<UInputAction> FormationCircleAction;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Selection", meta = (ClampMin = "1.0"))
	float MarqueeDragThresholdPixels = 8.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Selection", meta = (ClampMin = "10.0"))
	float PawnClickToleranceRadius = 65.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Selection")
	FLinearColor DefaultMarqueeFillColor = FLinearColor(0.10f, 0.72f, 1.0f, 0.22f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Selection")
	FLinearColor DefaultMarqueeBorderColor = FLinearColor(0.28f, 0.88f, 1.0f, 0.95f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Selection", meta = (ClampMin = "0.5"))
	float DefaultMarqueeBorderThickness = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Orders", meta = (ClampMin = "1000.0"))
	float CommandTraceDistance = 15000.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Orders", meta = (ClampMin = "10.0"))
	float MoveOrderAcceptanceRadius = 20.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Orders", meta = (ClampMin = "50.0"))
	float FollowOrderRadius = 250.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Orders", meta = (ClampMin = "100.0"))
	float AttackOrderClusterRadius = 450.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Orders", meta = (ClampMin = "50.0"))
	float AttackOrderTargetSpreadPenalty = 180.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Formation", meta = (ClampMin = "80.0"))
	float FormationLateralSpacing = 105.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Formation", meta = (ClampMin = "80.0"))
	float FormationRankSpacing = 115.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Formation", meta = (ClampMin = "20.0"))
	float FormationDragThresholdCm = 35.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Formation", meta = (ClampMin = "10.0"))
	float FormationPreviewRadiusCm = 36.f;

	/** Saved Material Instance for formation slot preview decals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Tactical|Indicators")
	TSoftObjectPtr<UMaterialInterface> SlotPreviewMaterial;

	/** Saved Material Instance for Ranged unit firing arc decals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Tactical|Indicators")
	TSoftObjectPtr<UMaterialInterface> RangedRangeConeMaterial;

	/** Saved Material Instance for Siege unit firing arc decals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Tactical|Indicators")
	TSoftObjectPtr<UMaterialInterface> SiegeRangeConeMaterial;

	/** Vertical projection depth for the terrain-hugging firing arc decal (cm). */
	UPROPERTY(EditDefaultsOnly, AdvancedDisplay, Category = "IronField|Tactical|Firing Arc", meta = (ClampMin = "100.0", DisplayName = "Firing Arc Projection Depth (cm)"))
	float FiringArcProjectionDepthCm = 650.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX")
	TSoftObjectPtr<UParticleSystem> MoveOrderCascadeVFX;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX")
	TSoftObjectPtr<UParticleSystem> AttackOrderCascadeVFX;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX")
	TSoftObjectPtr<UParticleSystem> FollowOrderCascadeVFX;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX", meta = (ClampMin = "0.1"))
	float OrderMarkerDurationSeconds = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX", meta = (ClampMin = "0.1"))
	float OrderMarkerScale = 1.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|VFX", meta = (ClampMin = "0.0"))
	float OrderMarkerOverheadOffsetCm = 25.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|UI")
	TSoftClassPtr<UIFTacticalHUDWidget> TacticalHUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Build")
	TSoftObjectPtr<UInputAction> RotateBuildAction;

private:
	void RequestTacticalAssets();
	void HandleTacticalAssetsLoaded();
	void BindTacticalInputActions();
	void EnsureTacticalHUDWidgetCreated();
	void ShowTacticalHUDWidget();
	void HideTacticalHUDWidget();
	AIFTacticalCameraRig* EnsureCameraRigSpawned();

	void AddTacticalMappingContext();
	void RemoveTacticalMappingContext();

	void HandlePanInput(const FInputActionValue& Value);
	void HandlePanStopped();
	void HandleZoomInput(const FInputActionValue& Value);
	void HandleRotateInput(const FInputActionValue& Value);
	void HandleRotateStopped();
	void HandleSelectStarted();
	void HandleSelectTriggered();
	void HandleSelectCompleted();
	void HandleSelectModifierStarted();
	void HandleSelectModifierCompleted();
	void HandleCommandStarted();
	void HandleCommandTriggered();
	void HandleCommandCompleted();
	void HandleRotateBuildInput();
	void HandleEscapeCancelInput();

	void HandleApplicationActivationChanged(bool bIsAppActive);

	UFUNCTION()
	void HandleSelectedUnitDied(AIFBaseCharacter* DeadCharacter);

	UFUNCTION()
	void HandleSelectedSiegeDestroyed(AIFSiegeEngine* DestroyedEngine);

	UFUNCTION()
	void HandleHighlightedHostileDied(AIFBaseCharacter* DeadCharacter);

	UFUNCTION()
	void HandleHighlightedHostileSiegeDestroyed(AIFSiegeEngine* DestroyedEngine);

	UFUNCTION()
	void HandleHighlightedStructureDestroyed(AIFStructure* DestroyedStructure, AActor* KillerActor);

	UFUNCTION()
	void HandleHighlightedTerritoryOwnershipChanged(AIFTerritory* Territory, uint8 PreviousTeamId, uint8 NewTeamId);

	UFUNCTION()
	void HandleBuildPlacementModeChanged(bool bIsPlacementActive, UIFStructureDataAsset* ActiveStructureData);

	void PerformSingleClickSelection();
	void PerformMarqueeSelection(const FVector2D& StartPos, const FVector2D& EndPos);
	void HandleCommandOnActorTarget(AActor* TargetActor, APawn* PlayerPawn);
	void HandleCommandOnHostileStructure(AIFStructure* HostileStructure, APawn* PlayerPawn, const FVector& RayOrigin, const FVector& RayDir);
	bool TryHandleCommandOnFriendlyStructure(AIFStructure* FriendlyStructure, APawn* PlayerPawn);

	void SelectVisibleUnitsOfType(AIFUnitCharacter* HitUnit);
	void SelectVisibleSiegeEnginesOfType(AIFSiegeEngine* HitEngine);
	void ApplyMixedSelection(const TArray<AIFUnitCharacter*>& Units, const TArray<AIFSiegeEngine*>& Engines, bool bAdd);
	void SetHighlightedHostileTarget(AIFUnitCharacter* HostileUnit);
	void ClearHighlightedHostileTarget();
	void SetHighlightedHostileSiegeEngine(AIFSiegeEngine* HostileEngine);
	void ClearHighlightedHostileSiegeEngine();
	void SetHighlightedHostileStructure(AIFStructure* HostileStructure);
	void ClearHighlightedHostileStructure();
	void BindUnitDeath(AIFUnitCharacter* Unit);
	void UnbindUnitDeath(AIFUnitCharacter* Unit);
	void BindSiegeDestroyed(AIFSiegeEngine* Engine);
	void UnbindSiegeDestroyed(AIFSiegeEngine* Engine);
	void BindHostileDeath(AIFUnitCharacter* Hostile);
	void UnbindHostileDeath(AIFUnitCharacter* Hostile);
	void BindHostileSiegeDestroyed(AIFSiegeEngine* Hostile);
	void UnbindHostileSiegeDestroyed(AIFSiegeEngine* Hostile);
	void BindStructureDestroyed(AIFStructure* Structure);
	void UnbindStructureDestroyed(AIFStructure* Structure);
	void PruneInvalidUnits();
	void UpdateHUDMarqueeRect(bool bActive);
	void UpdateHUDFormationPreview(bool bActive);
	void BroadcastSelectionCount();

	bool IsSelectModifierDown() const;
	FVector ResolvePreviewCameraForward() const;
	FIFFormationPlacementRequest BuildFormationRequest(
		const FVector& AnchorPoint,
		const FVector& DragEndPoint,
		const FVector& SquadCentroid,
		bool bIsDrag) const;
	void UpdateFormationDragPreview();
	void IssueFormationMoveOrder();
	void WarmFormationPreviewDecals();
	void SpawnOrderMarkerVFX(EIFTacticalOrderType OrderType, const FVector& Location, AActor* AttachTarget = nullptr);
	void SyncOrderMarkerTimeDilation(float EffectiveWorldDilation);
	void CleanupOrderMarkerVFX();
	UDecalComponent* GetOrCreateIndicatorDecal(TArray<TObjectPtr<UDecalComponent>>& Decals, int32 Index, bool bSlotPreview);
	static void HideIndicatorDecals(const TArray<TObjectPtr<UDecalComponent>>& Decals, int32 FirstIndex = 0);
	void RefreshFiringArcIndicators();
	void HideFiringArcIndicators();
	void ReformSelectedSquadInActiveFormation();

	float ComputeDilatedBlendTime(float DesiredRealSeconds, float StartDilation, float EndDilation) const;
	AIFPlayerController* GetOwningPlayerController() const;
	AIFTacticalHUD* GetTacticalHUD() const;
	UIFBuildingComponent* GetBuildingComponent() const;

	UPROPERTY(Transient)
	TObjectPtr<AIFTacticalCameraRig> TacticalCameraRig;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> FormationPreviewDecals;

	UPROPERTY(Transient)
	TObjectPtr<UIFTacticalHUDWidget> TacticalHUDWidget;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> FiringArcDecals;

	TWeakObjectPtr<UParticleSystemComponent> ActiveOrderMarkerPSC;
	TWeakObjectPtr<AIFTerritory> HighlightedStructureTerritory;
	FTimerHandle OrderMarkerTimerHandle;
	double OrderMarkerExpireRealTime = 0.0;

	TSharedPtr<FStreamableHandle> TacticalAssetsLoadHandle;
	FDelegateHandle AppActivationHandle;

	TSet<TObjectKey<UInputAction>> BoundInputActions;
	FIFTacticalSelectionState SelectionState;
	TWeakObjectPtr<AIFUnitCharacter> LastClickedUnit;
	TWeakObjectPtr<AIFSiegeEngine> LastClickedSiegeEngine;
	double LastUnitClickSeconds = -1.0;
	mutable TArray<FHitResult> GroundTraceScratchHits;

	EIFTacticalFormationType ActiveFormationType = EIFTacticalFormationType::Line;
	FVector FormationDragStartPoint = FVector::ZeroVector;
	FVector2D FormationDragStartCursor = FVector2D::ZeroVector;
	FVector FormationDragCurrentPoint = FVector::ZeroVector;
	FVector LastCommandRayOrigin = FVector::ZeroVector;
	FVector LastCommandRayDirection = FVector::ZeroVector;
	FVector LastPreviewGroundPoint = FVector::ZeroVector;
	FVector PreviewSquadCentroid = FVector::ZeroVector;
	EIFTacticalFormationType LastPreviewFormationType = EIFTacticalFormationType::Line;
	uint32 LastPreviewNavigationRevision = 0;
	bool bHasCommandRay = false;
	bool bPreviewDirty = true;
	TArray<FIFFormationMember> PreviewMembers;
	FIFFormationPlan PreviewPlan;

	bool bIsTacticalModeActive = false;
	bool bIsSelectModifierHeld = false;
	bool bIsCommandPressed = false;
	bool bCommandHandledOnPress = false;
	bool bIsFormationDragging = false;
};
