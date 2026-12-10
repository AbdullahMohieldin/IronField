#include "Castle/IFStructure.h"

AIFStructure::FOnAnyStructureDamaged AIFStructure::OnAnyStructureDamaged;

#include "AI/IFCombatantRegistrySubsystem.h"

#include "AI/NavigationSystemBase.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Sight.h"
#include "PhysicsEngine/BodySetup.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"
#include "UI/IFVitalBarsWidget.h"

#if WITH_EDITOR
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Misc/DataValidation.h"
#endif

namespace
{
	const FName TagStructureGateDoorway(TEXT("GateDoorway"));

	EIFCollisionRole ResolveBoxRole(const UBoxComponent* Box)
	{
		if (IsValid(Box) && Box->ComponentHasTag(TagStructureGateDoorway))
		{
			return EIFCollisionRole::GateDoorway;
		}
		return EIFCollisionRole::SolidUnwalkable;
	}
}

AIFStructure::AIFStructure()
{
	PrimaryActorTick.bCanEverTick = false;

	StructureRoot = CreateDefaultSubobject<USceneComponent>(TEXT("StructureRoot"));
	SetRootComponent(StructureRoot);

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(StructureRoot);

	StructureMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StructureMesh"));
	StructureMesh->SetupAttachment(VisualRoot);
	StructureMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	StructureMesh->SetCanEverAffectNavigation(false);
	StructureMesh->SetGenerateOverlapEvents(false);
	StructureMesh->bReceivesDecals = false;

	HealthComponent = CreateDefaultSubobject<UIFHealthComponent>(TEXT("Health"));

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(StructureRoot);
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetDrawSize(FVector2D(76.f, 7.f));
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, 340.f));
	OverheadWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OverheadWidgetComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	OverheadWidgetComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);
	OverheadWidgetComponent->SetTickMode(ETickMode::Automatic);
	OverheadWidgetComponent->SetComponentTickEnabled(false);

	PerceptionStimuliSource = CreateDefaultSubobject<UAIPerceptionStimuliSourceComponent>(TEXT("PerceptionStimuliSource"));
	PerceptionStimuliSource->bAutoRegister = true;
	PerceptionStimuliSource->RegisterForSense(UAISense_Sight::StaticClass());

	SelectionRingComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(StructureRoot);
	SelectionRingComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SelectionRingComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	SelectionRingComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	SelectionRingComponent->SetGenerateOverlapEvents(false);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetCastShadow(false);
	SelectionRingComponent->bReceivesDecals = false;
	SelectionRingComponent->SetVisibility(false);

	// TeamA: Weathered bright steel-white armor, aged gilded bronze trim, cyan emissive glow.
	TeamAPalette.ArmorBaseColor = FLinearColor(0.36f, 0.40f, 0.46f, 1.0f);
	TeamAPalette.ArmorGroundTint = FLinearColor(0.11f, 0.12f, 0.14f, 1.0f);
	TeamAPalette.ArmorMetallic = 0.44f;
	TeamAPalette.ArmorRoughnessMin = 0.36f;
	TeamAPalette.ArmorRoughnessMax = 0.58f;
	TeamAPalette.PlinthBaseColor = FLinearColor(0.10f, 0.11f, 0.125f, 1.0f);
	TeamAPalette.PlinthGroundTint = FLinearColor(0.055f, 0.06f, 0.065f, 1.0f);
	TeamAPalette.TrimBaseColor = FLinearColor(0.36f, 0.24f, 0.095f, 1.0f);
	TeamAPalette.TrimGroundTint = FLinearColor(0.15f, 0.10f, 0.05f, 1.0f);
	TeamAPalette.TrimMetallic = 0.88f;
	TeamAPalette.GlowColor = FLinearColor(0.04f, 0.55f, 1.0f, 1.0f);
	TeamAPalette.GlowEmissiveIntensity = 2.6f;

	// TeamB: Dark iron-slate gunmetal armor (readable silhouette & bevels), burnished copper trim, scarlet emissive glow.
	TeamBPalette.ArmorBaseColor = FLinearColor(0.17f, 0.185f, 0.21f, 1.0f);
	TeamBPalette.ArmorGroundTint = FLinearColor(0.07f, 0.075f, 0.085f, 1.0f);
	TeamBPalette.ArmorMetallic = 0.52f;
	TeamBPalette.ArmorRoughnessMin = 0.34f;
	TeamBPalette.ArmorRoughnessMax = 0.52f;
	TeamBPalette.PlinthBaseColor = FLinearColor(0.09f, 0.09f, 0.10f, 1.0f);
	TeamBPalette.PlinthGroundTint = FLinearColor(0.045f, 0.045f, 0.05f, 1.0f);
	TeamBPalette.TrimBaseColor = FLinearColor(0.40f, 0.19f, 0.095f, 1.0f);
	TeamBPalette.TrimGroundTint = FLinearColor(0.16f, 0.075f, 0.04f, 1.0f);
	TeamBPalette.TrimMetallic = 0.88f;
	TeamBPalette.GlowColor = FLinearColor(0.95f, 0.12f, 0.07f, 1.0f);
	TeamBPalette.GlowEmissiveIntensity = 2.2f;

	// Neutral: Weathered neutral slate gray armor, dark iron trim, muted amber glow.
	NeutralPalette.ArmorBaseColor = FLinearColor(0.18f, 0.195f, 0.21f, 1.0f);
	NeutralPalette.ArmorGroundTint = FLinearColor(0.075f, 0.08f, 0.08f, 1.0f);
	NeutralPalette.ArmorMetallic = 0.38f;
	NeutralPalette.ArmorRoughnessMin = 0.40f;
	NeutralPalette.ArmorRoughnessMax = 0.64f;
	NeutralPalette.PlinthBaseColor = FLinearColor(0.09f, 0.09f, 0.095f, 1.0f);
	NeutralPalette.PlinthGroundTint = FLinearColor(0.05f, 0.05f, 0.05f, 1.0f);
	NeutralPalette.TrimBaseColor = FLinearColor(0.18f, 0.17f, 0.16f, 1.0f);
	NeutralPalette.TrimGroundTint = FLinearColor(0.08f, 0.075f, 0.07f, 1.0f);
	NeutralPalette.TrimMetallic = 0.80f;
	NeutralPalette.GlowColor = FLinearColor(0.85f, 0.60f, 0.20f, 1.0f);
	NeutralPalette.GlowEmissiveIntensity = 1.6f;
}

