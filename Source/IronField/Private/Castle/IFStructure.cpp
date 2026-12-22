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
#include "Core/IFLog.h"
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
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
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
	constexpr float PerimeterConnectorLinkToleranceCm = 65.f;

	bool IsPerimeterTopologyType(EIFStructureType Type)
	{
		return Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::Gate
			|| Type == EIFStructureType::WallCorner
			|| Type == EIFStructureType::GuardTower;
	}

	bool IsWalkableDecalStructure(EIFStructureType Type)
	{
		return Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::Gate
			|| Type == EIFStructureType::WallStairs;
	}

	const TCHAR* WallRuinTypeToLabel(EIFWallRuinType RuinType)
	{
		switch (RuinType)
		{
		case EIFWallRuinType::Isolated:  return TEXT("Isolated");
		case EIFWallRuinType::RunStart:  return TEXT("RunStart");
		case EIFWallRuinType::RunMiddle: return TEXT("RunMiddle");
		case EIFWallRuinType::RunEnd:    return TEXT("RunEnd");
		default:                         return TEXT("Unknown");
		}
	}

	bool FindLinkedPerimeterSide(
		const AIFStructure* Source,
		const AIFStructure* Candidate,
		bool& OutIsLeft,
		bool& OutIsRight)
	{
		OutIsLeft = false;
		OutIsRight = false;
		if (!IsValid(Source) || !IsValid(Candidate) || Source == Candidate)
		{
			return false;
		}

		TArray<FIFWorldConnector> SrcConns;
		TArray<FIFWorldConnector> DstConns;
		Source->GetWorldConnectors(SrcConns);
		Candidate->GetWorldConnectors(DstConns);

		const float TolSq = FMath::Square(PerimeterConnectorLinkToleranceCm);
		const FVector2D SrcPos2D(Source->GetActorLocation());
		const float YawRad = FMath::DegreesToRadians(Source->GetActorRotation().Yaw);
		const FVector2D LocalRight2D(FMath::Cos(YawRad), FMath::Sin(YawRad));

		bool bLinked = false;
		for (const FIFWorldConnector& SC : SrcConns)
		{
			if (SC.Channel != EIFConnectorChannel::PerimeterWall)
			{
				continue;
			}
			for (const FIFWorldConnector& DC : DstConns)
			{
				if (DC.Channel != EIFConnectorChannel::PerimeterWall)
				{
					continue;
				}
				if (FVector2D::DistSquared(SC.WorldPosition, DC.WorldPosition) <= TolSq)
				{
					bLinked = true;
					const float SideDot = FVector2D::DotProduct(SC.WorldPosition - SrcPos2D, LocalRight2D);
					if (SideDot < -25.f)
					{
						OutIsLeft = true;
					}
					else if (SideDot > 25.f)
					{
						OutIsRight = true;
					}
				}
			}
		}
		return bLinked;
	}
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

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetReceivesDecals(IsWalkableDecalStructure(GetStructureType()));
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

	// Ground selection/range decals must only project onto walkable deck/stair StructureMeshes, never walls' decorative props or non-walkable buildings.
	{
		const bool bReceiveWalkableDecals = IsWalkableDecalStructure(GetStructureType());
		TArray<UMeshComponent*> MeshComponents;
		GetComponents<UMeshComponent>(MeshComponents);
		for (UMeshComponent* const MeshComponent : MeshComponents)
		{
			if (IsValid(MeshComponent))
			{
				const bool bAllowDecals = bReceiveWalkableDecals && (MeshComponent == StructureMesh);
				MeshComponent->SetReceivesDecals(bAllowDecals);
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

	if (IsValid(InitialSupportWall) && InitialSupportWall != this)
	{
		SetSupportWall(InitialSupportWall);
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
	if (AIFStructure* const Support = SupportWallStructure.Get(); IsValid(Support))
	{
		Support->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
		Support->DependentAttachedStructures.Remove(this);
	}
	SupportWallStructure.Reset();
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

void AIFStructure::SetSupportWall(AIFStructure* InSupportWall)
{
	if (AIFStructure* const OldSupport = SupportWallStructure.Get(); IsValid(OldSupport))
	{
		OldSupport->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
		OldSupport->DependentAttachedStructures.Remove(this);
	}

	if (IsValid(InSupportWall) && InSupportWall != this && InSupportWall->IsStructureAlive())
	{
		SupportWallStructure = InSupportWall;
		HostStructure = InSupportWall;
		InSupportWall->DependentAttachedStructures.AddUnique(this);
		InSupportWall->OnStructureDestroyed.AddUniqueDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
	}
	else
	{
		if (HostStructure.IsValid() && HostStructure == SupportWallStructure)
		{
			HostStructure.Reset();
		}
		SupportWallStructure.Reset();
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

	if (IsValid(NewTerritory) && NewTerritory != OwningTerritory.Get())
	{
		if (AIFTerritory* const OldTerritory = OwningTerritory.Get())
		{
			OldTerritory->UnregisterStructure(this);
		}
		NewTerritory->RegisterStructure(this);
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

	if (IsValid(StructureMesh))
	{
		const ECollisionResponse PawnResponse = bShouldBlock ? ECR_Block : ECR_Ignore;
		StructureMesh->SetCollisionResponseToChannel(ECC_Pawn, PawnResponse);
		StructureMesh->SetCanEverAffectNavigation(bShouldBlock);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}
	FNavigationSystem::UpdateActorAndComponentData(*this);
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
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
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
			StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			StructureMesh->SetCanEverAffectNavigation(false);
		}
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);

	if (IsValid(SelectionRingComponent))
	{
		// Derive both XY center and half-extents from authored footprint bounds (or StructureMesh) so
		// asymmetric buildings (e.g. Barracks) wrap symmetrically on all 4 sides.
		FVector2D LocalMin(MAX_flt, MAX_flt);
		FVector2D LocalMax(-MAX_flt, -MAX_flt);
		bool bHasLocalBounds = false;

		for (const UBoxComponent* const Box : FootprintCollisionBoxes)
		{
			if (!IsValid(Box))
			{
				continue;
			}
			const FVector RelCenter = Box->GetRelativeLocation();
			const FVector BoxExt = Box->GetUnscaledBoxExtent();
			const FMatrix RotMat = FRotationMatrix(Box->GetRelativeRotation());
			const float HalfX =
				FMath::Abs(RotMat.GetScaledAxis(EAxis::X).X) * BoxExt.X +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).X) * BoxExt.Y +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).X) * BoxExt.Z;
			const float HalfY =
				FMath::Abs(RotMat.GetScaledAxis(EAxis::X).Y) * BoxExt.X +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).Y) * BoxExt.Y +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).Y) * BoxExt.Z;

			LocalMin.X = FMath::Min(LocalMin.X, RelCenter.X - HalfX);
			LocalMin.Y = FMath::Min(LocalMin.Y, RelCenter.Y - HalfY);
			LocalMax.X = FMath::Max(LocalMax.X, RelCenter.X + HalfX);
			LocalMax.Y = FMath::Max(LocalMax.Y, RelCenter.Y + HalfY);
			bHasLocalBounds = true;
		}

		if (!bHasLocalBounds && IsValid(StructureMesh) && IsValid(StructureMesh->GetStaticMesh()))
		{
			const FBoxSphereBounds MeshBounds = StructureMesh->GetStaticMesh()->GetBounds();
			const FVector RelCenter = StructureMesh->GetRelativeLocation() + MeshBounds.Origin;
			LocalMin = FVector2D(RelCenter.X - MeshBounds.BoxExtent.X, RelCenter.Y - MeshBounds.BoxExtent.Y);
			LocalMax = FVector2D(RelCenter.X + MeshBounds.BoxExtent.X, RelCenter.Y + MeshBounds.BoxExtent.Y);
			bHasLocalBounds = true;
		}

		// Local +X projects down (pitch -90): DecalSize is a half-extent = (depth, world-Y half, world-X half).
		const FVector2D CenterXY = bHasLocalBounds ? (LocalMin + LocalMax) * 0.5f : FVector2D::ZeroVector;
		const float HalfX = (bHasLocalBounds ? (LocalMax.X - LocalMin.X) * 0.5f : Extent.X) + SelectionOutlineMarginCm;
		const float HalfY = (bHasLocalBounds ? (LocalMax.Y - LocalMin.Y) * 0.5f : Extent.Y) + SelectionOutlineMarginCm;
		SelectionRingComponent->SetRelativeLocation(FVector(CenterXY.X, CenterXY.Y, 60.f));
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

