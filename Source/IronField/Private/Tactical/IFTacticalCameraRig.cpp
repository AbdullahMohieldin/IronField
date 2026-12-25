#include "Tactical/IFTacticalCameraRig.h"

#include "Tactical/IFTacticalCameraBoundsVolume.h"

#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/App.h"
#include "NavMesh/NavMeshBoundsVolume.h"

AIFTacticalCameraRig::AIFTacticalCameraRig()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(SceneRoot);
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bDoCollisionTest = false;
	CameraBoom->bEnableCameraLag = false;
	CameraBoom->bEnableCameraRotationLag = false;
	CameraBoom->bInheritPitch = false;
	CameraBoom->bInheritYaw = true;
	CameraBoom->bInheritRoll = false;
	CameraBoom->TargetArmLength = FMath::Lerp(MinArmLength, MaxArmLength, DefaultZoomAlpha);
	CameraBoom->SetRelativeRotation(FRotator(FMath::Clamp(DefaultPitchDegrees, MinPitchDegrees, MaxPitchDegrees), 0.f, 0.f));

	TacticalCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("TacticalCamera"));
	TacticalCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	TacticalCamera->bUsePawnControlRotation = false;
}

void AIFTacticalCameraRig::BeginPlay()
{
	Super::BeginPlay();
	ResolveArenaBoundsXY();
}

bool AIFTacticalCameraRig::ComputeArenaBoundsXY(
	const UWorld* World,
	FVector2D& OutMin,
	FVector2D& OutMax,
	float NavMeshInsetCm,
	const FVector2D& FallbackMin,
	const FVector2D& FallbackMax)
{
	OutMin = FVector2D(FMath::Min(FallbackMin.X, FallbackMax.X), FMath::Min(FallbackMin.Y, FallbackMax.Y));
	OutMax = FVector2D(FMath::Max(FallbackMin.X, FallbackMax.X), FMath::Max(FallbackMin.Y, FallbackMax.Y));

	if (!IsValid(World))
	{
		return false;
	}

	// (a) First placed AIFTacticalCameraBoundsVolume takes priority.
	for (TActorIterator<AIFTacticalCameraBoundsVolume> It(World); It; ++It)
	{
		const AIFTacticalCameraBoundsVolume* const Volume = *It;
		if (IsValid(Volume))
		{
			Volume->GetWorldBoundsXY(OutMin, OutMax);
			return true;
		}
	}

	// (b) Union of placed ANavMeshBoundsVolume XY extents, inset by NavMeshInsetCm.
	FBox2D NavUnion(ForceInit);
	for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
	{
		const ANavMeshBoundsVolume* const NavVolume = *It;
		if (!IsValid(NavVolume))
		{
			continue;
		}
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		NavVolume->GetActorBounds(false, Origin, Extent);
		NavUnion += FVector2D(Origin.X - Extent.X, Origin.Y - Extent.Y);
		NavUnion += FVector2D(Origin.X + Extent.X, Origin.Y + Extent.Y);
	}

	if (NavUnion.bIsValid)
	{
		const FVector2D Inset(NavMeshInsetCm, NavMeshInsetCm);
		const FVector2D InsetMin = NavUnion.Min + Inset;
		const FVector2D InsetMax = NavUnion.Max - Inset;
		if (InsetMin.X < InsetMax.X && InsetMin.Y < InsetMax.Y)
		{
			OutMin = InsetMin;
			OutMax = InsetMax;
		}
		else
		{
			OutMin = NavUnion.Min;
			OutMax = NavUnion.Max;
		}
		return true;
	}

	return false;
}

void AIFTacticalCameraRig::ResolveArenaBoundsXY()
{
	bHasResolvedArenaBounds = ComputeArenaBoundsXY(
		GetWorld(),
		ResolvedArenaBoundsMin,
		ResolvedArenaBoundsMax,
		NavMeshBoundsInsetCm,
		WorldBoundsMin,
		WorldBoundsMax);

	if (!bHasResolvedArenaBounds && bUseWorldBoundsClamp)
	{
		bHasResolvedArenaBounds = true;
	}
}

void AIFTacticalCameraRig::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ForceResetTimeDilation();
	Super::EndPlay(EndPlayReason);
}