void AIFStructure::InitializeStructure(
	UIFStructureDataAsset* InStructureData,
	FGenericTeamId InTeamID,
	AIFTerritory* InOwningTerritory,
	bool)
{
	if (IsValid(InStructureData))
	{
		StructureData = InStructureData;
	}

	TeamID = InTeamID;
	OwningTerritory = InOwningTerritory;
	bInitializedFromSpawn = true;
	StructureState = EIFStructureState::Active;

	if (IsValid(HealthComponent) && IsValid(StructureData))
	{
		HealthComponent->InitializeHealth(StructureData->MaxHealth);
	}
}

void AIFStructure::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	ApplyTeamMaterialPalette();
}

void AIFStructure::BeginPlay()
{
	Super::BeginPlay();

	ApplyTeamMaterialPalette();
	ApplyFootprintConfiguration();
	EnforceCameraIgnoreOnVisuals();
	RebuildWorldBoundsCache();

	if (IsValid(HealthComponent))
	{
		if (!bInitializedFromSpawn && IsValid(StructureData))
		{
			HealthComponent->InitializeHealth(StructureData->MaxHealth);
		}
		HealthComponent->OnHealthChanged.AddUniqueDynamic(this, &AIFStructure::HandleHealthChanged);
		HealthComponent->OnDeath.AddUniqueDynamic(this, &AIFStructure::HandleHealthDepleted);
	}

	// Order-independent registration for level-placed structures.
	if (!OwningTerritory.IsValid())
	{
		if (const UWorld* const World = GetWorld())
		{
			if (const AIFGameState* const GS = World->GetGameState<AIFGameState>())
			{
				if (AIFTerritory* const EnclosingTerritory = GS->FindTerritoryAtLocation(GetActorLocation()))
				{
					OwningTerritory = EnclosingTerritory;
				}
			}
		}
	}

	if (AIFTerritory* const Territory = OwningTerritory.Get())
	{
		Territory->RegisterStructure(this);
	}

	RequestStructureAssets();
	RefreshOverheadWidget();

	if (IsStructureActive())
	{
		OnStructureActivated();
	}

	if (IsStructureAlive())
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->RegisterStructure(this);
			}
		}
	}
}

void AIFStructure::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelRepair();
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HostCollapseTimerHandle);
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterStructure(this);
		}
	}

	if (AIFStructure* const Host = HostStructure.Get(); IsValid(Host))
	{
		Host->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}
	HostStructure.Reset();

	if (StructureAssetsLoadHandle.IsValid())
	{
		StructureAssetsLoadHandle->CancelHandle();
		StructureAssetsLoadHandle.Reset();
	}

	if (IsValid(HealthComponent))
	{
		HealthComponent->OnHealthChanged.RemoveDynamic(this, &AIFStructure::HandleHealthChanged);
		HealthComponent->OnDeath.RemoveDynamic(this, &AIFStructure::HandleHealthDepleted);
	}

	if (IsValid(OverheadWidgetComponent))
	{
		OverheadWidgetComponent->SetComponentTickEnabled(false);
		if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			OverheadWidget->UnbindVitalComponents();
		}
	}

	if (AIFTerritory* const Territory = OwningTerritory.Get())
	{
		Territory->UnregisterStructure(this);
	}

	Super::EndPlay(EndPlayReason);
}

EIFStructureType AIFStructure::GetStructureType() const
{
	return IsValid(StructureData) ? StructureData->StructureType : GetDefaultStructureType();
}

EIFProductionCapability AIFStructure::GetProductionCapability() const
{
	switch (GetStructureType())
	{
	case EIFStructureType::Barracks: return EIFProductionCapability::Military;
	default:                         return EIFProductionCapability::None;
	}
}

void AIFStructure::SetOwningTerritory(AIFTerritory* InTerritory)
{
	OwningTerritory = InTerritory;
}

