#include "Economy/IFEconomyBonusZone.h"

#include "Castle/IFStructure.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Economy/IFEconomyStructure.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const FName PadGlowSlotName(TEXT("PadGlow"));
}

AIFEconomyBonusZone::AIFEconomyBonusZone()
{
	PrimaryActorTick.bCanEverTick = false;

	ZoneBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("ZoneBounds"));
	ZoneBounds->InitBoxExtent(FVector(260.f, 260.f, 180.f));
	ZoneBounds->SetCollisionObjectType(ECC_WorldDynamic);
	ZoneBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ZoneBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	ZoneBounds->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ZoneBounds->SetGenerateOverlapEvents(false);
	ZoneBounds->SetCanEverAffectNavigation(false);
	ZoneBounds->bDynamicObstacle = false;
	SetRootComponent(ZoneBounds);

	PadVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadVisualMesh"));
	PadVisualMesh->SetupAttachment(ZoneBounds);
	PadVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PadVisualMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	PadVisualMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	PadVisualMesh->SetGenerateOverlapEvents(false);
	PadVisualMesh->SetCanEverAffectNavigation(false);
	PadVisualMesh->SetCastShadow(false);
	PadVisualMesh->bReceivesDecals = false;
}

void AIFEconomyBonusZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPadVisuals();
}

void AIFEconomyBonusZone::BeginPlay()
{
	Super::BeginPlay();
	ApplyPadVisuals();
}

void AIFEconomyBonusZone::SetResourceType(EIFResourceType InType)
{
	if (ResourceType != InType)
	{
		ResourceType = InType;
		ApplyPadVisuals();
	}
}

bool AIFEconomyBonusZone::ContainsPoint2D(const FVector& WorldLocation) const
{
	if (!IsValid(ZoneBounds))
	{
		return false;
	}

	const FVector LocalPoint = ZoneBounds->GetComponentTransform().InverseTransformPosition(WorldLocation);
	const FVector Extent = ZoneBounds->GetUnscaledBoxExtent();
	return FMath::Abs(LocalPoint.X) <= Extent.X && FMath::Abs(LocalPoint.Y) <= Extent.Y;
}

bool AIFEconomyBonusZone::IsOccupiedByEconomyStructure(const UWorld* World, const AIFStructure* IgnoredStructure) const
{
	if (!IsValid(World))
	{
		return false;
	}

	for (TActorIterator<AIFEconomyStructure> It(World); It; ++It)
	{
		const AIFEconomyStructure* const EconStruct = *It;
		if (!IsValid(EconStruct) || EconStruct == IgnoredStructure || !EconStruct->IsStructureAlive())
		{
			continue;
		}
		if (ContainsPoint2D(EconStruct->GetActorLocation()))
		{
			return true;
		}
	}

	return false;
}

void AIFEconomyBonusZone::SetPlacementHighlightState(EIFBonusPadHighlightState NewState)
{
	if (HighlightState != NewState)
	{
		HighlightState = NewState;
		RefreshHighlightVisual();
	}
}

void AIFEconomyBonusZone::ApplyPadVisuals()
{
	if (!IsValid(PadVisualMesh))
	{
		return;
	}

	const TSoftObjectPtr<UStaticMesh>& DesiredMeshRef = (ResourceType == EIFResourceType::Power)
		? PowerPadMesh
		: SuppliesPadMesh;

	if (!DesiredMeshRef.IsNull())
	{
		if (UStaticMesh* const LoadedMesh = DesiredMeshRef.LoadSynchronous(); IsValid(LoadedMesh))
		{
			if (PadVisualMesh->GetStaticMesh() != LoadedMesh)
			{
				PadVisualMesh->SetStaticMesh(LoadedMesh);
				PadGlowMID = nullptr;
			}
		}
	}

	int32 GlowSlotIndex = PadVisualMesh->GetMaterialIndex(PadGlowSlotName);
	if (GlowSlotIndex == INDEX_NONE)
	{
		const int32 MatCount = PadVisualMesh->GetNumMaterials();
		GlowSlotIndex = (MatCount > 0) ? (MatCount - 1) : 0;
	}

	const TSoftObjectPtr<UMaterialInterface>& SavedMatRef = (ResourceType == EIFResourceType::Power)
		? PowerPadGlowMaterial
		: SuppliesPadGlowMaterial;
	if (!SavedMatRef.IsNull())
	{
		if (UMaterialInterface* const SavedMat = SavedMatRef.LoadSynchronous(); IsValid(SavedMat))
		{
			PadGlowMID = nullptr;
			PadVisualMesh->SetMaterial(GlowSlotIndex, SavedMat);
			RefreshHighlightVisual();
		}
	}
}

void AIFEconomyBonusZone::RefreshHighlightVisual()
{
	const TSoftObjectPtr<UMaterialInterface>& SavedMatRef = (ResourceType == EIFResourceType::Power)
		? PowerPadGlowMaterial
		: SuppliesPadGlowMaterial;
	if (SavedMatRef.IsNull() || !IsValid(PadVisualMesh))
	{
		return;
	}

	int32 GlowSlotIndex = PadVisualMesh->GetMaterialIndex(PadGlowSlotName);
	if (GlowSlotIndex == INDEX_NONE)
	{
		const int32 MatCount = PadVisualMesh->GetNumMaterials();
		GlowSlotIndex = (MatCount > 0) ? (MatCount - 1) : 0;
	}

	UMaterialInterface* const SavedMat = SavedMatRef.Get();
	if (!IsValid(SavedMat))
	{
		return;
	}

	if (HighlightState == EIFBonusPadHighlightState::Normal)
	{
		PadGlowMID = nullptr;
		PadVisualMesh->SetMaterial(GlowSlotIndex, SavedMat);
		return;
	}

	if (!IsValid(PadGlowMID) || PadGlowMID->Parent != SavedMat)
	{
		PadGlowMID = UMaterialInstanceDynamic::Create(SavedMat, this);
	}
	if (IsValid(PadGlowMID))
	{
		const float IntensityScale = (HighlightState == EIFBonusPadHighlightState::Highlighted) ? 2.4f : 0.22f;
		PadGlowMID->SetScalarParameterValue(TEXT("EmissiveIntensity"), PadEmissiveIntensity * IntensityScale);
		PadVisualMesh->SetMaterial(GlowSlotIndex, PadGlowMID);
	}
}