void AIFStructure::HideOverheadWidgetImmediately()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	OverheadWidgetComponent->SetVisibility(false, true);
	OverheadWidgetComponent->SetHiddenInGame(true, true);
	OverheadWidgetComponent->SetComponentTickEnabled(false);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void AIFStructure::UpdateOverheadWidgetVisibility()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	const bool bHealthDepleted = IsValid(HealthComponent)
		&& (HealthComponent->IsDead() || HealthComponent->GetCurrentHealth() <= 0.f);
	if (!IsStructureAlive() || bHealthDepleted)
	{
		HideOverheadWidgetImmediately();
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

	// Toggle inner Slate visibility while keeping the Screen UWidgetComponent active so UE 5.8/5.9
	// never triggers RemoveWidgetFromScreen -> NativeDestruct on full-HP alive structures.
	OverheadWidgetComponent->SetHiddenInGame(false, true);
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
		if (IsValid(StructureMesh))
		{
			StructureMesh->SetOverlayMaterial(nullptr);
		}
		return;
	}

	if (IsValid(StructureMesh))
	{
		if (IsValid(SelectionOverlayMaterialHard))
		{
			if (!IsValid(SelectionOverlayMID) || LastSelectionOverlaySourceMat.Get() != SelectionOverlayMaterialHard.Get())
			{
				SelectionOverlayMID = UMaterialInstanceDynamic::Create(SelectionOverlayMaterialHard, this);
				LastSelectionOverlaySourceMat = SelectionOverlayMaterialHard;
			}
			if (IsValid(SelectionOverlayMID))
			{
				const FLinearColor OverlayColor = bHostileRingHighlighted
					? HostileSelectionOverlayColor
					: FriendlySelectionOverlayColor;
				SelectionOverlayMID->SetVectorParameterValue(TEXT("SelectionColor"), OverlayColor);
				SelectionOverlayMID->SetScalarParameterValue(TEXT("Intensity"), bHostileRingHighlighted ? 1.25f : 1.0f);
				StructureMesh->SetOverlayMaterial(SelectionOverlayMID);
			}
		}
		else
		{
			StructureMesh->SetOverlayMaterial(nullptr);
		}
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
	if (AIFStructure* const Support = SupportWallStructure.Get(); IsValid(Support))
	{
		Support->OnStructureDestroyed.RemoveDynamic(this, &AIFStructure::HandleHostStructureDestroyed);
		Support->DependentAttachedStructures.Remove(this);
	}
	SupportWallStructure.Reset();

	// Mark Destroyed, hide overhead bar, and tear down collision/NavMesh BEFORE broadcasting so Keep collapse,
	// SupportWall auto-collapse chains, and AI retargeting observe consistent dead state synchronously.
	SetStructureState(EIFStructureState::Destroyed);
	HideOverheadWidgetImmediately();
	SetActorTickEnabled(false);
	if (IsValid(HealthComponent) && !HealthComponent->IsDead())
	{
		HealthComponent->ApplyDamage(HealthComponent->GetCurrentHealth(), KillerActor);
	}
	HideOverheadWidgetImmediately();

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
			Box->bDynamicObstacle = false;
			Box->SetAreaClassOverride(nullptr);
			Box->SetCanEverAffectNavigation(false);
			FNavigationSystem::UpdateComponentData(*Box);
		}
	}

	if (IsValid(StructureMesh))
	{
		StructureMesh->SetOverlayMaterial(nullptr);
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		StructureMesh->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*StructureMesh);
	}

	// Copy and clear dependent list before collapsing attached structures (e.g. WallStairs supported by this wall).
	TArray<TWeakObjectPtr<AIFStructure>> DependentsCopy = MoveTemp(DependentAttachedStructures);
	DependentAttachedStructures.Reset();

	RefreshOverheadWidget();

	if (IsValid(BreachedMeshHard) && IsValid(StructureMesh))
	{
		// Spawn fractured debris while StructureMesh still holds the intact mesh and live faction overrides.
		SpawnFracturedDestructionDebris(KillerActor);
		EnterBreachedRubbleState();
		OnStructureDestroyedFeedback();
		OnStructureDestroyed.Broadcast(this, KillerActor);
		for (const TWeakObjectPtr<AIFStructure>& DepWeak : DependentsCopy)
		{
			if (AIFStructure* const Dep = DepWeak.Get(); IsValid(Dep) && Dep->IsStructureAlive())
			{
				Dep->CollapseStructure(KillerActor);
			}
		}
		return;
	}

	FNavigationSystem::UpdateActorAndComponentData(*this);

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(false, true);
	}

	SpawnFracturedDestructionDebris(KillerActor);
	OnStructureDestroyedFeedback();
	OnStructureDestroyed.Broadcast(this, KillerActor);
	for (const TWeakObjectPtr<AIFStructure>& DepWeak : DependentsCopy)
	{
		if (AIFStructure* const Dep = DepWeak.Get(); IsValid(Dep) && Dep->IsStructureAlive())
		{
			Dep->CollapseStructure(KillerActor);
		}
	}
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
		FCollisionObjectQueryParams(ECC_Pawn),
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