FVector AIFStructure::GetFootprintExtent() const
{
	return IFStructureBounds::GetBlueprintLayoutForClass(GetClass()).FootprintExtent;
}

FVector AIFStructure::GetClosestSurfacePoint2D(const FVector& FromLocation) const
{
	FVector Point = GetClosestSurfacePoint(FromLocation);
	Point.Z = GetActorLocation().Z;
	return Point;
}

FVector AIFStructure::GetClosestSurfacePoint(const FVector& FromLocation) const
{
	return IFStructureBounds::FindClosestSurfacePoint(FootprintCollisionBoxes, nullptr, GetActorLocation(), FromLocation);
}

FVector AIFStructure::GetSpreadCombatApproachPoint(const FVector& FromLocation, float CapsuleRadius, float LateralOffset) const
{
	return IFStructureBounds::ComputeSpreadCombatApproachPoint(
		FootprintCollisionBoxes,
		nullptr,
		GetActorLocation(),
		GetFootprintExtent(),
		FromLocation,
		CapsuleRadius,
		LateralOffset);
}

float AIFStructure::GetHorizontalSurfaceDistance(const FVector& FromLocation) const
{
	const FVector ClosestPoint = GetClosestSurfacePoint2D(FromLocation);
	return FVector::Dist2D(FromLocation, ClosestPoint);
}

void AIFStructure::ComputeWorldCollisionBoxes(
	const UIFStructureDataAsset* Data,
	const FVector& Location,
	float YawDeg,
	TArray<FIFWorldCollisionBox>& OutBoxes)
{
	IFStructureBounds::ComputeWorldCollisionBoxes(Data, Location, YawDeg, OutBoxes);
}

void AIFStructure::ComputeWorldConnectors(
	const UIFStructureDataAsset* Data,
	const FVector& Location,
	float YawDeg,
	TArray<FIFWorldConnector>& OutWorldConnectors)
{
	IFStructureBounds::ComputeWorldConnectors(Data, Location, YawDeg, OutWorldConnectors);
}

void AIFStructure::GetWorldCollisionBoxes(TArray<FIFWorldCollisionBox>& OutBoxes) const
{
	if (!CachedWorldBoxes.IsEmpty())
	{
		OutBoxes = CachedWorldBoxes;
		return;
	}

	if (IsValid(StructureData))
	{
		IFStructureBounds::ComputeWorldCollisionBoxes(StructureData, GetActorLocation(), GetActorRotation().Yaw, OutBoxes);
		return;
	}

	const FVector Ext = GetFootprintExtent();
	const FVector Loc = GetActorLocation();
	OutBoxes.Reset();
	FIFWorldCollisionBox Box;
	Box.WorldCenter = Loc + FVector(0.f, 0.f, Ext.Z);
	Box.HalfExtent = Ext;
	Box.WorldRotation = FRotator(0.f, GetActorRotation().Yaw, 0.f);
	Box.WorldMinZ = Loc.Z;
	Box.WorldMaxZ = Loc.Z + Ext.Z * 2.f;
	Box.Role = EIFCollisionRole::SolidUnwalkable;
	OutBoxes.Add(Box);
}

void AIFStructure::GetWorldConnectors(TArray<FIFWorldConnector>& OutWorldConnectors) const
{
	if (!CachedWorldConnectors.IsEmpty())
	{
		OutWorldConnectors = CachedWorldConnectors;
		return;
	}

	IFStructureBounds::ComputeWorldConnectors(StructureData, GetActorLocation(), GetActorRotation().Yaw, OutWorldConnectors);
}

void AIFStructure::RebuildWorldBoundsCache()
{
	CachedWorldBoxes.Reset();
	CachedWorldConnectors.Reset();

	if (IsValid(StructureData))
	{
		IFStructureBounds::ComputeWorldCollisionBoxes(StructureData, GetActorLocation(), GetActorRotation().Yaw, CachedWorldBoxes);
		IFStructureBounds::ComputeWorldConnectors(StructureData, GetActorLocation(), GetActorRotation().Yaw, CachedWorldConnectors);
	}
}

void AIFStructure::CollapseStructure(AActor* KillerActor)
{
	if (!IsStructureAlive())
	{
		return;
	}

	LastDamageInstigator = KillerActor;
	HandleStructureDestroyedInternal(KillerActor);
}

void AIFStructure::SetHostStructure(AIFStructure* InHost)
{
	if (AIFStructure* const OldHost = HostStructure.Get(); IsValid(OldHost))
	{
		OldHost->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}

	if (IsValid(InHost) && InHost != this && InHost->IsStructureAlive())
	{
		HostStructure = InHost;
		InHost->OnStructureDestroyed.AddUniqueDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}
	else
	{
		HostStructure.Reset();
	}
}

void AIFStructure::HandleHostStructureDestroyed(AIFStructure*, AActor* KillerActor)
{
	if (!IsStructureAlive())
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		CollapseStructure(KillerActor);
		return;
	}

	if (World->GetTimerManager().IsTimerActive(HostCollapseTimerHandle))
	{
		return;
	}

	TWeakObjectPtr<AIFStructure> WeakThis(this);
	TWeakObjectPtr<AActor> WeakKiller(KillerActor);
	World->GetTimerManager().SetTimer(
		HostCollapseTimerHandle,
		FTimerDelegate::CreateLambda([WeakThis, WeakKiller]()
		{
			if (AIFStructure* const Self = WeakThis.Get(); IsValid(Self) && Self->IsStructureAlive())
			{
				Self->CollapseStructure(WeakKiller.Get());
			}
		}),
		0.05f,
		false);
}

