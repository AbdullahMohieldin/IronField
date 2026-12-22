#include "Castle/IFPlacementGhost.h"

#include "Castle/IFBuildingComponent.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/DecalComponent.h"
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
	PrimaryPreviewMesh->SetTranslucentSortPriority(10);
	PrimaryPreviewMesh->SetVisibility(false);

	RangeRingPreviewDecal = CreateDefaultSubobject<UDecalComponent>(TEXT("RangeRingPreviewDecal"));
	RangeRingPreviewDecal->SetupAttachment(GhostRoot);
	// Decals project along local +X; pitch -90 lays the projection vertical (220 cm depth centered on the origin reaches the ground).
	RangeRingPreviewDecal->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	RangeRingPreviewDecal->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	RangeRingPreviewDecal->DecalSize = FVector(220.f, 2000.f, 2000.f);
	RangeRingPreviewDecal->SetSortOrder(5);
	RangeRingPreviewDecal->SetCanEverAffectNavigation(false);
	RangeRingPreviewDecal->SetVisibility(false);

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

		constexpr float GhostGroundZBiasCm = 1.5f;
		FTransform MeshRelativeTransform = FTransform::Identity;
		UStaticMesh* const CustomPreviewMesh = IFStructureBounds::GetPrimaryMesh(InStructureData, &MeshRelativeTransform);

		if (IsValid(CustomPreviewMesh))
		{
			MeshRelativeTransform.AddToTranslation(FVector(0.f, 0.f, GhostGroundZBiasCm));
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
				FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, CurrentFootprintExtent.Z + GhostGroundZBiasCm), MeshScale));
		}

		PrimaryPreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PrimaryPreviewMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		PrimaryPreviewMesh->SetCanEverAffectNavigation(false);
		PrimaryPreviewMesh->SetVisibility(true);
	}

	RangeRingRadiusCm = InRangeRingRadiusCm;
	if (IsValid(RangeRingPreviewDecal))
	{
		if (RangeRingRadiusCm > 0.f && IsValid(InRangeRingMaterial))
		{
			// DecalSize is a half-extent (radius), not full diameter; rim sits at 0.985 of the decal (M_IF_FiringArc).
			const float HalfExtentCm = RangeRingRadiusCm / 0.985f;
			RangeRingPreviewDecal->DecalSize = FVector(220.f, HalfExtentCm, HalfExtentCm);
			RangeRingPreviewDecal->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
			if (!IsValid(RangeRingMID) || LastRangeRingSourceMat.Get() != InRangeRingMaterial)
			{
				RangeRingMID = UMaterialInstanceDynamic::Create(InRangeRingMaterial, this);
				LastRangeRingSourceMat = InRangeRingMaterial;
			}
			if (IsValid(RangeRingMID))
			{
				RangeRingMID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), 3.14159f);
				RangeRingMID->SetScalarParameterValue(TEXT("InnerRangeRatio"), 0.f);
				RangeRingPreviewDecal->SetDecalMaterial(RangeRingMID);
			}
			else
			{
				RangeRingPreviewDecal->SetDecalMaterial(InRangeRingMaterial);
			}
			RangeRingPreviewDecal->SetVisibility(true);
		}
		else
		{
			RangeRingPreviewDecal->SetVisibility(false);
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
	if (IsValid(RangeRingPreviewDecal))
	{
		RangeRingPreviewDecal->SetVisibility(false);
	}
}

void AIFPlacementGhost::SetPreviewMeshVisible(bool bVisible)
{
	if (IsValid(PrimaryPreviewMesh))
	{
		PrimaryPreviewMesh->SetVisibility(bVisible);
	}
	if (IsValid(RangeRingPreviewDecal))
	{
		RangeRingPreviewDecal->SetVisibility(bVisible && RangeRingRadiusCm > 0.f);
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