UStaticMesh* AIFStructure::ResolveRuinMeshForState(EIFWallRuinType RuinType, int32 MiddleVariantSeed) const
{
	if (IsValid(StructureData))
	{
		switch (RuinType)
		{
		case EIFWallRuinType::Isolated:
			if (IsValid(StructureData->IsolatedRuinMesh))
			{
				return StructureData->IsolatedRuinMesh;
			}
			break;
		case EIFWallRuinType::RunStart:
			if (IsValid(StructureData->RunStartRuinMesh))
			{
				return StructureData->RunStartRuinMesh;
			}
			break;
		case EIFWallRuinType::RunMiddle:
			if (!StructureData->RunMiddleRuinMeshes.IsEmpty())
			{
				const int32 Count = StructureData->RunMiddleRuinMeshes.Num();
				const int32 SafeIdx = ((MiddleVariantSeed % Count) + Count) % Count;
				if (IsValid(StructureData->RunMiddleRuinMeshes[SafeIdx]))
				{
					return StructureData->RunMiddleRuinMeshes[SafeIdx];
				}
			}
			break;
		case EIFWallRuinType::RunEnd:
			if (IsValid(StructureData->RunEndRuinMesh))
			{
				return StructureData->RunEndRuinMesh;
			}
			break;
		}
	}

	return BreachedMeshHard.Get();
}