void AIFStructure::SetHostileTargetHighlighted(bool bHighlighted)
{
	if (!IsStructureAlive())
	{
		bHighlighted = false;
	}

	if (bHostileRingHighlighted == bHighlighted)
	{
		return;
	}

	bHostileRingHighlighted = bHighlighted;
	RefreshSelectionRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::SetFriendlySelected(bool bSelected)
{
	if (!IsStructureAlive())
	{
		bSelected = false;
	}

	if (bFriendlySelected == bSelected)
	{
		return;
	}

	bFriendlySelected = bSelected;
	RefreshSelectionRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::RelocateStructure(const FVector& NewLocation, float NewYaw, AIFTerritory* NewTerritory)
{
	if (!IsStructureAlive())
	{
		return;
	}

	auto SetBoxesNavEnabled = [](const TArray<TObjectPtr<UBoxComponent>>& Boxes, UBoxComponent* FallbackBox, bool bEnableNav)
	{
		if (!Boxes.IsEmpty())
		{
			for (UBoxComponent* const Box : Boxes)
			{
				if (IsValid(Box))
				{
					Box->SetCanEverAffectNavigation(bEnableNav);
					FNavigationSystem::UpdateComponentData(*Box);
				}
			}
		}
		else if (IsValid(FallbackBox))
		{
			FallbackBox->SetCanEverAffectNavigation(bEnableNav);
			FNavigationSystem::UpdateComponentData(*FallbackBox);
		}
	};

	SetBoxesNavEnabled(FootprintCollisionBoxes, nullptr, false);

	SetActorLocationAndRotation(
		NewLocation,
		FRotator(0.f, NewYaw, 0.f),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);

	if (IsValid(NewTerritory) && NewTerritory != OwningTerritory.Get())
	{
		if (AIFTerritory* const OldTerritory = OwningTerritory.Get())
		{
			OldTerritory->UnregisterStructure(this);
		}
		NewTerritory->RegisterStructure(this);
	}

	RebuildWorldBoundsCache();
	SetBoxesNavEnabled(FootprintCollisionBoxes, nullptr, ShouldBlockNavigation());
	OnStructureRelocated();
}

void AIFStructure::DemolishStructure()
{
	if (!IsStructureAlive() || IsKeep())
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>())
		{
			const FIFResourceBundle Refund = EconomySubsystem->ComputeDemolishRefund(GetStructureType(), StructureData);
			if (!Refund.IsZero())
			{
				EconomySubsystem->AddBundle(TeamID.GetId(), Refund);
			}
		}
	}

	HandleStructureDestroyedInternal(nullptr);
}

float AIFStructure::GetRepairProgress() const
{
	if (!bIsRepairing || RepairDurationSeconds <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp(RepairElapsedSeconds / RepairDurationSeconds, 0.f, 1.f);
}

bool AIFStructure::HasStandingFriendlyKeep() const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	if (IsKeep() && IsStructureAlive())
	{
		return true;
	}
	const uint8 MyTeam = TeamID.GetId();
	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		const AIFStructure* const Struct = *It;
		if (IsValid(Struct)
			&& Struct->IsStructureAlive()
			&& Struct->IsKeep()
			&& Struct->GetGenericTeamId().GetId() == MyTeam)
		{
			return true;
		}
	}
	return false;
}

FIFResourceBundle AIFStructure::ComputeRepairCost() const
{
	FIFResourceBundle OutCost;
	if (!IsStructureAlive() || !IsValid(HealthComponent))
	{
		return OutCost;
	}
	const float MissingRatio = FMath::Clamp(1.f - HealthComponent->GetHealthPercent(), 0.f, 1.f);
	if (MissingRatio <= 0.005f)
	{
		return OutCost;
	}

	FIFResourceBundle BaseCost;
	if (const UWorld* const World = GetWorld())
	{
		if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			BaseCost = Economy->ResolveStructureCost(GetStructureType(), StructureData);
		}
	}
	if (BaseCost.IsZero() && IsKeep())
	{
		BaseCost.Supplies = 200;
		BaseCost.Power = 80;
	}

	const float Scale = 0.50f * MissingRatio;
	if (BaseCost.Supplies > 0)
	{
		OutCost.Supplies = FMath::Max(1, FMath::CeilToInt(static_cast<float>(BaseCost.Supplies) * Scale));
	}
	if (BaseCost.Power > 0)
	{
		OutCost.Power = FMath::CeilToInt(static_cast<float>(BaseCost.Power) * Scale);
	}
	return OutCost;
}

bool AIFStructure::CanStartRepair() const
{
	if (!IsStructureAlive() || bIsRepairing || !IsValid(HealthComponent))
	{
		return false;
	}
	if (HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - 1.f)
	{
		return false;
	}
	if (!HasStandingFriendlyKeep())
	{
		return false;
	}
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return false;
	}
	return Economy->CanAffordBundle(TeamID.GetId(), ComputeRepairCost());
}

