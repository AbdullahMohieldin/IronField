#include "Castle/IFStructure.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/NavigationSystemBase.h"
#include "AIController.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GeometryCollection/GeometryCollectionActor.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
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
	const FName TagStructureWalkableDeck(TEXT("WalkableDeck"));
	const FName TagStructureWalkableRamp(TEXT("WalkableRamp"));
}

EIFCollisionRole AIFStructure::ResolveCollisionBoxRole(const UBoxComponent* Box)
{
	if (!IsValid(Box))
	{
		return EIFCollisionRole::SolidUnwalkable;
	}
	if (Box->ComponentHasTag(TagStructureGateDoorway))
	{
		return EIFCollisionRole::GateDoorway;
	}
	if (Box->ComponentHasTag(TagStructureWalkableDeck))
	{
		return EIFCollisionRole::WalkableDeck;
	}
	if (Box->ComponentHasTag(TagStructureWalkableRamp))
	{
		return EIFCollisionRole::WalkableRamp;
	}
	return EIFCollisionRole::SolidUnwalkable;
}

AIFStructure::AIFStructure()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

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
	// DrawSize and overhead height are authored per Blueprint (BP_Structure_* OverheadVitals).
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

	SelectionRingComponent = CreateDefaultSubobject<UDecalComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(StructureRoot);
	// Decals project along local +X; pitch -90 lays the projection vertical with the Y/Z extents flat on the ground.
	SelectionRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
	SelectionRingComponent->DecalSize = FVector(120.f, 200.f, 200.f);
	SelectionRingComponent->SetSortOrder(10);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetVisibility(false);
}

void AIFStructure::InitializeStructure(
	UIFStructureDataAsset* InStructureData,
	FGenericTeamId InTeamID,
	AIFTerritory* InOwningTerritory,
	bool bStartUnderConstruction)
{
	if (IsValid(InStructureData))
	{
		StructureData = InStructureData;
	}

	TeamID = InTeamID;
	OwningTerritory = InOwningTerritory;
	bInitializedFromSpawn = true;
	ConstructionDurationSeconds = IsValid(StructureData) ? FMath::Max(0.f, StructureData->BuildDurationSeconds) : 0.f;
	ConstructionElapsedSeconds = 0.f;
	StructureState = (bStartUnderConstruction && ConstructionDurationSeconds > KINDA_SMALL_NUMBER)
		? EIFStructureState::UnderConstruction
		: EIFStructureState::Active;

	if (IsValid(HealthComponent) && IsValid(StructureData))
	{
		HealthComponent->InitializeHealth(StructureData->MaxHealth);
		if (IsUnderConstruction())
		{
			HealthComponent->ApplyDamage(StructureData->MaxHealth * 0.75f, nullptr);
		}
	}
}

float AIFStructure::GetConstructionProgress() const
{
	if (!IsUnderConstruction() || ConstructionDurationSeconds <= KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}
	return FMath::Clamp(ConstructionElapsedSeconds / ConstructionDurationSeconds, 0.f, 1.f);
}

void AIFStructure::StartConstructionRamp()
{
	if (!IsUnderConstruction())
	{
		return;
	}
	if (IsValid(VisualRoot) && !bConstructionVisualCaptured)
	{
		ConstructionBaseVisualZ = VisualRoot->GetRelativeLocation().Z;
		bConstructionVisualCaptured = true;
	}
	ApplyConstructionVisualProgress(0.f);
	UpdateOverheadWidgetVisibility();
	SetActorTickEnabled(true);
}

void AIFStructure::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (IsUnderConstruction() && IsStructureAlive())
	{
		TickConstructionStep(DeltaSeconds);
	}
	else if (!WantsActorTick())
	{
		SetActorTickEnabled(false);
	}
}