void AIFStructure::ApplyRuinVisualForTopology(EIFWallRuinType NewRuinType, int32 MiddleVariantSeed)
{
	WallRuinType = NewRuinType;
	ResolvedMiddleRuinVariantIndex = MiddleVariantSeed;

	if (!IsValid(StructureMesh))
	{
		return;
	}

	UStaticMesh* const TargetRuinMesh = ResolveRuinMeshForState(NewRuinType, MiddleVariantSeed);
	if (IsValid(TargetRuinMesh))
	{
		if (StructureMesh->GetStaticMesh() != TargetRuinMesh)
		{
			StructureMesh->SetStaticMesh(TargetRuinMesh);
		}
		ApplyTeamMaterialPalette();
	}
	StructureMesh->SetHiddenInGame(false, true);
	StructureMesh->SetVisibility(true, true);

	if (ShouldUsePassableRuinCollision())
	{
		// Destroyed GuardTower ruins stay passable so units & the player traverse right through the former footprint.
		StructureMesh->SetCollisionObjectType(ECC_WorldStatic);
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		StructureMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		StructureMesh->SetGenerateOverlapEvents(false);
		StructureMesh->SetCanEverAffectNavigation(false);
	}
	else
	{
		// Flat breached rubble meshes use QueryOnly (Pawn + Visibility sweeps) so units walk on ruins without depenetrating Chaos debris.
		StructureMesh->SetCollisionObjectType(ECC_WorldStatic);
		StructureMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		StructureMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		StructureMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		StructureMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		StructureMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		StructureMesh->SetGenerateOverlapEvents(false);
		StructureMesh->CanCharacterStepUpOn = ECB_Yes;
		const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Default, 0.f);
		StructureMesh->SetWalkableSlopeOverride(SlopeOverride);
		StructureMesh->SetCanEverAffectNavigation(true);
	}
	FNavigationSystem::UpdateComponentData(*StructureMesh);
	FNavigationSystem::UpdateActorAndComponentData(*this);
}