bool AIFStructure::StartRepair()
{
	if (!CanStartRepair())
	{
		return false;
	}
	UWorld* const World = GetWorld();
	UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return false;
	}
	const FIFResourceBundle Cost = ComputeRepairCost();
	if (!Cost.IsZero() && !Economy->SpendBundle(TeamID.GetId(), Cost))
	{
		return false;
	}

	const float MissingHP = FMath::Max(0.f, HealthComponent->GetMaxHealth() - HealthComponent->GetCurrentHealth());
	const float Duration = FMath::Max(1.f, RepairDurationSeconds);
	RepairElapsedSeconds = 0.f;
	RepairHealRatePerSec = MissingHP / Duration;
	bIsRepairing = true;

	World->GetTimerManager().SetTimer(
		RepairTimerHandle,
		this,
		&AIFStructure::TickRepairStep,
		0.25f,
		true,
		0.25f);
	return true;
}

void AIFStructure::CancelRepair()
{
	bIsRepairing = false;
	RepairElapsedSeconds = 0.f;
	RepairHealRatePerSec = 0.f;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RepairTimerHandle);
	}
}

void AIFStructure::TickRepairStep()
{
	if (!bIsRepairing || !IsStructureAlive() || !IsValid(HealthComponent))
	{
		CancelRepair();
		return;
	}

	constexpr float StepSeconds = 0.25f;
	RepairElapsedSeconds += StepSeconds;
	HealthComponent->ApplyHealing(RepairHealRatePerSec * StepSeconds);

	if (HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - 0.5f
		|| RepairElapsedSeconds >= RepairDurationSeconds)
	{
		CancelRepair();
	}
}

float AIFStructure::TakeDamage(
	float DamageAmount,
	struct FDamageEvent const& DamageEvent,
	class AController* EventInstigator,
	AActor* DamageCauser)
{
	if (DamageAmount <= 0.f || !IsStructureAlive())
	{
		return 0.f;
	}

	if (IsValid(DamageCauser) && IFTeamUtils::AreFriendly(this, DamageCauser))
	{
		return 0.f;
	}
	if (IsValid(EventInstigator) && IFTeamUtils::AreFriendly(this, EventInstigator))
	{
		return 0.f;
	}

	if (!IsValid(HealthComponent))
	{
		return 0.f;
	}

	AActor* InstigatorActor = IsValid(EventInstigator) ? static_cast<AActor*>(EventInstigator->GetPawn()) : nullptr;
	if (!IsValid(InstigatorActor))
	{
		InstigatorActor = DamageCauser;
	}
	if (IsValid(InstigatorActor))
	{
		LastDamageInstigator = InstigatorActor;
	}

	Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	const float AppliedDamage = HealthComponent->ApplyDamage(DamageAmount, InstigatorActor);
	if (AppliedDamage > 0.f)
	{
		OnAnyStructureDamaged.Broadcast(this, InstigatorActor, AppliedDamage);
	}
	return AppliedDamage;
}

void AIFStructure::SetGenericTeamId(const FGenericTeamId& InTeamID)
{
	if (TeamID == InTeamID)
	{
		return;
	}

	const FGenericTeamId PreviousTeam = TeamID;
	TeamID = InTeamID;

	if (HasActorBegunPlay() && IsStructureAlive())
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->RegisterStructure(this);
			}
		}
	}

	bFriendlySelected = false;
	bHostileRingHighlighted = false;
	RefreshSelectionRingVisual();
	RefreshOverheadWidget();
	ApplyTeamMaterialPalette();
	OnTeamChanged(PreviousTeam, TeamID);
}

ETeamAttitude::Type AIFStructure::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(TeamID, IFTeamUtils::GetActorTeamId(&Other));
}

void AIFStructure::SetStructureState(EIFStructureState NewState)
{
	if (StructureState == NewState)
	{
		return;
	}

	StructureState = NewState;
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::SetStructureCollisionBlocking(bool bBlockPawnsAndNav)
{
	const bool bAlive = IsStructureAlive();
	const bool bShouldBlock = bBlockPawnsAndNav && bAlive;

	auto UpdateBox = [bShouldBlock](UBoxComponent* Box)
	{
		if (!IsValid(Box))
		{
			return;
		}
		const ECollisionResponse PawnResponse = bShouldBlock ? ECR_Block : ECR_Ignore;
		Box->SetCollisionResponseToChannel(ECC_Pawn, PawnResponse);
		Box->SetCollisionResponseToChannel(IFCollision::PawnTeamA, PawnResponse);
		Box->SetCollisionResponseToChannel(IFCollision::PawnTeamB, PawnResponse);
		Box->SetCanEverAffectNavigation(bShouldBlock);
		FNavigationSystem::UpdateComponentData(*Box);
	};

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		UpdateBox(Box);
	}
}

bool AIFStructure::IsFootprintColliderBox(const UBoxComponent* Box) const
{
	return IsValid(Box);
}

