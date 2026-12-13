#include "Economy/IFEconomyBonusZone.h"

#include "AI/IFCombatantRegistrySubsystem.h"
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
	PadVisualMesh->bReceivesDecals = true;
}

void AIFEconomyBonusZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPadVisuals();
}

void AIFEconomyBonusZone::BeginPlay()
{
	Super::BeginPlay();
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterBonusZone(this);
		}
	}
	ApplyPadVisuals();
}

void AIFEconomyBonusZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterBonusZone(this);
		}
	}
	Super::EndPlay(EndPlayReason);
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

	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
	{
		TArray<AIFStructure*> Structures;
		Registry->GetAllStructures(Structures);
		for (const AIFStructure* const Struct : Structures)
		{
			const AIFEconomyStructure* const EconStruct = Cast<AIFEconomyStructure>(Struct);
			if (!IsValid(EconStruct) || EconStruct == IgnoredStructure)
			{
				continue;
			}
			if (ContainsPoint2D(EconStruct->GetActorLocation()))
			{
				return true;
			}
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

	UStaticMesh* const DesiredMesh = (ResourceType == EIFResourceType::Power)
		? PowerPadMeshHard
		: SuppliesPadMeshHard;

	if (IsValid(DesiredMesh))
	{
		if (PadVisualMesh->GetStaticMesh() != DesiredMesh)
		{
			PadVisualMesh->SetStaticMesh(DesiredMesh);
			PadGlowMID = nullptr;
		}
	}

	int32 GlowSlotIndex = PadVisualMesh->GetMaterialIndex(PadGlowSlotName);
	if (GlowSlotIndex == INDEX_NONE)
	{
		const int32 MatCount = PadVisualMesh->GetNumMaterials();
		GlowSlotIndex = (MatCount > 0) ? (MatCount - 1) : 0;
	}

	UMaterialInterface* const SavedMat = (ResourceType == EIFResourceType::Power)
		? PowerPadGlowMaterialHard
		: SuppliesPadGlowMaterialHard;
	if (IsValid(SavedMat))
	{
		PadGlowMID = nullptr;
		PadVisualMesh->SetMaterial(GlowSlotIndex, SavedMat);
		RefreshHighlightVisual();
	}
}

void AIFEconomyBonusZone::RefreshHighlightVisual()
{
	UMaterialInterface* const SavedMat = (ResourceType == EIFResourceType::Power)
		? PowerPadGlowMaterialHard
		: SuppliesPadGlowMaterialHard;
	if (!IsValid(SavedMat) || !IsValid(PadVisualMesh))
	{
		return;
	}

	int32 GlowSlotIndex = PadVisualMesh->GetMaterialIndex(PadGlowSlotName);
	if (GlowSlotIndex == INDEX_NONE)
	{
		const int32 MatCount = PadVisualMesh->GetNumMaterials();
		GlowSlotIndex = (MatCount > 0) ? (MatCount - 1) : 0;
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
		const bool bHighlighted = (HighlightState == EIFBonusPadHighlightState::Highlighted);
		const float IntensityScale = bHighlighted ? 5.0f : 0.12f;
		const float PulseAmount = bHighlighted ? 0.45f : 0.0f;
		PadGlowMID->SetScalarParameterValue(TEXT("EmissiveIntensity"), PadEmissiveIntensity * IntensityScale);
		PadGlowMID->SetScalarParameterValue(TEXT("PulseAmount"), PulseAmount);
		PadVisualMesh->SetMaterial(GlowSlotIndex, PadGlowMID);
	}
}