void AIFStructure::TickConstructionStep(float DeltaSeconds)
{
	if (!IsUnderConstruction() || !IsStructureAlive() || !IsValid(HealthComponent))
	{
		if (!WantsActorTick())
		{
			SetActorTickEnabled(false);
		}
		return;
	}

	ConstructionElapsedSeconds += FMath::Max(0.f, DeltaSeconds);
	const float Progress = GetConstructionProgress();
	ApplyConstructionVisualProgress(Progress);

	const float MaxHealth = HealthComponent->GetMaxHealth();
	const float TargetHealth = MaxHealth * (0.25f + 0.75f * Progress);
	if (HealthComponent->GetCurrentHealth() < TargetHealth)
	{
		HealthComponent->ApplyHealing(TargetHealth - HealthComponent->GetCurrentHealth());
	}

	if (ConstructionElapsedSeconds >= ConstructionDurationSeconds)
	{
		CompleteConstruction();
	}
}

void AIFStructure::CompleteConstruction()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ConstructionTimerHandle);
	}
	ConstructionElapsedSeconds = ConstructionDurationSeconds;
	ApplyConstructionVisualProgress(1.f);
	if (IsValid(HealthComponent) && HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - KINDA_SMALL_NUMBER)
	{
		bReceivedCombatDamage = false;
	}
	SetStructureState(EIFStructureState::Active);
	if (!WantsActorTick())
	{
		SetActorTickEnabled(false);
	}
	UpdateOverheadWidgetVisibility();
	OnStructureActivated();
}

void AIFStructure::ApplyConstructionVisualProgress(float Progress)
{
	if (!IsValid(VisualRoot))
	{
		return;
	}
	if (!bConstructionVisualCaptured)
	{
		ConstructionBaseVisualZ = VisualRoot->GetRelativeLocation().Z;
		bConstructionVisualCaptured = true;
	}
	const float TotalHeightCm = FMath::Max(50.f, GetFootprintExtent().Z * 2.f);
	const float SinkCm = TotalHeightCm * 0.8f * (1.f - FMath::Clamp(Progress, 0.f, 1.f));
	FVector VisualLocation = VisualRoot->GetRelativeLocation();
	VisualLocation.Z = ConstructionBaseVisualZ - SinkCm;
	VisualRoot->SetRelativeLocation(VisualLocation);
}

void AIFStructure::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	ApplyTeamMaterialPalette();
}