void AIFStructure::ApplyFootprintConfiguration()
{
	if (bFootprintConfigured)
	{
		return;
	}
	bFootprintConfigured = true;

	const FVector Extent = GetFootprintExtent();
	const bool bAlive = IsStructureAlive();
	const bool bBlockNav = ShouldBlockNavigation();

	FootprintCollisionBoxes.Reset();
	TInlineComponentArray<UBoxComponent*> AllBoxes;
	GetComponents(AllBoxes);
	for (UBoxComponent* const Box : AllBoxes)
	{
		if (IsFootprintColliderBox(Box))
		{
			FootprintCollisionBoxes.Add(Box);
		}
	}

	auto ConfigureBoxComponent = [bAlive, bBlockNav](UBoxComponent* Box, EIFCollisionRole)
	{
		if (!IsValid(Box))
		{
			return;
		}
		Box->SetCollisionObjectType(IFCollision::Damageable);
		Box->SetCollisionEnabled(bAlive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Box->SetGenerateOverlapEvents(false);

		Box->CanCharacterStepUpOn = ECB_No;
		const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Unwalkable, 0.f);
		Box->SetWalkableSlopeOverride(SlopeOverride);
		if (UBodySetup* const BodySetup = Box->GetBodySetup())
		{
			BodySetup->WalkableSlopeOverride = SlopeOverride;
		}
		// Dynamic obstacle exports a filled NavArea_Null prism, preventing hollow NavMesh islands inside structures.
		Box->bDynamicObstacle = true;
		Box->SetAreaClassOverride(bBlockNav ? UNavArea_Null::StaticClass() : UNavArea_Default::StaticClass());
		Box->SetCanEverAffectNavigation(bAlive);

		FNavigationSystem::UpdateComponentData(*Box);
	};

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		ConfigureBoxComponent(Box, ResolveBoxRole(Box));
	}

	if (IsValid(SelectionRingComponent))
	{
		const float OutlineWidth = (Extent.X + SelectionOutlineMarginCm) * 2.f;
		const float OutlineHeight = (Extent.Y + SelectionOutlineMarginCm) * 2.f;
		SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, 5.f));
		SelectionRingComponent->SetRelativeScale3D(FVector(FMath::Max(0.2f, OutlineWidth / 100.f), FMath::Max(0.2f, OutlineHeight / 100.f), 0.02f));

		if (IsValid(SelectionOutlineMID))
		{
			SelectionOutlineMID->SetScalarParameterValue(TEXT("OutlineWidth"), OutlineWidth);
			SelectionOutlineMID->SetScalarParameterValue(TEXT("OutlineHeight"), OutlineHeight);
		}
	}
}

void AIFStructure::RefreshOverheadWidget()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
	{
		OverheadWidget->BindToVitalComponents(HealthComponent, nullptr);

		FLinearColor BarColor = NeutralHealthBarColor;
		const uint8 RawTeamId = TeamID.GetId();
		if (RawTeamId == IFTeamIds::TeamA)
		{
			BarColor = TeamAHealthBarColor;
		}
		else if (RawTeamId == IFTeamIds::TeamB)
		{
			BarColor = TeamBHealthBarColor;
		}
		OverheadWidget->SetHealthBarColor(BarColor);
	}
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::UpdateOverheadWidgetVisibility()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	if (!IsStructureAlive())
	{
		OverheadWidgetComponent->SetVisibility(false);
		OverheadWidgetComponent->SetComponentTickEnabled(false);
		return;
	}

	const bool bDamaged = IsValid(HealthComponent)
		&& (HealthComponent->GetCurrentHealth() < HealthComponent->GetMaxHealth() - KINDA_SMALL_NUMBER);
	const bool bShouldShow = bDamaged || bFriendlySelected || bHostileRingHighlighted;

	// Toggle inner Slate visibility while keeping the Screen UWidgetComponent active so UE 5.8
	// never triggers RemoveWidgetFromScreen -> NativeDestruct on full-HP structures.
	OverheadWidgetComponent->SetVisibility(true);
	OverheadWidgetComponent->SetComponentTickEnabled(bShouldShow);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(bShouldShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void AIFStructure::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFStructure::RefreshSelectionRingVisual()
{
	if (!IsValid(SelectionRingComponent))
	{
		return;
	}

	if (!IsStructureAlive() || (!bHostileRingHighlighted && !bFriendlySelected))
	{
		SelectionRingComponent->SetVisibility(false);
		return;
	}

	if (UStaticMesh* const RingMesh = SelectionRingMesh.Get())
	{
		SelectionRingComponent->SetStaticMesh(RingMesh);
	}

	UMaterialInterface* SourceMat = nullptr;
	if (bHostileRingHighlighted)
	{
		SourceMat = HostileRingMaterial.Get();
	}
	else if (bFriendlySelected)
	{
		SourceMat = FriendlyRingMaterial.Get();
	}

	if (IsValid(SourceMat))
	{
		if (!IsValid(SelectionOutlineMID) || LastSelectionOutlineSourceMat.Get() != SourceMat)
		{
			SelectionOutlineMID = UMaterialInstanceDynamic::Create(SourceMat, this);
			LastSelectionOutlineSourceMat = SourceMat;
			if (IsValid(SelectionOutlineMID))
			{
				SelectionRingComponent->SetMaterial(0, SelectionOutlineMID);
			}
		}

		if (IsValid(SelectionOutlineMID))
		{
			const FVector Extent = GetFootprintExtent();
			const float OutlineWidth = (Extent.X + SelectionOutlineMarginCm) * 2.f;
			const float OutlineHeight = (Extent.Y + SelectionOutlineMarginCm) * 2.f;
			SelectionOutlineMID->SetScalarParameterValue(TEXT("OutlineWidth"), OutlineWidth);
			SelectionOutlineMID->SetScalarParameterValue(TEXT("OutlineHeight"), OutlineHeight);
		}
		else
		{
			SelectionRingComponent->SetMaterial(0, SourceMat);
		}
	}
	SelectionRingComponent->SetVisibility(true);
}

void AIFStructure::HandleHealthDepleted(AActor*)
{
	HandleStructureDestroyedInternal(LastDamageInstigator.Get());
}

void AIFStructure::HandleStructureDestroyedInternal(AActor* KillerActor)
{
	if (!IsStructureAlive())
	{
		return;
	}

	CancelRepair();
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HostCollapseTimerHandle);
	}
	if (AIFStructure* const Host = HostStructure.Get(); IsValid(Host))
	{
		Host->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}
	HostStructure.Reset();

	// Mark Destroyed and tear down collision/NavMesh BEFORE broadcasting so Keep collapse,
	// host collapse chains, and AI retargeting observe consistent dead state synchronously.
	SetStructureState(EIFStructureState::Destroyed);
	if (IsValid(HealthComponent) && !HealthComponent->IsDead())
	{
		HealthComponent->ApplyDamage(HealthComponent->GetCurrentHealth(), KillerActor);
	}

	OnStructureDeactivated();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterStructure(this);
		}
	}

	bHostileRingHighlighted = false;
	bFriendlySelected = false;
	RefreshSelectionRingVisual();

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->UnregisterFromPerceptionSystem();
	}

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (IsValid(Box))
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCanEverAffectNavigation(false);
			FNavigationSystem::UpdateComponentData(*Box);
		}
	}

	RefreshOverheadWidget();

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(false, true);
	}

	OnStructureDestroyedFeedback();
	OnStructureDestroyed.Broadcast(this, KillerActor);
	Destroy();
}

