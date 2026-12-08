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
	constexpr TCHAR DefaultSuppliesPadMeshPath[] = TEXT("/Game/IronField/Economy/Meshes/SM_IF_SuppliesPad.SM_IF_SuppliesPad");
	constexpr TCHAR DefaultPowerPadMeshPath[] = TEXT("/Game/IronField/Economy/Meshes/SM_IF_PowerPad.SM_IF_PowerPad");
	constexpr TCHAR DefaultPadGlowMatPath[] = TEXT("/Game/IronField/Economy/Materials/M_IF_PadGlow.M_IF_PadGlow");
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

	SuppliesPadMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(DefaultSuppliesPadMeshPath));
	PowerPadMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(DefaultPowerPadMeshPath));
	PadGlowMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(DefaultPadGlowMatPath));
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

	UMaterialInterface* BaseGlowMat = nullptr;
	if (!PadGlowMaterial.IsNull())
	{
		BaseGlowMat = PadGlowMaterial.LoadSynchronous();
	}
	if (!IsValid(BaseGlowMat))
	{
		BaseGlowMat = PadVisualMesh->GetMaterial(GlowSlotIndex);
	}

	if (IsValid(BaseGlowMat))
	{
		if (!IsValid(PadGlowMID) || PadGlowMID->Parent != BaseGlowMat)
		{
			PadGlowMID = UMaterialInstanceDynamic::Create(BaseGlowMat, this);
		}
		if (IsValid(PadGlowMID))
		{
			PadVisualMesh->SetMaterial(GlowSlotIndex, PadGlowMID);
			RefreshHighlightVisual();
		}
	}
}

void AIFEconomyBonusZone::RefreshHighlightVisual()
{
	if (!IsValid(PadGlowMID))
	{
		return;
	}

	const FLinearColor ActiveColor = (ResourceType == EIFResourceType::Power)
		? PowerPadColor
		: SuppliesPadColor;

	float IntensityScale = 1.0f;
	if (HighlightState == EIFBonusPadHighlightState::Highlighted)
	{
		IntensityScale = 2.4f;
	}
	else if (HighlightState == EIFBonusPadHighlightState::Dimmed)
	{
		IntensityScale = 0.22f;
	}

	PadGlowMID->SetVectorParameterValue(TEXT("PadColor"), ActiveColor);
	PadGlowMID->SetVectorParameterValue(TEXT("GlowColor"), ActiveColor);
	PadGlowMID->SetScalarParameterValue(TEXT("EmissiveIntensity"), PadEmissiveIntensity * IntensityScale);
}
