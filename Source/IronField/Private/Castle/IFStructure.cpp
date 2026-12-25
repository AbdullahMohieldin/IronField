#include "Castle/IFStructure.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/NavigationSystemBase.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Components/BoxComponent.h"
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
#include "GameFramework/Controller.h"
#include "Perception/AIPerceptionStimuliSourceComponent.h"
#include "Perception/AISense_Sight.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"
#include "UI/IFVitalBarsWidget.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	bool IsWalkableDecalStructure(EIFStructureType Type)
	{
		return Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::Gate
			|| Type == EIFStructureType::WallStairs;
	}
}

EIFCollisionRole AIFStructure::ResolveCollisionBoxRole(const UBoxComponent* Box)
{
	if (!IsValid(Box))
	{
		return EIFCollisionRole::SolidUnwalkable;
	}
	if (Box->ComponentHasTag(IFStructureTags::GateDoorway))
	{
		return EIFCollisionRole::GateDoorway;
	}
	if (Box->ComponentHasTag(IFStructureTags::WalkableDeck))
	{
		return EIFCollisionRole::WalkableDeck;
	}
	if (Box->ComponentHasTag(IFStructureTags::WalkableRamp))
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

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetReceivesDecals(IsWalkableDecalStructure(GetStructureType()));
	}
}

void AIFStructure::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	ApplyTeamMaterialPalette();

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetReceivesDecals(IsWalkableDecalStructure(GetStructureType()));
	}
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
				OwningTerritory = GS->FindTerritoryAtLocation(GetActorLocation());
			}
		}
	}

	if (AIFTerritory* const Territory = OwningTerritory.Get())
	{
		Territory->RegisterStructure(this);
	}

	RequestStructureAssets();
	RefreshOverheadWidget();

	if (IsValid(InitialSupportWall) && InitialSupportWall != this)
	{
		SetHostStructure(InitialSupportWall);
	}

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
	ActiveWorkers.Reset();
	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterStructure(this);
			Registry->UnregisterBreachedStructure(this);
		}
	}

	if (AIFStructure* const Host = HostStructure.Get(); IsValid(Host))
	{
		Host->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
		Host->DependentAttachedStructures.Remove(this);
	}
	HostStructure.Reset();
	DependentAttachedStructures.Reset();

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

EIFStructureType AIFStructure::GetStructureType() const
{
	return IsValid(StructureData) ? StructureData->StructureType : GetDefaultStructureType();
}