void AIFStructure::RefreshBreachRunTopology()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !bIsBreachedRubble || !IsPerimeterTopologyType(GetStructureType()))
	{
		return;
	}

	// Collect all ruined perimeter structures of the same team in this world.
	TArray<AIFStructure*> RuinedPerimeter;
	const uint8 MyTeamRaw = TeamID.GetId();
	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		AIFStructure* const Candidate = *It;
		if (!IsValid(Candidate) || !Candidate->IsBreachedRubble())
		{
			continue;
		}
		if (!IsPerimeterTopologyType(Candidate->GetStructureType()))
		{
			continue;
		}
		if (Candidate->GetGenericTeamId().GetId() != MyTeamRaw)
		{
			continue;
		}
		RuinedPerimeter.Add(Candidate);
	}

	if (RuinedPerimeter.IsEmpty())
	{
		return;
	}

	// BFS to isolate the connected breach run containing `this`.
	TArray<AIFStructure*> Run;
	TSet<AIFStructure*> Visited;
	TMap<AIFStructure*, TArray<AIFStructure*>> Adjacency;
	TMap<AIFStructure*, TPair<bool, bool>> SideMasks;

	TArray<AIFStructure*> Queue;
	Queue.Add(this);
	Visited.Add(this);

	int32 QueueHead = 0;
	while (QueueHead < Queue.Num())
	{
		AIFStructure* const Curr = Queue[QueueHead++];
		Run.Add(Curr);
		TArray<AIFStructure*>& CurrNeighbors = Adjacency.FindOrAdd(Curr);
		bool bLeftRuined = false;
		bool bRightRuined = false;

		for (AIFStructure* const Other : RuinedPerimeter)
		{
			if (Other == Curr)
			{
				continue;
			}
			bool bIsLeft = false;
			bool bIsRight = false;
			if (FindLinkedPerimeterSide(Curr, Other, bIsLeft, bIsRight))
			{
				CurrNeighbors.AddUnique(Other);
				bLeftRuined |= bIsLeft;
				bRightRuined |= bIsRight;
				if (!Visited.Contains(Other))
				{
					Visited.Add(Other);
					Queue.Add(Other);
				}
			}
		}
		SideMasks.Add(Curr, TPair<bool, bool>(bLeftRuined, bRightRuined));
	}

	// Resolve 2-bit mask (LeftRuined | RightRuined) across the connected breach run.
	int32 CountIsolated = 0;
	int32 CountStart = 0;
	int32 CountMiddle = 0;
	int32 CountEnd = 0;

	if (Run.Num() == 1)
	{
		if (Run[0]->GetStructureType() == EIFStructureType::WallSegment)
		{
			Run[0]->ApplyRuinVisualForTopology(EIFWallRuinType::Isolated, 0);
			CountIsolated = 1;
		}
	}
	else
	{
		// Find endpoints (degree <= 1) and order the run deterministically.
		TArray<AIFStructure*> Endpoints;
		for (AIFStructure* const Node : Run)
		{
			const int32 Degree = Adjacency.FindChecked(Node).Num();
			if (Degree <= 1)
			{
				Endpoints.Add(Node);
			}
		}

		// Pick canonical start endpoint: prefer one whose 2-bit mask is (!Left && Right), else lowest X/Y coordinate.
		AIFStructure* StartNode = nullptr;
		if (!Endpoints.IsEmpty())
		{
			for (AIFStructure* const Ep : Endpoints)
			{
				const TPair<bool, bool> Mask = SideMasks.FindChecked(Ep);
				if (!Mask.Key && Mask.Value)
				{
					StartNode = Ep;
					break;
				}
			}
			if (!IsValid(StartNode))
			{
				Endpoints.Sort([](const AIFStructure& A, const AIFStructure& B)
				{
					const FVector LA = A.GetActorLocation();
					const FVector LB = B.GetActorLocation();
					if (!FMath::IsNearlyEqual(LA.X, LB.X, 1.f))
					{
						return LA.X < LB.X;
					}
					return LA.Y < LB.Y;
				});
				StartNode = Endpoints[0];
			}
		}

		// Walk the run linearly from StartNode when open; otherwise keep BFS order (closed loop -> all RunMiddle).
		TArray<AIFStructure*> OrderedRun;
		if (IsValid(StartNode))
		{
			TSet<AIFStructure*> Walked;
			AIFStructure* Curr = StartNode;
			while (IsValid(Curr) && !Walked.Contains(Curr))
			{
				Walked.Add(Curr);
				OrderedRun.Add(Curr);
				AIFStructure* Next = nullptr;
				for (AIFStructure* const Nbr : Adjacency.FindChecked(Curr))
				{
					if (!Walked.Contains(Nbr))
					{
						Next = Nbr;
						break;
					}
				}
				Curr = Next;
			}
			for (AIFStructure* const Node : Run)
			{
				if (!Walked.Contains(Node))
				{
					OrderedRun.Add(Node);
				}
			}
		}
		else
		{
			OrderedRun = Run;
		}

		int32 PrevVariant = INDEX_NONE;

		for (int32 i = 0; i < OrderedRun.Num(); ++i)
		{
			AIFStructure* const Node = OrderedRun[i];
			// Keep GuardTower, Gate, and WallCorner using their own ruin meshes; only swap WallSegment meshes.
			if (Node->GetStructureType() != EIFStructureType::WallSegment)
			{
				continue;
			}
			const int32 VariantCount = (IsValid(Node->StructureData) && !Node->StructureData->RunMiddleRuinMeshes.IsEmpty())
				? Node->StructureData->RunMiddleRuinMeshes.Num()
				: 1;
			const int32 Degree = Adjacency.FindChecked(Node).Num();
			EIFWallRuinType ResolvedType = EIFWallRuinType::RunMiddle;

			if (Degree == 0)
			{
				ResolvedType = EIFWallRuinType::Isolated;
				++CountIsolated;
			}
			else if (Degree == 1)
			{
				const TPair<bool, bool> Mask = SideMasks.FindChecked(Node);
				if (!Mask.Key && Mask.Value)
				{
					ResolvedType = EIFWallRuinType::RunStart;
					++CountStart;
				}
				else if (Mask.Key && !Mask.Value)
				{
					ResolvedType = EIFWallRuinType::RunEnd;
					++CountEnd;
				}
				else if (Node == StartNode)
				{
					ResolvedType = EIFWallRuinType::RunStart;
					++CountStart;
				}
				else if (i == OrderedRun.Num() - 1 || Endpoints.Contains(Node))
				{
					ResolvedType = EIFWallRuinType::RunEnd;
					++CountEnd;
				}
				else
				{
					ResolvedType = EIFWallRuinType::RunMiddle;
					++CountMiddle;
				}
			}
			else
			{
				ResolvedType = EIFWallRuinType::RunMiddle;
				++CountMiddle;
			}

			int32 VariantIdx = 0;
			if (ResolvedType == EIFWallRuinType::RunMiddle && VariantCount > 1)
			{
				const FVector Loc = Node->GetActorLocation();
				const uint32 SeedHash = HashCombine(
					GetTypeHash(FMath::RoundToInt(Loc.X)),
					GetTypeHash(FMath::RoundToInt(Loc.Y)));
				VariantIdx = static_cast<int32>(SeedHash % static_cast<uint32>(VariantCount));
				if (VariantIdx == PrevVariant)
				{
					VariantIdx = (VariantIdx + 1) % VariantCount;
				}
				PrevVariant = VariantIdx;
			}

			Node->ApplyRuinVisualForTopology(ResolvedType, VariantIdx);
		}
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-RuinTopology] Breach run refreshed (%d pieces): Isolated=%d RunStart=%d RunMiddle=%d RunEnd=%d (Trigger=%s -> %s)"),
		Run.Num(), CountIsolated, CountStart, CountMiddle, CountEnd,
		*GetName(), WallRuinTypeToLabel(WallRuinType));
}