void AIFStructure::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(StructureMesh) && !IsValid(IntactMeshCached))
	{
		IntactMeshCached = StructureMesh->GetStaticMesh();
	}

	ApplyTeamMaterialPalette();
	ApplyFootprintConfiguration();
	EnforceCameraIgnoreOnVisuals();
	RebuildWorldBoundsCache();

	// Ground selection/range decals must never bleed onto building visuals (BP-added meshes included).
	{
		TArray<UMeshComponent*> MeshComponents;
		GetComponents<UMeshComponent>(MeshComponents);
		for (UMeshComponent* const MeshComponent : MeshComponents)
		{
			if (IsValid(MeshComponent))
			{
				MeshComponent->SetReceivesDecals(false);
			}
		}
	}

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

	if (IsUnderConstruction())
	{
		StartConstructionRamp();
	}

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
		World->GetTimerManager().ClearTimer(ConstructionTimerHandle);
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
	// BaseCost comes solely from DA_Structure_*.BuildCost via ResolveStructureCost (single source of truth).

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
	const bool bCanRepairBreached = bIsBreachedRubble && bAllowBreachedRepair;
	if ((!IsStructureAlive() && !bCanRepairBreached) || IsUnderConstruction() || bIsRepairing || !IsValid(HealthComponent))
	{
		return false;
	}
	if (!bCanRepairBreached && HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - 1.f)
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

	const float MissingHP = bIsBreachedRubble
		? HealthComponent->GetMaxHealth()
		: FMath::Max(0.f, HealthComponent->GetMaxHealth() - HealthComponent->GetCurrentHealth());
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
	if (!bIsRepairing || (!IsStructureAlive() && !bIsBreachedRubble) || !IsValid(HealthComponent))
	{
		CancelRepair();
		return;
	}

	constexpr float StepSeconds = 0.25f;
	RepairElapsedSeconds += StepSeconds;

	if (bIsBreachedRubble)
	{
		if (RepairElapsedSeconds >= RepairDurationSeconds)
		{
			CancelRepair();
			RestoreFromBreachedRubble();
		}
		return;
	}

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
		bReceivedCombatDamage = true;
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->OnAnyStructureDamaged.Broadcast(this, InstigatorActor, AppliedDamage);
			}
		}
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
		Box->SetCollisionResponseToChannel(IFCollision::PawnTeamC, PawnResponse);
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

	auto ConfigureBoxComponent = [bAlive, bBlockNav](UBoxComponent* Box, EIFCollisionRole BoxRole)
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

		const bool bIsWalkableSurface =
			(BoxRole == EIFCollisionRole::WalkableDeck || BoxRole == EIFCollisionRole::WalkableRamp);
		if (bIsWalkableSurface)
		{
			Box->CanCharacterStepUpOn = ECB_Yes;
			const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Default, 0.f);
			Box->SetWalkableSlopeOverride(SlopeOverride);
			if (UBodySetup* const BodySetup = Box->GetBodySetup())
			{
				BodySetup->WalkableSlopeOverride = SlopeOverride;
			}
			// Preserve walkable decks and ramps as navigable geometry rather than carving NavArea_Null.
			Box->bDynamicObstacle = false;
			Box->SetAreaClassOverride(UNavArea_Default::StaticClass());
			Box->SetCanEverAffectNavigation(bAlive);
		}
		else
		{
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
		}

		FNavigationSystem::UpdateComponentData(*Box);
	};

	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		ConfigureBoxComponent(Box, ResolveCollisionBoxRole(Box));
	}

	if (IsValid(SelectionRingComponent))
	{
		// Local +X projects down (pitch -90): DecalSize is a half-extent = (depth, world-Y half, world-X half).
		const float HalfX = Extent.X + SelectionOutlineMarginCm;
		const float HalfY = Extent.Y + SelectionOutlineMarginCm;
		SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
		SelectionRingComponent->DecalSize = FVector(120.f, FMath::Max(20.f, HalfY), FMath::Max(20.f, HalfX));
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
		if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
		{
			BarColor = Registry->GetFactionConfig(RawTeamId).HealthBarColor;
		}
		else if (RawTeamId == IFTeamIds::TeamA)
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
	if (!bDamaged)
	{
		bReceivedCombatDamage = false;
	}

	bool bShouldShow = false;
	if (IsUnderConstruction())
	{
		FGenericTeamId LocalPlayerTeam(IFTeamIds::TeamA);
		if (const UWorld* const World = GetWorld())
		{
			if (const APlayerController* const LocalPC = World->GetFirstPlayerController())
			{
				const FGenericTeamId ResolvedTeam = IFTeamUtils::GetActorTeamId(LocalPC);
				if (ResolvedTeam != FGenericTeamId::NoTeam)
				{
					LocalPlayerTeam = ResolvedTeam;
				}
			}
		}
		const bool bIsFriendlyToLocalPlayer = (TeamID == LocalPlayerTeam);
		bShouldShow = bIsFriendlyToLocalPlayer || bReceivedCombatDamage || bHostileRingHighlighted;
	}
	else
	{
		bShouldShow = bDamaged || bFriendlySelected || bHostileRingHighlighted;
	}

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
		if (IsValid(RangeRingComponent))
		{
			RangeRingComponent->SetVisibility(false);
		}
		return;
	}

	if (IsValid(RangeRingComponent))
	{
		const float RangeRadiusCm = GetRangeRingRadiusCm();
		if (bFriendlySelected && RangeRadiusCm > 0.f && IsValid(RangeRingDecalMaterialHard))
		{
			// DecalSize is a half-extent (radius), not full diameter; rim sits at 0.985 of the decal (M_IF_FiringArc).
			const float HalfExtentCm = RangeRadiusCm / 0.985f;
			RangeRingComponent->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
			RangeRingComponent->DecalSize = FVector(220.f, HalfExtentCm, HalfExtentCm);
			if (!IsValid(RangeRingMID) || LastRangeRingSourceMat.Get() != RangeRingDecalMaterialHard.Get())
			{
				RangeRingMID = UMaterialInstanceDynamic::Create(RangeRingDecalMaterialHard, this);
				LastRangeRingSourceMat = RangeRingDecalMaterialHard;
			}
			if (IsValid(RangeRingMID))
			{
				RangeRingMID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), 3.14159f);
				RangeRingMID->SetScalarParameterValue(TEXT("InnerRangeRatio"), 0.f);
				RangeRingComponent->SetDecalMaterial(RangeRingMID);
			}
			else
			{
				RangeRingComponent->SetDecalMaterial(RangeRingDecalMaterialHard);
			}
			RangeRingComponent->SetVisibility(true);
		}
		else
		{
			RangeRingComponent->SetVisibility(false);
		}
	}

	UMaterialInterface* SourceMat = nullptr;
	if (bHostileRingHighlighted)
	{
		SourceMat = HostileSelectionDecalMaterialHard.Get();
	}
	else if (bFriendlySelected)
	{
		SourceMat = FriendlySelectionDecalMaterialHard.Get();
	}

	if (IsValid(SourceMat))
	{
		if (!IsValid(SelectionOutlineMID) || LastSelectionOutlineSourceMat.Get() != SourceMat)
		{
			SelectionOutlineMID = UMaterialInstanceDynamic::Create(SourceMat, this);
			LastSelectionOutlineSourceMat = SourceMat;
		}
		SelectionRingComponent->SetDecalMaterial(IsValid(SelectionOutlineMID) ? SelectionOutlineMID : SourceMat);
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
		World->GetTimerManager().ClearTimer(ConstructionTimerHandle);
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
	SetActorTickEnabled(false);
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

	DisplaceUnitsOnCollapsingDeck(KillerActor);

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

	if (IsValid(BreachedMeshHard) && IsValid(StructureMesh))
	{
		EnterBreachedRubbleState();
		SpawnFracturedDestructionDebris(KillerActor);
		OnStructureDestroyedFeedback();
		OnStructureDestroyed.Broadcast(this, KillerActor);
		return;
	}

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(false, true);
	}

	SpawnFracturedDestructionDebris(KillerActor);
	OnStructureDestroyedFeedback();
	OnStructureDestroyed.Broadcast(this, KillerActor);
	Destroy();
}

