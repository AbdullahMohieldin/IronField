#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IFTacticalCameraRig.generated.h"

class APawn;
class APlayerController;
class UCameraComponent;
class UMaterialParameterCollection;
class USceneComponent;
class USpringArmComponent;

/**
 * Overhead RTS camera rig used while Tactical Command Mode is active.
 * Keeps tick disabled in Action Mode and uses undilated delta time while active
 * (and during slow-mo exit ramps) so panning, zoom, rotation, RTS drag/edge controls,
 * and time dilation stay smooth.
 */
UCLASS()
class IRONFIELD_API AIFTacticalCameraRig : public AActor
{
	GENERATED_BODY()

public:
	AIFTacticalCameraRig();

	virtual void Tick(float DeltaSeconds) override;

	void ActivateTacticalCamera(
		const APawn* CommanderPawn,
		float InitialYaw,
		float InTargetTimeDilation,
		float InRampDurationSeconds,
		APlayerController* InPlayerController = nullptr);
	void DeactivateTacticalCamera(float InRampDurationSeconds);
	void ForceResetTimeDilation();

	void SetPanInput(const FVector2D& InPanInput);
	void AddZoomInput(float WheelDelta);
	void SetYawInput(float InYawInput);
	void SetMarqueeSelectionActive(bool bActive);
	void FocusOnLocation(const FVector& WorldLocation);
	void SnapFocusToLocation(const FVector& WorldLocation);
	void ClearControlInputs();

	bool IsTacticalCameraActive() const { return bIsTacticalActive; }
	float GetCurrentArmLength() const;
	bool GetTacticalCameraView(struct FMinimalViewInfo& OutView) const;
	void GetResolvedArenaBoundsXY(FVector2D& OutMin, FVector2D& OutMax) const;