EIFProductionCapability AIFStructure::GetProductionCapability() const
{
	switch (GetStructureType())
	{
	case EIFStructureType::Barracks: return EIFProductionCapability::Military;
	case EIFStructureType::Keep:     return EIFProductionCapability::Worker;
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
	return IFStructureBounds::FindClosestSurfacePoint(FootprintCollisionBoxes, GetActorLocation(), FromLocation);
}

FVector AIFStructure::GetProjectileAimPoint(const FVector& FromLocation) const
{
	const FVector SurfacePt = GetClosestSurfacePoint(FromLocation);
	if (IsValid(StructureMesh) && StructureMesh->IsCollisionEnabled())
	{
		const FBoxSphereBounds MeshBounds = StructureMesh->Bounds;
		const FVector Origin = MeshBounds.Origin;
		const FVector Extent = MeshBounds.BoxExtent;
		const float MinZ = Origin.Z - Extent.Z + 25.f;
		const float MaxZ = Origin.Z + Extent.Z - 25.f;

		FVector InteriorTarget = FMath::Lerp(SurfacePt, Origin, 0.55f);
		InteriorTarget.Z = (MinZ <= MaxZ) ? FMath::Clamp(SurfacePt.Z, MinZ, MaxZ) : Origin.Z;

		FCollisionQueryParams Params(SCENE_QUERY_STAT(IFStructureAimPoint), false);
		FHitResult Hit;
		if (StructureMesh->LineTraceComponent(Hit, FromLocation, InteriorTarget, Params))
		{
			return Hit.ImpactPoint + (InteriorTarget - FromLocation).GetSafeNormal() * 12.f;
		}
		if (StructureMesh->LineTraceComponent(Hit, FromLocation, Origin, Params))
		{
			return Hit.ImpactPoint + (Origin - FromLocation).GetSafeNormal() * 12.f;
		}
		return InteriorTarget;
	}
	return SurfacePt;
}

FVector AIFStructure::GetSpreadCombatApproachPoint(const FVector& FromLocation, float CapsuleRadius, float LateralOffset) const
{
	return IFStructureBounds::ComputeSpreadCombatApproachPoint(
		FootprintCollisionBoxes,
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
		OldHost->DependentAttachedStructures.Remove(this);
	}

	if (IsValid(InHost) && InHost != this && InHost->IsStructureAlive())
	{
		HostStructure = InHost;
		InHost->DependentAttachedStructures.AddUnique(this);
		InHost->OnStructureDestroyed.AddUniqueDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}
	else
	{
		HostStructure.Reset();
	}
}

void AIFStructure::ClearAttachedDependents()
{
	TArray<TWeakObjectPtr<AIFStructure>> DependentsCopy = MoveTemp(DependentAttachedStructures);
	DependentAttachedStructures.Reset();

	for (const TWeakObjectPtr<AIFStructure>& DepWeak : DependentsCopy)
	{
		if (AIFStructure* const Dep = DepWeak.Get(); IsValid(Dep))
		{
			if (Dep->HostStructure.Get() == this)
			{
				Dep->SetHostStructure(nullptr);
			}
		}
	}
}

void AIFStructure::HandleHostStructureDestroyed(AIFStructure*, AActor* KillerActor)
{
	if (!IsStructureAlive())
	{
		return;
	}

	// Collapse synchronously so dependent WallStairs never float in mid-air after SupportWall destruction.
	CollapseStructure(KillerActor);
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

	ClearAttachedDependents();

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	SetActorLocationAndRotation(
		NewLocation,
		FRotator(0.f, NewYaw, 0.f),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);

	if (NewTerritory != OwningTerritory.Get())
	{
		if (AIFTerritory* const OldTerritory = OwningTerritory.Get())
		{
			OldTerritory->UnregisterStructure(this);
		}
		if (IsValid(NewTerritory))
		{
			NewTerritory->RegisterStructure(this);
		}
		else
		{
			OwningTerritory.Reset();
		}
	}

	RebuildWorldBoundsCache();
	if (IsValid(StructureMesh))
	{
		StructureMesh->SetCanEverAffectNavigation(ShouldBlockNavigation());
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}
	FNavigationSystem::UpdateActorAndComponentData(*this);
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

void AIFStructure::SetSiegeTowerAssaultDocked(bool bDocked)
{
	if (GetStructureType() != EIFStructureType::WallSegment || bSiegeTowerAssaultDocked == bDocked)
	{
		return;
	}

	bSiegeTowerAssaultDocked = bDocked;

	if (bDocked && IsStructureAlive())
	{
		// Remove merlon/sill pawn obstruction while keeping Visibility/Damageable/WorldDynamic intact.
		if (IsValid(StructureMesh))
		{
			StructureMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			FNavigationSystem::UpdateComponentData(*StructureMesh);
		}

		if (!IsValid(SiegeAssaultDeckCollision))
		{
			SiegeAssaultDeckCollision = NewObject<UBoxComponent>(this, TEXT("SiegeAssaultDeckCollision"));
			SiegeAssaultDeckCollision->SetupAttachment(StructureRoot);
			SiegeAssaultDeckCollision->SetRelativeLocation(FVector(0.f, 0.f, 225.f));
			SiegeAssaultDeckCollision->InitBoxExtent(FVector(300.f, 200.f, 225.f));
			SiegeAssaultDeckCollision->SetCollisionObjectType(ECC_WorldStatic);
			SiegeAssaultDeckCollision->SetCollisionResponseToAllChannels(ECR_Block);
			SiegeAssaultDeckCollision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			SiegeAssaultDeckCollision->SetGenerateOverlapEvents(false);
			SiegeAssaultDeckCollision->CanCharacterStepUpOn = ECB_Yes;
			SiegeAssaultDeckCollision->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Default, 0.f));
			SiegeAssaultDeckCollision->SetCanEverAffectNavigation(true);
			SiegeAssaultDeckCollision->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			SiegeAssaultDeckCollision->RegisterComponent();
		}
		else
		{
			SiegeAssaultDeckCollision->SetCollisionObjectType(ECC_WorldStatic);
			SiegeAssaultDeckCollision->SetCollisionResponseToAllChannels(ECR_Block);
			SiegeAssaultDeckCollision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			SiegeAssaultDeckCollision->CanCharacterStepUpOn = ECB_Yes;
			SiegeAssaultDeckCollision->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Default, 0.f));
			SiegeAssaultDeckCollision->SetCanEverAffectNavigation(true);
			SiegeAssaultDeckCollision->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		}
		FNavigationSystem::UpdateComponentData(*SiegeAssaultDeckCollision);
	}
	else
	{
		if (IsValid(SiegeAssaultDeckCollision))
		{
			SiegeAssaultDeckCollision->SetCanEverAffectNavigation(false);
			SiegeAssaultDeckCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SiegeAssaultDeckCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
			FNavigationSystem::UpdateComponentData(*SiegeAssaultDeckCollision);
		}
		if (IsValid(StructureMesh) && IsStructureAlive())
		{
			StructureMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			FNavigationSystem::UpdateComponentData(*StructureMesh);
		}
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);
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

	// Retire blocking FootprintBox_* physics: keep them strictly as non-blocking Query/Placement/CombatApproach metadata.
	for (UBoxComponent* const Box : FootprintCollisionBoxes)
	{
		if (!IsValid(Box))
		{
			continue;
		}
		Box->SetCollisionObjectType(IFCollision::Damageable);
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetGenerateOverlapEvents(false);
		Box->bDynamicObstacle = false;
		Box->SetAreaClassOverride(nullptr);
		Box->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*Box);
	}

	// Activate native authored UCX_* collision directly on StructureMesh.
	if (IsValid(StructureMesh))
	{
		if (bAlive)
		{
			StructureMesh->SetCollisionObjectType(IFCollision::Damageable);
			StructureMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			StructureMesh->SetCollisionResponseToAllChannels(ECR_Block);
			StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			StructureMesh->SetGenerateOverlapEvents(false);
			StructureMesh->CanCharacterStepUpOn = ECB_Yes;
			const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Default, 0.f);
			StructureMesh->SetWalkableSlopeOverride(SlopeOverride);
			StructureMesh->SetCanEverAffectNavigation(bBlockNav);
		}
		else
		{
			StructureMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
			StructureMesh->SetCanEverAffectNavigation(false);
		}
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);

	if (IsValid(SelectionRingComponent))
	{
		FVector2D LocalMin = FVector2D::ZeroVector;
		FVector2D LocalMax = FVector2D::ZeroVector;
		IFStructureBounds::ComputeLocalFootprintBoundsXY(FootprintCollisionBoxes, StructureMesh, Extent, LocalMin, LocalMax);

		// Local +X projects down (pitch -90): DecalSize is a half-extent = (depth, world-Y half, world-X half).
		const FVector2D CenterXY = (LocalMin + LocalMax) * 0.5f;
		const float HalfX = (LocalMax.X - LocalMin.X) * 0.5f + SelectionOutlineMarginCm;
		const float HalfY = (LocalMax.Y - LocalMin.Y) * 0.5f + SelectionOutlineMarginCm;
		SelectionRingComponent->SetRelativeLocation(FVector(CenterXY.X, CenterXY.Y, 60.f));
		SelectionRingComponent->DecalSize = FVector(120.f, FMath::Max(20.f, HalfY), FMath::Max(20.f, HalfX));
	}
}