void AIFTacticalCameraRig::ActivateTacticalCamera(
	const APawn* CommanderPawn,
	float InitialYaw,
	float InTargetTimeDilation,
	float InRampDurationSeconds,
	APlayerController* InPlayerController)
{
	bIsTacticalActive = true;
	TrackedCommander = CommanderPawn;
	OwningPlayerController = InPlayerController;
	ClearControlInputs();
	CurrentPanVelocity = FVector::ZeroVector;
	CurrentYawDegrees = FRotator::NormalizeAxis(InitialYaw);
	TargetYawDegrees = CurrentYawDegrees;

	// Preserve zoom and pitch across Tab toggles; initialize only on first activation.
	if (!bHasInitializedZoom)
	{
		CurrentZoomAlpha = FMath::Clamp(DefaultZoomAlpha, 0.f, 1.f);
		TargetZoomAlpha = CurrentZoomAlpha;
		CurrentPitchDegrees = FMath::Clamp(DefaultPitchDegrees, MinPitchDegrees, MaxPitchDegrees);
		TargetPitchDegrees = CurrentPitchDegrees;
		bHasInitializedZoom = true;
	}
	ApplyCameraZoom();
	ApplyCameraPitch();

	FVector InitialLocation = GetActorLocation();
	if (IsValid(CommanderPawn))
	{
		InitialLocation = CommanderPawn->GetActorLocation();
	}
	InitialLocation = ClampLocationToBounds(InitialLocation);

	ActivationOrigin = InitialLocation;
	CurrentGroundZ = InitialLocation.Z;
	TargetGroundZ = InitialLocation.Z;
	bNeedsInitialGroundTrace = true;

	SetActorLocationAndRotation(
		InitialLocation,
		FRotator(0.f, InitialYaw, 0.f),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);

	TargetTimeDilation = FMath::Clamp(InTargetTimeDilation, 0.1f, 1.f);
	CurrentTimeDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	TargetTacticalFadeAlpha = 1.f;

	if (InRampDurationSeconds > 0.f)
	{
		TimeDilationRampRate = FMath::Abs(TargetTimeDilation - CurrentTimeDilation) / InRampDurationSeconds;
	}
	else
	{
		TimeDilationRampRate = 0.f;
		CurrentTimeDilation = TargetTimeDilation;
		UGameplayStatics::SetGlobalTimeDilation(this, CurrentTimeDilation);
	}

	SetActorTickEnabled(true);
}

void AIFTacticalCameraRig::DeactivateTacticalCamera(float InRampDurationSeconds)
{
	bIsTacticalActive = false;
	ClearControlInputs();
	CurrentPanVelocity = FVector::ZeroVector;
	TargetTacticalFadeAlpha = 0.f;

	if (InRampDurationSeconds <= 0.f)
	{
		ForceResetTimeDilation();
		return;
	}

	TargetTimeDilation = 1.f;
	CurrentTimeDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	TimeDilationRampRate = FMath::Abs(TargetTimeDilation - CurrentTimeDilation) / InRampDurationSeconds;

	if (FMath::IsNearlyEqual(CurrentTimeDilation, 1.f, 0.001f)
		&& FMath::IsNearlyZero(CurrentTacticalFadeAlpha, 0.005f))
	{
		ForceResetTimeDilation();
		return;
	}

	SetActorTickEnabled(true);
}

void AIFTacticalCameraRig::ForceResetTimeDilation()
{
	bIsTacticalActive = false;
	ClearControlInputs();
	CurrentPanVelocity = FVector::ZeroVector;
	CurrentTimeDilation = 1.f;
	TargetTimeDilation = 1.f;
	TimeDilationRampRate = 0.f;
	CurrentTacticalFadeAlpha = 0.f;
	TargetTacticalFadeAlpha = 0.f;
	WriteTacticalFadeAlphaToMPC(0.f);

	if (IsValid(GetWorld()))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}

	SetActorTickEnabled(false);
}

void AIFTacticalCameraRig::SetPanInput(const FVector2D& InPanInput)
{
	ActivePanInput = InPanInput.GetClampedToMaxSize(1.f);
	if (!ActivePanInput.IsNearlyZero())
	{
		bIsFocusing = false;
	}
}

void AIFTacticalCameraRig::AddZoomInput(float WheelDelta)
{
	if (FMath::IsNearlyZero(WheelDelta))
	{
		return;
	}

	const float SignedDelta = bInvertZoom ? WheelDelta : -WheelDelta;
	TargetZoomAlpha = FMath::Clamp(TargetZoomAlpha + SignedDelta * ZoomStep, 0.f, 1.f);
}