void AIFStructure::EnterBreachedRubbleState()
{
	bIsBreachedRubble = true;

	if (IsValid(VisualRoot))
	{
		VisualRoot->SetVisibility(true, true);
	}

	ApplyRuinVisualForTopology(EIFWallRuinType::Isolated, 0);

	if (IsPerimeterTopologyType(GetStructureType()))
	{
		RefreshBreachRunTopology();
	}
}

void AIFStructure::RestoreFromBreachedRubble()
{
	if (!bIsBreachedRubble)
	{
		return;
	}
	bIsBreachedRubble = false;
	WallRuinType = EIFWallRuinType::Isolated;
	ResolvedMiddleRuinVariantIndex = INDEX_NONE;

	if (IsValid(StructureMesh) && IsValid(IntactMeshCached))
	{
		StructureMesh->SetStaticMesh(IntactMeshCached);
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

	// Refresh any neighboring ruined perimeter segments whose breach run just split.
	if (IsPerimeterTopologyType(GetStructureType()))
	{
		if (UWorld* const World = GetWorld())
		{
			const uint8 MyTeamRaw = TeamID.GetId();
			for (TActorIterator<AIFStructure> It(World); It; ++It)
			{
				AIFStructure* const Other = *It;
				if (!IsValid(Other) || Other == this || !Other->IsBreachedRubble()
					|| !IsPerimeterTopologyType(Other->GetStructureType())
					|| Other->GetGenericTeamId().GetId() != MyTeamRaw)
				{
					continue;
				}
				bool bL = false;
				bool bR = false;
				if (FindLinkedPerimeterSide(this, Other, bL, bR))
				{
					Other->RefreshBreachRunTopology();
				}
			}
		}
	}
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

	FTransform SpawnTransform = StructureMesh->GetComponentTransform();
	// Slightly inset X/Y and lift +18 cm Z so buried foundation skirts do not wedge inside Landscape on frame 0.
	const FVector InsetScale = SpawnTransform.GetScale3D() * FVector(0.98f, 0.98f, 1.0f);
	SpawnTransform.SetScale3D(InsetScale);
	SpawnTransform.AddToTranslation(FVector(0.f, 0.f, 18.f));

	// Capture live faction materials from StructureMesh BEFORE FinishSpawning.
	auto ExtractSemanticToken = [](const FString& NameStr) -> FString
	{
		if (NameStr.Contains(TEXT("Armor")))  { return TEXT("Armor"); }
		if (NameStr.Contains(TEXT("Accent"))) { return TEXT("Accent"); }
		if (NameStr.Contains(TEXT("Glow")))   { return TEXT("Glow"); }
		if (NameStr.Contains(TEXT("Flag")) || NameStr.Contains(TEXT("Banner"))) { return TEXT("Banner"); }
		if (NameStr.Contains(TEXT("Detail")) || NameStr.Contains(TEXT("Gold"))) { return TEXT("Detail"); }
		if (NameStr.Contains(TEXT("Core")) || NameStr.Contains(TEXT("Plinth"))) { return TEXT("Core"); }
		return FString();
	};

	const UStaticMesh* const IntactStaticMesh = StructureMesh->GetStaticMesh();
	const TArray<FStaticMaterial>* const StaticMatsPtr = IsValid(IntactStaticMesh)
		? &IntactStaticMesh->GetStaticMaterials()
		: nullptr;
	const UIFFactionRegistryDataAsset* const FactionRegistry = AIFGameState::ResolveFactionRegistry(World);
	const FIFFactionConfig* const FactionCfg = IsValid(FactionRegistry)
		? &FactionRegistry->GetFactionConfig(TeamID)
		: nullptr;

	const int32 AssetMatCount = FracturedGeometryCollection->Materials.Num();
	TArray<UMaterialInterface*> ResolvedMaterials;
	ResolvedMaterials.SetNumZeroed(AssetMatCount);
	for (int32 DestIdx = 0; DestIdx < AssetMatCount; ++DestIdx)
	{
		UMaterialInterface* const DefaultDestMat = FracturedGeometryCollection->Materials[DestIdx];
		if (!IsValid(DefaultDestMat))
		{
			continue;
		}
		if (DefaultDestMat->GetName().Contains(TEXT("FracturedStoneInternal")))
		{
			ResolvedMaterials[DestIdx] = DefaultDestMat;
			continue;
		}

		const FString DestMatName = DefaultDestMat->GetName();
		const FString DestToken = ExtractSemanticToken(DestMatName);
		UMaterialInterface* LiveMat = nullptr;

		if (StaticMatsPtr != nullptr)
		{
			int32 MatchedSrcSlotIdx = INDEX_NONE;
			for (int32 SrcIdx = 0; SrcIdx < StaticMatsPtr->Num(); ++SrcIdx)
			{
				if ((*StaticMatsPtr)[SrcIdx].MaterialInterface == DefaultDestMat)
				{
					MatchedSrcSlotIdx = SrcIdx;
					break;
				}
			}
			if (MatchedSrcSlotIdx == INDEX_NONE)
			{
				for (int32 SrcIdx = 0; SrcIdx < StaticMatsPtr->Num(); ++SrcIdx)
				{
					const FStaticMaterial& SrcMat = (*StaticMatsPtr)[SrcIdx];
					const FString SrcSlotStr = SrcMat.MaterialSlotName.ToString();
					const FString SrcAssetName = IsValid(SrcMat.MaterialInterface) ? SrcMat.MaterialInterface->GetName() : FString();
					if ((!SrcAssetName.IsEmpty() && SrcAssetName.Equals(DestMatName, ESearchCase::IgnoreCase))
						|| (!SrcSlotStr.IsEmpty() && DestMatName.Contains(SrcSlotStr))
						|| (!DestToken.IsEmpty() && ExtractSemanticToken(SrcSlotStr) == DestToken))
					{
						MatchedSrcSlotIdx = SrcIdx;
						break;
					}
				}
			}
			if (MatchedSrcSlotIdx != INDEX_NONE)
			{
				LiveMat = StructureMesh->GetMaterial(MatchedSrcSlotIdx);
			}
		}

		if (!IsValid(LiveMat) && FactionCfg != nullptr && !DestToken.IsEmpty())
		{
			for (const TPair<FName, TObjectPtr<UMaterialInterface>>& Pair : FactionCfg->StructureSlotMaterials)
			{
				if (IsValid(Pair.Value) && ExtractSemanticToken(Pair.Key.ToString()) == DestToken)
				{
					LiveMat = Pair.Value.Get();
					break;
				}
			}
		}

		ResolvedMaterials[DestIdx] = IsValid(LiveMat) ? LiveMat : DefaultDestMat;
	}

	// Optional collapse dust/smoke burst at the structure base to mask the intact-to-ruin swap.
	if (IsValid(DestructionDustNiagara))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			DestructionDustNiagara,
			SpawnTransform.GetLocation(),
			SpawnTransform.Rotator(),
			FVector::OneVector,
			true,
			true);
	}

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
		GCComp->SetRestCollection(FracturedGeometryCollection, /*bApplyAssetDefaults=*/false);

		// Disable shadow casting on transient tumbling debris to prevent Virtual Shadow Map queue overflow.
		GCComp->SetCastShadow(false);
		GCComp->bCastDynamicShadow = false;
		GCComp->SetCanEverAffectNavigation(false);
		GCComp->SetGenerateOverlapEvents(false);
		GCComp->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		GCComp->SetCollisionObjectType(ECC_PhysicsBody);
		// Block WorldStatic ground, PhysicsBody chunks, and Pawns (ignore Camera & NavMesh).
		GCComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		GCComp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		GCComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		GCComp->SetSimulatePhysics(true);
		GCComp->SetEnableGravity(true);
		GCComp->SetLinearDamping(0.08f);
		GCComp->SetAngularDamping(0.15f);
		// Enable collision events so Level-1 structural clusters fracture into Level-2 rubble on ground impact.
		GCComp->SetNotifyRigidBodyCollision(true);
		GCComp->bEnableDamageFromCollision = true;
	}

	DebrisActor->FinishSpawning(SpawnTransform);

	if (IsValid(GCComp))
	{
		// Apply live faction materials AFTER FinishSpawning and force render-state rebuild.
		for (int32 DestIdx = 0; DestIdx < ResolvedMaterials.Num(); ++DestIdx)
		{
			if (UMaterialInterface* const Mat = ResolvedMaterials[DestIdx]; IsValid(Mat))
			{
				GCComp->SetMaterial(DestIdx, Mat);
			}
		}
		GCComp->MarkRenderStateDirty();
		GCComp->RecreateRenderState_Concurrent();

		GCComp->RemoveAllAnchors();

		// Two-point strain (base + upper body) breaks clusters cleanly so chunks topple and scatter instead of jamming.
		const FVector BaseOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 80.f);
		const FVector UpperOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 280.f);
		FVector BaseStrainOrigin = BaseOrigin;
		FVector ImpulseOrigin = SpawnTransform.GetLocation() + FVector(0.f, 0.f, 60.f);
		if (IsValid(KillerActor))
		{
			const FVector TowardKiller = (KillerActor->GetActorLocation() - BaseOrigin).GetSafeNormal2D();
			BaseStrainOrigin += TowardKiller * 80.f;
			ImpulseOrigin += TowardKiller * 110.f;
		}

		const float StrainRadius = FMath::Max(380.f, DestructionImpulseRadiusCm * 1.35f);
		GCComp->ApplyExternalStrain(GCComp->GetRootIndex(), BaseStrainOrigin, StrainRadius, 2, 1.f, 750000.f);
		GCComp->ApplyExternalStrain(GCComp->GetRootIndex(), UpperOrigin, StrainRadius, 2, 1.f, 750000.f);

		// Moderate outward/upward radial impulse so chunks clear the ground and roll naturally under gravity.
		GCComp->AddRadialImpulse(
			ImpulseOrigin,
			FMath::Max(480.f, DestructionImpulseRadiusCm * 1.45f),
			240.f,
			ERadialImpulseFalloff::RIF_Linear,
			true);
	}

	// Solid resting rubble for 5.5s, then smooth per-frame sink over 1.2s (zero idle tick, zero choppy timer steps).
	DebrisActor->SetLifeSpan(7.2f);
	UIFDebrisSinkComponent* const SinkComp = NewObject<UIFDebrisSinkComponent>(DebrisActor);
	if (IsValid(SinkComp))
	{
		SinkComp->RegisterComponent();
	}
	TWeakObjectPtr<AGeometryCollectionActor> WeakDebris(DebrisActor);
	TWeakObjectPtr<UIFDebrisSinkComponent> WeakSink(SinkComp);
	FTimerHandle SinkDelayHandle;
	World->GetTimerManager().SetTimer(
		SinkDelayHandle,
		FTimerDelegate::CreateLambda([WeakDebris, WeakSink]()
		{
			AGeometryCollectionActor* const Debris = WeakDebris.Get();
			UIFDebrisSinkComponent* const Sink = WeakSink.Get();
			if (!IsValid(Debris) || !IsValid(Sink))
			{
				return;
			}
			if (UGeometryCollectionComponent* const Comp = Debris->GetGeometryCollectionComponent())
			{
				Comp->SetSimulatePhysics(false);
				Comp->SetEnableGravity(false);
				Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			Sink->StartSink(1.2f, 130.f);
		}),
		5.5f,
		false);
}

UIFDebrisSinkComponent::UIFDebrisSinkComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetComponentTickEnabled(false);
}

void UIFDebrisSinkComponent::StartSink(float InDurationSeconds, float InSinkSpeedCmPerSec)
{
	SinkDurationSeconds = FMath::Max(0.1f, InDurationSeconds);
	SinkSpeedCmPerSec = InSinkSpeedCmPerSec;
	ElapsedSeconds = 0.f;
	SetComponentTickEnabled(true);
}

void UIFDebrisSinkComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* const Owner = GetOwner();
	if (!IsValid(Owner))
	{
		SetComponentTickEnabled(false);
		return;
	}

	Owner->AddActorWorldOffset(FVector(0.f, 0.f, -SinkSpeedCmPerSec * DeltaTime), false);
	ElapsedSeconds += DeltaTime;
	if (ElapsedSeconds >= SinkDurationSeconds)
	{
		SetComponentTickEnabled(false);
		Owner->Destroy();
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