void AIFStructure::DisplaceUnitsOnCollapsingDeck(AActor* /*KillerActor*/) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return;
	}

	FBox DeckBounds(ForceInit);
	bool bHasWalkableDeck = false;
	for (const UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (!IsValid(Box))
		{
			continue;
		}
		const EIFCollisionRole BoxRole = ResolveCollisionBoxRole(Box);
		if (BoxRole == EIFCollisionRole::WalkableDeck || BoxRole == EIFCollisionRole::WalkableRamp)
		{
			DeckBounds += Box->Bounds.GetBox();
			bHasWalkableDeck = true;
		}
	}
	if (!bHasWalkableDeck)
	{
		return;
	}

	const float DeckMinZ = DeckBounds.Min.Z;
	DeckBounds.Max.Z += 220.f;

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFCollapseDeckOverlap), false);
	QueryParams.AddIgnoredActor(this);
	if (!World->OverlapMultiByObjectType(
		Overlaps,
		DeckBounds.GetCenter(),
		FQuat::Identity,
		IFCollision::MakePawnObjectQueryParams(),
		FCollisionShape::MakeBox(DeckBounds.GetExtent()),
		QueryParams))
	{
		return;
	}

	TSet<ACharacter*> ProcessedCharacters;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		ACharacter* const Character = Cast<ACharacter>(Overlap.GetActor());
		if (!IsValid(Character) || ProcessedCharacters.Contains(Character))
		{
			continue;
		}
		ProcessedCharacters.Add(Character);

		const UCapsuleComponent* const Capsule = Character->GetCapsuleComponent();
		const float HalfHeight = IsValid(Capsule) ? Capsule->GetScaledCapsuleHalfHeight() : 88.f;
		const float FeetZ = Character->GetActorLocation().Z - HalfHeight;
		if (FeetZ < DeckMinZ - 25.f)
		{
			continue;
		}

		// Pause active NavMesh MoveTo so path-following does not fight gravity while falling off a collapsed deck.
		if (AAIController* const AIController = Cast<AAIController>(Character->GetController()))
		{
			const FAIRequestID ActiveMoveId = AIController->GetCurrentMoveRequestID();
			if (ActiveMoveId.IsValid())
			{
				AIController->PauseMove(ActiveMoveId);
			}
			else
			{
				AIController->StopMovement();
			}
		}

		if (UCharacterMovementComponent* const MoveComp = Character->GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Falling);
		}
	}
}