void AIFStructure::GatherStructureAssetPaths(TArray<FSoftObjectPath>& AssetPaths) const
{
	auto AddIfSet = [&AssetPaths](const auto& SoftRef)
	{
		if (!SoftRef.IsNull())
		{
			AssetPaths.AddUnique(SoftRef.ToSoftObjectPath());
		}
	};

	AddIfSet(SelectionRingMesh);
	AddIfSet(FriendlyRingMaterial);
	AddIfSet(HostileRingMaterial);
}

void AIFStructure::RequestStructureAssets()
{
	TArray<FSoftObjectPath> AssetPaths;
	GatherStructureAssetPaths(AssetPaths);

	if (AssetPaths.IsEmpty())
	{
		return;
	}

	StructureAssetsLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetPaths,
		FStreamableDelegate::CreateUObject(this, &AIFStructure::HandleStructureAssetsLoaded));
}

void AIFStructure::HandleStructureAssetsLoaded()
{
	StructureAssetsLoadHandle.Reset();
	RefreshSelectionRingVisual();
}

const FIFStructureMaterialPalette& AIFStructure::ResolveTeamMaterialPalette() const
{
	const uint8 RawTeamId = TeamID.GetId();
	if (RawTeamId == IFTeamIds::TeamA)
	{
		return TeamAPalette;
	}
	if (RawTeamId == IFTeamIds::TeamB)
	{
		return TeamBPalette;
	}
	return NeutralPalette;
}