	/** Resolves world XY playable bounds identically to this rig (CameraBoundsVolume -> NavMeshBounds -> Fallback). */
	static bool ComputeArenaBoundsXY(
		const UWorld* World,
		FVector2D& OutMin,
		FVector2D& OutMax,
		float NavMeshInsetCm = 500.f,
		const FVector2D& FallbackMin = FVector2D(-22500.f, -25000.f),
		const FVector2D& FallbackMax = FVector2D(22500.f, 25000.f));

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Tactical|Camera")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Tactical|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Tactical|Camera")
	TObjectPtr<UCameraComponent> TacticalCamera;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom", meta = (ClampMin = "100.0"))
	float MinArmLength = 1000.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom", meta = (ClampMin = "100.0"))
	float MaxArmLength = 7500.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DefaultZoomAlpha = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom", meta = (ClampMin = "0.01", ClampMax = "0.5"))
	float ZoomStep = 0.08f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom", meta = (ClampMin = "0.1"))
	float ZoomInterpSpeed = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Zoom")
	bool bInvertZoom = false;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Angle", meta = (ClampMin = "-89.0", ClampMax = "-10.0"))
	float MinPitchDegrees = -75.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Angle", meta = (ClampMin = "-89.0", ClampMax = "-10.0"))
	float MaxPitchDegrees = -25.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Angle", meta = (ClampMin = "-89.0", ClampMax = "-10.0"))
	float DefaultPitchDegrees = -52.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Angle", meta = (ClampMin = "0.1"))
	float PitchInterpSpeed = 18.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Angle", meta = (ClampMin = "0.01"))
	float PitchSensitivityDegPerPixel = 0.22f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "0.0"))
	float MinPanSpeed = 1800.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "0.0"))
	float MaxPanSpeed = 7500.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "0.0"))
	float YawRotationSpeed = 110.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "0.01"))
	float OrbitSensitivityDegPerPixel = 0.28f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement")
	bool bEnableEdgeScroll = true;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float EdgeScrollMarginPixels = 18.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float FocusInterpSpeed = 14.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float PanAccelerationInterpSpeed = 26.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float PanDecelerationInterpSpeed = 20.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float YawAccelerationInterpSpeed = 22.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Movement", meta = (ClampMin = "1.0"))
	float YawDecelerationInterpSpeed = 18.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Bounds", meta = (ClampMin = "0.0"))
	float MaxPanRadiusFromCommander = 0.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Bounds", meta = (ClampMin = "0.0"))
	float NavMeshBoundsInsetCm = 500.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Bounds")
	bool bUseWorldBoundsClamp = true;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Bounds", meta = (EditCondition = "bUseWorldBoundsClamp"))
	FVector2D WorldBoundsMin = FVector2D(-22500.f, -25000.f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Bounds", meta = (EditCondition = "bUseWorldBoundsClamp"))
	FVector2D WorldBoundsMax = FVector2D(22500.f, 25000.f);

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Terrain", meta = (ClampMin = "0.0"))
	float GroundTraceUpOffset = 1800.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Terrain", meta = (ClampMin = "0.0"))
	float GroundTraceDownOffset = 2200.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Terrain", meta = (ClampMin = "0.0"))
	float MaxGroundStepHeightDelta = 1200.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Terrain", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinWalkableNormalZ = 0.65f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Camera|Terrain", meta = (ClampMin = "0.1"))
	float GroundZInterpSpeed = 6.f;

	/** MPC asset exposing scalar parameter TacticalFadeAlpha (0 = opaque Action Mode, 1 = faded roofs in Tactical Mode). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Occlusion")
	TObjectPtr<UMaterialParameterCollection> TacticalOcclusionMPC;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Tactical|Occlusion", meta = (ClampMin = "0.5"))
	float TacticalFadeInterpSpeed = 8.f;

private:
	void ResolveArenaBoundsXY();
	void UpdateTimeDilationRamp(float RealDeltaSeconds);
	void UpdateTacticalOcclusionMPC(float RealDeltaSeconds);
	void WriteTacticalFadeAlphaToMPC(float Alpha);
	void ApplyCameraZoom();
	void ApplyCameraPitch();
	void UpdateTerrainFollowZ(float XYLocationX, float XYLocationY, float RealDeltaSeconds);
	FVector2D PollEdgeScrollInput() const;
	void PollMMBOrbit();
	FVector ClampLocationToBounds(const FVector& DesiredLocation) const;

	TWeakObjectPtr<const APawn> TrackedCommander;
	TWeakObjectPtr<APlayerController> OwningPlayerController;
	FVector ActivationOrigin = FVector::ZeroVector;

	FVector2D ActivePanInput = FVector2D::ZeroVector;
	FVector CurrentPanVelocity = FVector::ZeroVector;
	float ActiveYawInput = 0.f;
	float CurrentYawDegrees = 0.f;
	float TargetYawDegrees = 0.f;

	float CurrentZoomAlpha = 0.35f;
	float TargetZoomAlpha = 0.35f;
	float CurrentPitchDegrees = -52.f;
	float TargetPitchDegrees = -52.f;
	bool bHasInitializedZoom = false;

	float CurrentGroundZ = 0.f;
	float TargetGroundZ = 0.f;

	float CurrentTimeDilation = 1.f;
	float TargetTimeDilation = 1.f;
	float TimeDilationRampRate = 0.f;

	float CurrentTacticalFadeAlpha = 0.f;
	float TargetTacticalFadeAlpha = 0.f;

	bool bIsTacticalActive = false;
	bool bNeedsInitialGroundTrace = false;
	bool bIsMarqueeSelectionActive = false;

	bool bIsMMBOrbiting = false;
	FVector2D LastOrbitMousePos = FVector2D::ZeroVector;

	bool bIsFocusing = false;
	FVector FocusTargetLocation = FVector::ZeroVector;

	/** Cached XY arena bounds resolved once in BeginPlay (CameraBoundsVolume -> NavMeshBoundsVolume union -> fallback). */
	bool bHasResolvedArenaBounds = false;
	FVector2D ResolvedArenaBoundsMin = FVector2D(-22500.f, -25000.f);
	FVector2D ResolvedArenaBoundsMax = FVector2D(22500.f, 25000.f);
};