void AIFStructure::EnterBreachedRubbleState()
{
	bIsBreachedRubble = true;

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(true, true);
	}

	// Swap to breached rubble mesh and keep it non-Damageable (ECC_WorldStatic) so targeting ignores it
	// while units and RecastNavMesh traverse the rubble ramp cleanly.
	if (IsValid(StructureMesh) && IsValid(BreachedMeshHard))
	{
		StructureMesh->SetStaticMesh(BreachedMeshHard);
		ApplyTeamMaterialPalette();

		StructureMesh->SetCollisionObjectType(ECC_WorldStatic);
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Block);
		StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		StructureMesh->SetGenerateOverlapEvents(false);
		StructureMesh->CanCharacterStepUpOn = ECB_Yes;
		const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Default, 0.f);
		StructureMesh->SetWalkableSlopeOverride(SlopeOverride);
		StructureMesh->SetCanEverAffectNavigation(true);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}
}

void AIFStructure::RestoreFromBreachedRubble()
{
	if (!bIsBreachedRubble)
	{
		return;
	}
	bIsBreachedRubble = false;

	if (IsValid(StructureMesh))
	{
		if (IsValid(IntactMeshCached))
		{
			StructureMesh->SetStaticMesh(IntactMeshCached);
		}
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		StructureMesh->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	if (IsValid(HealthComponent))
	{
		HealthComponent->InitializeHealth(HealthComponent->GetMaxHealth());
	}

	SetStructureState(EIFStructureState::Active);
	bReceivedCombatDamage = false;

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterStructure(this);
		}
	}
	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->RegisterWithPerceptionSystem();
	}

	ApplyTeamMaterialPalette();
	bFootprintConfigured = false;
	ApplyFootprintConfiguration();
	EnforceCameraIgnoreOnVisuals();
	RebuildWorldBoundsCache();
	RefreshOverheadWidget();
	OnStructureActivated();
}

