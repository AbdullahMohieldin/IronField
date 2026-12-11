#include "Castle/IFPlacementGhost.h"

#include "Castle/IFBuildingComponent.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

AIFPlacementGhost::AIFPlacementGhost()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.bTickEvenWhenPaused = false;
	// Run after AIFTacticalCameraRig pans/zooms so the ghost never lags 1 frame behind the camera.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	GhostRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GhostRoot"));
	SetRootComponent(GhostRoot);

	PrimaryPreviewMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PrimaryPreviewMesh"));
	PrimaryPreviewMesh->SetupAttachment(GhostRoot);
	PrimaryPreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PrimaryPreviewMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	PrimaryPreviewMesh->SetGenerateOverlapEvents(false);
	PrimaryPreviewMesh->SetCanEverAffectNavigation(false);
	PrimaryPreviewMesh->SetCastShadow(false);
	// Translucent ghost materials bypass Nanite rasterization, so force fallback meshes on Nanite castle assets.
	PrimaryPreviewMesh->bDisallowNanite = true;
	PrimaryPreviewMesh->bReceivesDecals = false;
	PrimaryPreviewMesh->SetVisibility(false);

	RangeRingPreviewMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RangeRingPreviewMesh"));
	RangeRingPreviewMesh->SetupAttachment(GhostRoot);
	RangeRingPreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RangeRingPreviewMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	RangeRingPreviewMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	RangeRingPreviewMesh->SetGenerateOverlapEvents(false);
	RangeRingPreviewMesh->SetCanEverAffectNavigation(false);
	RangeRingPreviewMesh->SetCastShadow(false);
	RangeRingPreviewMesh->bReceivesDecals = false;
	RangeRingPreviewMesh->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
	RangeRingPreviewMesh->SetVisibility(false);

	SetActorHiddenInGame(true);
}

void AIFPlacementGhost::SetOwningBuildingComponent(UIFBuildingComponent* InOwnerComponent)
{
	OwningBuildingComponent = InOwnerComponent;
}

void AIFPlacementGhost::BeginPreview(
	const UIFStructureDataAsset* InStructureData,
	UStaticMesh* InFallbackCubeMesh,
	UMaterialInterface* InValidMaterial,
	UMaterialInterface* InInvalidMaterial,
	UStaticMesh* InRangeRingMesh,
	UMaterialInterface* InRangeRingMaterial,
	float InRangeRingRadiusCm)
{
	ValidMaterial = InValidMaterial;
	InvalidMaterial = InInvalidMaterial;
	bHasAppliedMaterial = false;
	bHasAppliedTransform = false;

	CurrentFootprintExtent = IFStructureBounds::GetFootprintExtent(InStructureData);

	if (IsValid(PrimaryPreviewMesh))
	{
		if (!IsValid(DefaultCubeMesh))
		{
			if (IsValid(InFallbackCubeMesh))
			{
				DefaultCubeMesh = InFallbackCubeMesh;
			}
			else if (IsValid(PrimaryPreviewMesh->GetStaticMesh()))
			{
				DefaultCubeMesh = PrimaryPreviewMesh->GetStaticMesh();
			}
		}

		FTransform MeshRelativeTransform = FTransform::Identity;
		UStaticMesh* const CustomPreviewMesh = IFStructureBounds::GetPrimaryMesh(InStructureData, &MeshRelativeTransform);

		if (IsValid(CustomPreviewMesh))
		{
			PrimaryPreviewMesh->SetStaticMesh(CustomPreviewMesh);
			PrimaryPreviewMesh->SetRelativeTransform(MeshRelativeTransform);
		}
		else
		{
			if (IsValid(DefaultCubeMesh))
			{
				PrimaryPreviewMesh->SetStaticMesh(DefaultCubeMesh);
			}

			// Assumes a 100 cm unit fallback cube mesh scaled to match 2 * FootprintExtent.
			const FVector MeshScale(
				FMath::Max(0.1f, (CurrentFootprintExtent.X * 2.f) / 100.f),
				FMath::Max(0.1f, (CurrentFootprintExtent.Y * 2.f) / 100.f),
				FMath::Max(0.1f, (CurrentFootprintExtent.Z * 2.f) / 100.f));
			PrimaryPreviewMesh->SetRelativeTransform(
				FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, CurrentFootprintExtent.Z), MeshScale));
		}

		PrimaryPreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PrimaryPreviewMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		PrimaryPreviewMesh->SetCanEverAffectNavigation(false);
		PrimaryPreviewMesh->SetVisibility(true);
	}

	RangeRingRadiusCm = InRangeRingRadiusCm;
	if (IsValid(RangeRingPreviewMesh))
	{
		if (RangeRingRadiusCm > 0.f && IsValid(InRangeRingMesh) && IsValid(InRangeRingMaterial))
		{
			RangeRingPreviewMesh->SetStaticMesh(InRangeRingMesh);
			const float HalfWidthCm = FMath::Clamp(RangeRingRadiusCm * 0.015f, 8.f, 22.f);
			const float DiameterCm = RangeRingRadiusCm * 2.f + HalfWidthCm * 4.f;
			RangeRingPreviewMesh->SetRelativeScale3D(FVector(DiameterCm / 100.f, DiameterCm / 100.f, 1.f));
			if (!IsValid(RangeRingMID) || LastRangeRingSourceMat.Get() != InRangeRingMaterial)
			{
				RangeRingMID = UMaterialInstanceDynamic::Create(InRangeRingMaterial, this);
				LastRangeRingSourceMat = InRangeRingMaterial;
			}
			if (IsValid(RangeRingMID))
			{
				RangeRingMID->SetScalarParameterValue(TEXT("RangeCm"), RangeRingRadiusCm);
				RangeRingMID->SetScalarParameterValue(TEXT("RingHalfWidthCm"), HalfWidthCm);
				RangeRingPreviewMesh->SetMaterial(0, RangeRingMID);
			}
			else
			{
				RangeRingPreviewMesh->SetMaterial(0, InRangeRingMaterial);
			}
			RangeRingPreviewMesh->SetVisibility(true);
		}
		else
		{
			RangeRingPreviewMesh->SetVisibility(false);
		}
	}

	bPreviewActive = true;
	SetActorHiddenInGame(false);
	SetActorTickEnabled(true);
}