void AIFTacticalCameraRig::SetYawInput(float InYawInput)
{
	ActiveYawInput = FMath::Clamp(InYawInput, -1.f, 1.f);
}

void AIFTacticalCameraRig::SetMarqueeSelectionActive(bool bActive)
{
	bIsMarqueeSelectionActive = bActive;
}

void AIFTacticalCameraRig::FocusOnLocation(const FVector& WorldLocation)
{
	const FVector Clamped = ClampLocationToBounds(WorldLocation);
	CurrentPanVelocity = FVector::ZeroVector;
	FocusTargetLocation = FVector(Clamped.X, Clamped.Y, CurrentGroundZ);
	bIsFocusing = true;
}

void AIFTacticalCameraRig::SnapFocusToLocation(const FVector& WorldLocation)
{
	const FVector Clamped = ClampLocationToBounds(WorldLocation);
	bIsFocusing = false;
	CurrentPanVelocity = FVector::ZeroVector;
	bNeedsInitialGroundTrace = true;
	UpdateTerrainFollowZ(Clamped.X, Clamped.Y, 1.f);
	SetActorLocation(FVector(Clamped.X, Clamped.Y, CurrentGroundZ));
}

float AIFTacticalCameraRig::GetCurrentArmLength() const
{
	return IsValid(CameraBoom) ? CameraBoom->TargetArmLength : FMath::Lerp(MinArmLength, MaxArmLength, CurrentZoomAlpha);
}

bool AIFTacticalCameraRig::GetTacticalCameraView(FMinimalViewInfo& OutView) const
{
	if (!IsValid(TacticalCamera))
	{
		return false;
	}
	TacticalCamera->GetCameraView(0.f, OutView);
	return true;
}

void AIFTacticalCameraRig::GetResolvedArenaBoundsXY(FVector2D& OutMin, FVector2D& OutMax) const
{
	OutMin = ResolvedArenaBoundsMin;
	OutMax = ResolvedArenaBoundsMax;
}

void AIFTacticalCameraRig::ClearControlInputs()
{
	ActivePanInput = FVector2D::ZeroVector;
	ActiveYawInput = 0.f;
	bIsMMBOrbiting = false;
	bIsMarqueeSelectionActive = false;
	bIsFocusing = false;
}

void AIFTacticalCameraRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Use true engine delta so GlobalTimeDilation (0.35x) and ramp transitions never skew RTS motion.
	const float RealDeltaSeconds = FMath::Clamp(static_cast<float>(FApp::GetDeltaTime()), 0.f, 0.05f);

	UpdateTimeDilationRamp(RealDeltaSeconds);
	UpdateTacticalOcclusionMPC(RealDeltaSeconds);

	if (!bIsTacticalActive)
	{
		if (FMath::IsNearlyEqual(CurrentTimeDilation, 1.f, 0.001f)
			&& FMath::IsNearlyZero(CurrentTacticalFadeAlpha, 0.005f))
		{
			ForceResetTimeDilation();
		}
		return;
	}

	if (!FMath::IsNearlyEqual(CurrentZoomAlpha, TargetZoomAlpha, 0.0005f))
	{
		CurrentZoomAlpha = FMath::FInterpTo(CurrentZoomAlpha, TargetZoomAlpha, RealDeltaSeconds, ZoomInterpSpeed);
		ApplyCameraZoom();
	}

	if (!FMath::IsNearlyEqual(CurrentPitchDegrees, TargetPitchDegrees, 0.01f))
	{
		CurrentPitchDegrees = FMath::FInterpTo(CurrentPitchDegrees, TargetPitchDegrees, RealDeltaSeconds, PitchInterpSpeed);
		ApplyCameraPitch();
	}

	PollMMBOrbit();

	if (!FMath::IsNearlyZero(ActiveYawInput))
	{
		TargetYawDegrees = FRotator::NormalizeAxis(TargetYawDegrees + ActiveYawInput * YawRotationSpeed * RealDeltaSeconds);
	}

	const float YawDelta = FRotator::NormalizeAxis(TargetYawDegrees - CurrentYawDegrees);
	if (!FMath::IsNearlyZero(YawDelta, 0.01f))
	{
		const float YawInterpSpeed = FMath::IsNearlyZero(ActiveYawInput) && !bIsMMBOrbiting ? YawDecelerationInterpSpeed : YawAccelerationInterpSpeed;
		const float Step = FMath::FInterpTo(0.f, YawDelta, RealDeltaSeconds, YawInterpSpeed);
		CurrentYawDegrees = FRotator::NormalizeAxis(CurrentYawDegrees + Step);
		FRotator NewRot = GetActorRotation();
		NewRot.Yaw = CurrentYawDegrees;
		SetActorRotation(NewRot);
	}

	FVector NewLocation = GetActorLocation();
	const FVector2D EdgePanInput = bIsFocusing ? FVector2D::ZeroVector : PollEdgeScrollInput();
	const FVector2D CombinedPanInput = (!ActivePanInput.IsNearlyZero() ? ActivePanInput : EdgePanInput).GetClampedToMaxSize(1.f);
	if (!ActivePanInput.IsNearlyZero())
	{
		bIsFocusing = false;
	}

	FVector TargetPanVelocity = FVector::ZeroVector;
	if (!CombinedPanInput.IsNearlyZero())
	{
		const FRotator YawOnly(0.f, GetActorRotation().Yaw, 0.f);
		const FRotationMatrix YawMatrix(YawOnly);
		const FVector Forward2D = YawMatrix.GetUnitAxis(EAxis::X);
		const FVector Right2D = YawMatrix.GetUnitAxis(EAxis::Y);

		const float PanSpeed = FMath::Lerp(MinPanSpeed, MaxPanSpeed, CurrentZoomAlpha);
		TargetPanVelocity = (Forward2D * CombinedPanInput.Y + Right2D * CombinedPanInput.X) * PanSpeed;
	}

	const float PanInterpSpeed = CombinedPanInput.IsNearlyZero() ? PanDecelerationInterpSpeed : PanAccelerationInterpSpeed;
	CurrentPanVelocity = FMath::VInterpTo(CurrentPanVelocity, TargetPanVelocity, RealDeltaSeconds, PanInterpSpeed);
	if (CombinedPanInput.IsNearlyZero() && CurrentPanVelocity.SizeSquared2D() < 1.f)
	{
		CurrentPanVelocity = FVector::ZeroVector;
	}

	if (bIsFocusing)
	{
		const FVector2D CurrentXY(NewLocation.X, NewLocation.Y);
		const FVector2D TargetXY(FocusTargetLocation.X, FocusTargetLocation.Y);
		const FVector2D InterpedXY = FMath::Vector2DInterpTo(CurrentXY, TargetXY, RealDeltaSeconds, FocusInterpSpeed);
		NewLocation.X = InterpedXY.X;
		NewLocation.Y = InterpedXY.Y;
		if (FVector2D::DistSquared(InterpedXY, TargetXY) <= FMath::Square(25.f))
		{
			bIsFocusing = false;
		}
	}
	else
	{
		NewLocation += CurrentPanVelocity * RealDeltaSeconds;
	}

	NewLocation = ClampLocationToBounds(NewLocation);
	UpdateTerrainFollowZ(NewLocation.X, NewLocation.Y, RealDeltaSeconds);
	NewLocation.Z = CurrentGroundZ;

	SetActorLocation(NewLocation);
}

FVector2D AIFTacticalCameraRig::PollEdgeScrollInput() const
{
	if (!bEnableEdgeScroll || bIsMMBOrbiting || bIsMarqueeSelectionActive)
	{
		return FVector2D::ZeroVector;
	}

	if (FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive())
	{
		return FVector2D::ZeroVector;
	}

	const APlayerController* const PC = OwningPlayerController.Get();
	if (!IsValid(PC))
	{
		return FVector2D::ZeroVector;
	}

	int32 ViewportX = 0;
	int32 ViewportY = 0;
	PC->GetViewportSize(ViewportX, ViewportY);
	if (ViewportX <= 0 || ViewportY <= 0)
	{
		return FVector2D::ZeroVector;
	}

	float MouseX = 0.f;
	float MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY))
	{
		return FVector2D::ZeroVector;
	}

	// Suppress when cursor lies outside the active viewport bounds.
	if (MouseX < 0.f || MouseY < 0.f || MouseX > static_cast<float>(ViewportX) || MouseY > static_cast<float>(ViewportY))
	{
		return FVector2D::ZeroVector;
	}

	FVector2D EdgeInput = FVector2D::ZeroVector;
	if (MouseX <= EdgeScrollMarginPixels)
	{
		EdgeInput.X = -1.f;
	}
	else if (MouseX >= static_cast<float>(ViewportX) - EdgeScrollMarginPixels)
	{
		EdgeInput.X = 1.f;
	}

	if (MouseY <= EdgeScrollMarginPixels)
	{
		EdgeInput.Y = 1.f;
	}
	else if (MouseY >= static_cast<float>(ViewportY) - EdgeScrollMarginPixels)
	{
		EdgeInput.Y = -1.f;
	}

	return EdgeInput;
}