void AIFStructure::SpawnFracturedDestructionDebris(AActor* KillerActor) const
{
	if (!IsValid(FracturedGeometryCollection) || !IsValid(StructureMesh))
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return;
	}

	const FTransform SpawnTransform = StructureMesh->GetComponentTransform();
	AGeometryCollectionActor* const DebrisActor = World->SpawnActorDeferred<AGeometryCollectionActor>(
		AGeometryCollectionActor::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(DebrisActor))
	{
		return;
	}

	UGeometryCollectionComponent* const GCComp = DebrisActor->GetGeometryCollectionComponent();
	if (IsValid(GCComp))
	{
		GCComp->SetRestCollection(FracturedGeometryCollection, true);

		const int32 SourceMatCount = StructureMesh->GetNumMaterials();
		const int32 DestMatCount = GCComp->GetNumMaterials();
		const int32 CopyCount = FMath::Min(SourceMatCount, DestMatCount);
		for (int32 SlotIdx = 0; SlotIdx < CopyCount; ++SlotIdx)
		{
			if (UMaterialInterface* const Mat = StructureMesh->GetMaterial(SlotIdx); IsValid(Mat))
			{
				GCComp->SetMaterial(SlotIdx, Mat);
			}
		}

		GCComp->SetCanEverAffectNavigation(false);
		GCComp->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		GCComp->SetCollisionObjectType(ECC_PhysicsBody);
		GCComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		GCComp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		GCComp->SetSimulatePhysics(true);
		GCComp->SetEnableGravity(true);
		GCComp->SetLinearDamping(0.45f);
		GCComp->SetAngularDamping(0.85f);
		GCComp->SetNotifyRigidBodyCollision(false);
	}

	DebrisActor->FinishSpawning(SpawnTransform);

	if (IsValid(GCComp))
	{
		GCComp->RemoveAllAnchors();
		GCComp->CrumbleActiveClusters();

		// Heavy architectural collapse: buckle the base outward gently and drive upper mass downward
		// instead of blasting chunks outward like a light explosion.
		const FVector BaseOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 55.f);
		FVector ImpulseOrigin = BaseOrigin;
		FVector ToppleVelocity(0.f, 0.f, -240.f);
		if (IsValid(KillerActor))
		{
			const FVector AwayFromKiller = (BaseOrigin - KillerActor->GetActorLocation()).GetSafeNormal2D();
			ImpulseOrigin -= AwayFromKiller * 50.f;
			ToppleVelocity += AwayFromKiller * 110.f;
		}

		GCComp->ApplyExternalStrain(GCComp->GetRootIndex(), ImpulseOrigin, DestructionImpulseRadiusCm * 2.f, 3, 1.f, 1000000.f);
		GCComp->AddRadialImpulse(
			ImpulseOrigin,
			DestructionImpulseRadiusCm,
			DestructionImpulseVelocity * 0.32f,
			ERadialImpulseFalloff::RIF_Linear,
			true);
		GCComp->AddImpulse(ToppleVelocity, NAME_None, true);
	}

	DebrisActor->SetLifeSpan(FMath::Max(12.0f, DestructionDebrisLifespanSeconds));
}

void AIFStructure::GatherStructureAssetPaths(TArray<FSoftObjectPath>& AssetPaths) const
{
	// Selection/range ring decal materials are hard references and load with the Blueprint.
	(void)AssetPaths;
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

void AIFStructure::ApplyTeamMaterialPalette()
{
	if (!IsValid(VisualRoot))
	{
		return;
	}

	const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld());
	if (!IsValid(Registry))
	{
		return;
	}

	const FIFFactionConfig& Config = Registry->GetFactionConfig(TeamID);
	if (Config.StructureSlotMaterials.IsEmpty())
	{
		return;
	}

	TArray<USceneComponent*> VisualChildren;
	VisualRoot->GetChildrenComponents(true, VisualChildren);
	for (USceneComponent* const Child : VisualChildren)
	{
		UStaticMeshComponent* const MeshComp = Cast<UStaticMeshComponent>(Child);
		if (!IsValid(MeshComp) || !IsValid(MeshComp->GetStaticMesh()))
		{
			continue;
		}

		const TArray<FName> SlotNames = MeshComp->GetMaterialSlotNames();
		for (int32 SlotIdx = 0; SlotIdx < SlotNames.Num(); ++SlotIdx)
		{
			if (const TObjectPtr<UMaterialInterface>* const FoundMat = Config.StructureSlotMaterials.Find(SlotNames[SlotIdx]);
				FoundMat && IsValid(*FoundMat))
			{
				MeshComp->SetMaterial(SlotIdx, *FoundMat);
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