void AIFStructure::EnforceCameraIgnoreOnVisuals()
{
	const bool bReceiveWalkableDecals = IsWalkableDecalStructure(GetStructureType());

	// Single component pass: enforce ECC_Camera ignore, non-collider cleanup, and walkable-only decal receiving.
	TInlineComponentArray<UPrimitiveComponent*> Primitives;
	GetComponents(Primitives);
	for (UPrimitiveComponent* const Prim : Primitives)
	{
		if (!IsValid(Prim))
		{
			continue;
		}

		Prim->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

		if (UMeshComponent* const MeshComp = Cast<UMeshComponent>(Prim))
		{
			const bool bAllowDecals = bReceiveWalkableDecals && (MeshComp == StructureMesh);
			MeshComp->SetReceivesDecals(bAllowDecals);
		}

		const UStaticMeshComponent* const AsMesh = Cast<UStaticMeshComponent>(Prim);
		const bool bIsStructureCollider = (Prim == StructureMesh.Get())
			|| (IsValid(AsMesh) && IsAuxiliaryVisualComponent(AsMesh));
		if (!bIsStructureCollider && !IsProtectedQueryPrimitive(Prim))
		{
			Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Prim->SetCollisionResponseToAllChannels(ECR_Ignore);
			Prim->SetCanEverAffectNavigation(false);
			Prim->SetGenerateOverlapEvents(false);
		}
	}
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