void AIFPlacementGhost::EndPreview()
{
	bPreviewActive = false;
	bHasAppliedTransform = false;
	bHasAppliedMaterial = false;
	SetActorTickEnabled(false);
	SetActorHiddenInGame(true);

	if (IsValid(PrimaryPreviewMesh))
	{
		PrimaryPreviewMesh->SetVisibility(false);
	}
	if (IsValid(RangeRingPreviewMesh))
	{
		RangeRingPreviewMesh->SetVisibility(false);
	}
}

void AIFPlacementGhost::SetPreviewMeshVisible(bool bVisible)
{
	if (IsValid(PrimaryPreviewMesh))
	{
		PrimaryPreviewMesh->SetVisibility(bVisible);
	}
	if (IsValid(RangeRingPreviewMesh))
	{
		RangeRingPreviewMesh->SetVisibility(bVisible && RangeRingRadiusCm > 0.f);
	}
}

void AIFPlacementGhost::UpdatePreviewTransformAndValidity(const FVector& WorldLocation, float YawDegrees, bool bIsValidPlacement)
{
	SetPreviewMeshVisible(true);

	if (!bHasAppliedTransform
		|| !LastAppliedLocation.Equals(WorldLocation, 0.01f)
		|| !FMath::IsNearlyEqual(LastAppliedYaw, YawDegrees, 0.01f))
	{
		bHasAppliedTransform = true;
		LastAppliedLocation = WorldLocation;
		LastAppliedYaw = YawDegrees;
		SetActorLocationAndRotation(WorldLocation, FRotator(0.f, YawDegrees, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (!bHasAppliedMaterial || bLastValidityState != bIsValidPlacement)
	{
		bHasAppliedMaterial = true;
		bLastValidityState = bIsValidPlacement;

		UMaterialInterface* const Mat = bIsValidPlacement ? ValidMaterial.Get() : InvalidMaterial.Get();
		if (IsValid(Mat) && IsValid(PrimaryPreviewMesh))
		{
			const int32 NumMats = FMath::Max(1, PrimaryPreviewMesh->GetNumMaterials());
			for (int32 MatIdx = 0; MatIdx < NumMats; ++MatIdx)
			{
				PrimaryPreviewMesh->SetMaterial(MatIdx, Mat);
			}
		}
	}
}

void AIFPlacementGhost::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bPreviewActive)
	{
		SetActorTickEnabled(false);
		return;
	}

	if (UIFBuildingComponent* const Building = OwningBuildingComponent.Get())
	{
		Building->UpdatePlacementPreview();
	}
	else
	{
		EndPreview();
	}
}