void AIFStructure::ApplyTeamMaterialPalette()
{
	if (!IsValid(VisualRoot))
	{
		return;
	}

	const FIFStructureMaterialPalette& Palette = ResolveTeamMaterialPalette();

	static const FName ArmorSlotA(TEXT("MAT_Citadel_Armor"));
	static const FName ArmorSlotB(TEXT("MAT_SciFi_Armor_Primary"));
	static const FName PlinthSlotA(TEXT("MAT_Citadel_Plinth"));
	static const FName PlinthSlotB(TEXT("MAT_SciFi_Base_Composite"));
	static const FName TrimSlotA(TEXT("MAT_Citadel_BronzeTrim"));
	static const FName TrimSlotB(TEXT("MAT_SciFi_Trim_Steel"));
	static const FName GlowSlotA(TEXT("TeamGlow"));
	static const FName GlowSlotB(TEXT("MAT_SciFi_Emissive_Team"));

	static const FName ParamBaseColor(TEXT("BaseColor"));
	static const FName ParamGroundTint(TEXT("GroundTint"));
	static const FName ParamMetallic(TEXT("Metallic"));
	static const FName ParamRoughnessMin(TEXT("RoughnessMin"));
	static const FName ParamRoughnessMax(TEXT("RoughnessMax"));
	static const FName ParamTeamGlowColor(TEXT("TeamGlowColor"));
	static const FName ParamEmissiveIntensity(TEXT("EmissiveIntensity"));

	TeamMaterialMIDs.Reset();

	auto GetOrCreateSlotMID = [](UStaticMeshComponent* MeshComp, int32 SlotIdx) -> UMaterialInstanceDynamic*
	{
		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(MeshComp->GetMaterial(SlotIdx));
		if (!IsValid(MID))
		{
			MID = MeshComp->CreateAndSetMaterialInstanceDynamic(SlotIdx);
		}
		return MID;
	};

	TArray<USceneComponent*> VisualChildren;
	VisualRoot->GetChildrenComponents(true, VisualChildren);
	for (USceneComponent* const Child : VisualChildren)
	{
		UStaticMeshComponent* const MeshComp = Cast<UStaticMeshComponent>(Child);
		if (!IsValid(MeshComp) || MeshComp == SelectionRingComponent || !IsValid(MeshComp->GetStaticMesh()))
		{
			continue;
		}

		const TArray<FName> SlotNames = MeshComp->GetMaterialSlotNames();
		for (int32 SlotIdx = 0; SlotIdx < SlotNames.Num(); ++SlotIdx)
		{
			const FName SlotName = SlotNames[SlotIdx];
			if (SlotName == ArmorSlotA || SlotName == ArmorSlotB)
			{
				if (UMaterialInstanceDynamic* const MID = GetOrCreateSlotMID(MeshComp, SlotIdx))
				{
					MID->SetVectorParameterValue(ParamBaseColor, Palette.ArmorBaseColor);
					MID->SetVectorParameterValue(ParamGroundTint, Palette.ArmorGroundTint);
					MID->SetScalarParameterValue(ParamMetallic, Palette.ArmorMetallic);
					MID->SetScalarParameterValue(ParamRoughnessMin, Palette.ArmorRoughnessMin);
					MID->SetScalarParameterValue(ParamRoughnessMax, Palette.ArmorRoughnessMax);
					TeamMaterialMIDs.Add(MID);
				}
			}
			else if (SlotName == PlinthSlotA || SlotName == PlinthSlotB)
			{
				if (UMaterialInstanceDynamic* const MID = GetOrCreateSlotMID(MeshComp, SlotIdx))
				{
					MID->SetVectorParameterValue(ParamBaseColor, Palette.PlinthBaseColor);
					MID->SetVectorParameterValue(ParamGroundTint, Palette.PlinthGroundTint);
					TeamMaterialMIDs.Add(MID);
				}
			}
			else if (SlotName == TrimSlotA || SlotName == TrimSlotB)
			{
				if (UMaterialInstanceDynamic* const MID = GetOrCreateSlotMID(MeshComp, SlotIdx))
				{
					MID->SetVectorParameterValue(ParamBaseColor, Palette.TrimBaseColor);
					MID->SetVectorParameterValue(ParamGroundTint, Palette.TrimGroundTint);
					MID->SetScalarParameterValue(ParamMetallic, Palette.TrimMetallic);
					TeamMaterialMIDs.Add(MID);
				}
			}
			else if (SlotName == GlowSlotA || SlotName == GlowSlotB)
			{
				if (UMaterialInstanceDynamic* const MID = GetOrCreateSlotMID(MeshComp, SlotIdx))
				{
					MID->SetVectorParameterValue(ParamTeamGlowColor, Palette.GlowColor);
					MID->SetScalarParameterValue(ParamEmissiveIntensity, Palette.GlowEmissiveIntensity);
					TeamMaterialMIDs.Add(MID);
				}
			}
		}
	}
}

void AIFStructure::EnforceCameraIgnoreOnVisuals()
{
	TArray<UPrimitiveComponent*> Primitives;
	GetComponents<UPrimitiveComponent>(Primitives);
	for (UPrimitiveComponent* const Prim : Primitives)
	{
		if (!IsValid(Prim))
		{
			continue;
		}

		Prim->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

		const UBoxComponent* const AsBox = Cast<UBoxComponent>(Prim);
		if (!(IsValid(AsBox) && FootprintCollisionBoxes.Contains(AsBox))
			&& !IsProtectedQueryPrimitive(Prim))
		{
			Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Prim->SetCollisionResponseToAllChannels(ECR_Ignore);
			Prim->SetCanEverAffectNavigation(false);
			Prim->SetGenerateOverlapEvents(false);
		}
	}
}

#if WITH_EDITOR
EDataValidationResult AIFStructure::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	if (GetClass() == AIFStructure::StaticClass() || !IsValid(StructureData))
	{
		return Result;
	}

	const FIFStructureBlueprintLayout& Layout = IFStructureBounds::GetBlueprintLayoutForClass(GetClass());
	if (Layout.LocalCollisionBoxes.IsEmpty())
	{
		Context.AddWarning(FText::Format(
			NSLOCTEXT("IronFieldStructure", "MissingFootprintBoxes", "{0}: Structure Blueprint has no authored FootprintBox_* UBoxComponent."),
			FText::FromString(GetName())));
		Result = EDataValidationResult::Invalid;
	}
	if (!Layout.PrimaryMesh.IsValid())
	{
		Context.AddWarning(FText::Format(
			NSLOCTEXT("IronFieldStructure", "MissingStructureMesh", "{0}: Structure Blueprint has no StaticMesh assigned on StructureMesh."),
			FText::FromString(GetName())));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