void AIFTacticalCameraRig::PollMMBOrbit()
{
	const APlayerController* const PC = OwningPlayerController.Get();
	if (!IsValid(PC) || !PC->IsInputKeyDown(EKeys::MiddleMouseButton))
	{
		bIsMMBOrbiting = false;
		return;
	}

	float MouseX = 0.f;
	float MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY))
	{
		bIsMMBOrbiting = false;
		return;
	}

	const FVector2D CurrentMouse(MouseX, MouseY);
	if (!bIsMMBOrbiting)
	{
		bIsMMBOrbiting = true;
		LastOrbitMousePos = CurrentMouse;
		return;
	}

	const float DeltaX = CurrentMouse.X - LastOrbitMousePos.X;
	const float DeltaY = CurrentMouse.Y - LastOrbitMousePos.Y;
	LastOrbitMousePos = CurrentMouse;

	if (!FMath::IsNearlyZero(DeltaX))
	{
		TargetYawDegrees = FRotator::NormalizeAxis(TargetYawDegrees + DeltaX * OrbitSensitivityDegPerPixel);
	}
	if (!FMath::IsNearlyZero(DeltaY))
	{
		TargetPitchDegrees = FMath::Clamp(
			TargetPitchDegrees - DeltaY * PitchSensitivityDegPerPixel,
			MinPitchDegrees,
			MaxPitchDegrees);
	}
}

void AIFTacticalCameraRig::UpdateTimeDilationRamp(float RealDeltaSeconds)
{
	if (FMath::IsNearlyEqual(CurrentTimeDilation, TargetTimeDilation, 0.001f))
	{
		if (CurrentTimeDilation != TargetTimeDilation)
		{
			CurrentTimeDilation = TargetTimeDilation;
			UGameplayStatics::SetGlobalTimeDilation(this, CurrentTimeDilation);
		}
		return;
	}

	if (TimeDilationRampRate > 0.f)
	{
		CurrentTimeDilation = FMath::FInterpConstantTo(CurrentTimeDilation, TargetTimeDilation, RealDeltaSeconds, TimeDilationRampRate);
	}
	else
	{
		CurrentTimeDilation = TargetTimeDilation;
	}

	UGameplayStatics::SetGlobalTimeDilation(this, CurrentTimeDilation);
}

void AIFTacticalCameraRig::UpdateTacticalOcclusionMPC(float RealDeltaSeconds)
{
	if (FMath::IsNearlyEqual(CurrentTacticalFadeAlpha, TargetTacticalFadeAlpha, 0.002f))
	{
		if (CurrentTacticalFadeAlpha != TargetTacticalFadeAlpha)
		{
			CurrentTacticalFadeAlpha = TargetTacticalFadeAlpha;
			WriteTacticalFadeAlphaToMPC(CurrentTacticalFadeAlpha);
		}
		return;
	}

	CurrentTacticalFadeAlpha = FMath::FInterpTo(CurrentTacticalFadeAlpha, TargetTacticalFadeAlpha, RealDeltaSeconds, TacticalFadeInterpSpeed);
	WriteTacticalFadeAlphaToMPC(CurrentTacticalFadeAlpha);
}

void AIFTacticalCameraRig::WriteTacticalFadeAlphaToMPC(float Alpha)
{
	UWorld* const World = GetWorld();
	if (IsValid(World) && IsValid(TacticalOcclusionMPC))
	{
		UKismetMaterialLibrary::SetScalarParameterValue(World, TacticalOcclusionMPC, TEXT("TacticalFadeAlpha"), FMath::Clamp(Alpha, 0.f, 1.f));
	}
}

void AIFTacticalCameraRig::ApplyCameraZoom()
{
	if (!IsValid(CameraBoom))
	{
		return;
	}

	CameraBoom->TargetArmLength = FMath::Lerp(MinArmLength, MaxArmLength, CurrentZoomAlpha);
}

void AIFTacticalCameraRig::ApplyCameraPitch()
{
	if (!IsValid(CameraBoom))
	{
		return;
	}

	CameraBoom->SetRelativeRotation(FRotator(CurrentPitchDegrees, 0.f, 0.f));
}

void AIFTacticalCameraRig::UpdateTerrainFollowZ(float XYLocationX, float XYLocationY, float RealDeltaSeconds)
{
	if (!bNeedsInitialGroundTrace
		&& CurrentPanVelocity.IsNearlyZero()
		&& !bIsFocusing
		&& FMath::IsNearlyEqual(CurrentGroundZ, TargetGroundZ, 0.5f))
	{
		return;
	}
	bNeedsInitialGroundTrace = false;

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const FVector TraceStart(XYLocationX, XYLocationY, CurrentGroundZ + GroundTraceUpOffset);
	const FVector TraceEnd(XYLocationX, XYLocationY, CurrentGroundZ - GroundTraceDownOffset);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFTacticalCamGround), false);
	QueryParams.AddIgnoredActor(this);
	if (const APawn* const Commander = TrackedCommander.Get())
	{
		QueryParams.AddIgnoredActor(Commander);
	}

	FCollisionObjectQueryParams GroundObjectParams;
	GroundObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);

	TArray<FHitResult> Hits;
	if (World->LineTraceMultiByObjectType(Hits, TraceStart, TraceEnd, GroundObjectParams, QueryParams))
	{
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* const HitComp = Hit.GetComponent();
			if (IsValid(HitComp) && HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough")))
			{
				continue;
			}
			if (!Hit.bStartPenetrating
				&& Hit.bBlockingHit
				&& Hit.ImpactNormal.Z >= MinWalkableNormalZ
				&& FMath::Abs(Hit.ImpactPoint.Z - CurrentGroundZ) <= MaxGroundStepHeightDelta)
			{
				TargetGroundZ = Hit.ImpactPoint.Z;
			}
			break;
		}
	}

	CurrentGroundZ = FMath::FInterpTo(CurrentGroundZ, TargetGroundZ, RealDeltaSeconds, GroundZInterpSpeed);
}

FVector AIFTacticalCameraRig::ClampLocationToBounds(const FVector& DesiredLocation) const
{
	FVector Clamped = DesiredLocation;

	if (!bHasResolvedArenaBounds && MaxPanRadiusFromCommander > 0.f)
	{
		const APawn* const Commander = TrackedCommander.Get();
		const FVector Anchor = IsValid(Commander) ? Commander->GetActorLocation() : ActivationOrigin;

		FVector2D Offset2D(Clamped.X - Anchor.X, Clamped.Y - Anchor.Y);
		const float MaxRadiusSq = FMath::Square(MaxPanRadiusFromCommander);
		if (Offset2D.SizeSquared() > MaxRadiusSq)
		{
			Offset2D = Offset2D.GetSafeNormal() * MaxPanRadiusFromCommander;
			Clamped.X = Anchor.X + Offset2D.X;
			Clamped.Y = Anchor.Y + Offset2D.Y;
		}
	}

	if (bHasResolvedArenaBounds)
	{
		Clamped.X = FMath::Clamp(Clamped.X, ResolvedArenaBoundsMin.X, ResolvedArenaBoundsMax.X);
		Clamped.Y = FMath::Clamp(Clamped.Y, ResolvedArenaBoundsMin.Y, ResolvedArenaBoundsMax.Y);
	}
	else if (bUseWorldBoundsClamp)
	{
		Clamped.X = FMath::Clamp(Clamped.X, FMath::Min(WorldBoundsMin.X, WorldBoundsMax.X), FMath::Max(WorldBoundsMin.X, WorldBoundsMax.X));
		Clamped.Y = FMath::Clamp(Clamped.Y, FMath::Min(WorldBoundsMin.Y, WorldBoundsMax.Y), FMath::Max(WorldBoundsMin.Y, WorldBoundsMax.Y));
	}

	return Clamped;
}