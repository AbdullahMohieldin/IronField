#include "Castle/IFStructure.h"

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
	const FName TagWalkableDeck(TEXT("WalkableDeck"));
	const FName TagWalkableRamp(TEXT("WalkableRamp"));

	EIFCollisionRole ResolveBoxRole(const UBoxComponent* Box)
	{
		if (!IsValid(Box))
		{
			return EIFCollisionRole::SolidUnwalkable;
		}
		if (Box->ComponentHasTag(TagWalkableRamp))
		{
			return EIFCollisionRole::WalkableRamp;
		}
		if (Box->ComponentHasTag(TagWalkableDeck))
		{
			return EIFCollisionRole::WalkableDeck;
		}
		return EIFCollisionRole::SolidUnwalkable;
	}
}

AIFStructure::AIFStructure()
{
	PrimaryActorTick.bCanEverTick = false;

	// BoundsCollision acts as a non-colliding, non-nav root anchor; Blueprint-authored FootprintBox_* components own runtime collision.
	BoundsCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundsCollision"));
	BoundsCollision->InitBoxExtent(FVector(150.f, 150.f, 150.f));
	BoundsCollision->SetCollisionObjectType(IFCollision::Damageable);
	BoundsCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BoundsCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
	BoundsCollision->SetCanEverAffectNavigation(false);
	BoundsCollision->bDynamicObstacle = false;
	BoundsCollision->CanCharacterStepUpOn = ECB_No;
	BoundsCollision->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable, 0.f));
	BoundsCollision->SetGenerateOverlapEvents(false);
	SetRootComponent(BoundsCollision);

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(BoundsCollision);

	HealthComponent = CreateDefaultSubobject<UIFHealthComponent>(TEXT("Health"));

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(BoundsCollision);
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
	SelectionRingComponent->SetupAttachment(BoundsCollision);
	SelectionRingComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SelectionRingComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	SelectionRingComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	SelectionRingComponent->SetGenerateOverlapEvents(false);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetCastShadow(false);
	SelectionRingComponent->bReceivesDecals = false;
	SelectionRingComponent->SetVisibility(false);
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

void AIFStructure::BeginPlay()
{
	Super::BeginPlay();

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
}

void AIFStructure::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HostCollapseTimerHandle);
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
	if (IsValid(StructureData) && StructureData->ProductionCapability != EIFProductionCapability::None)
	{
		return StructureData->ProductionCapability;
	}

	switch (GetStructureType())
	{
	case EIFStructureType::Keep:     return EIFProductionCapability::Civilian;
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
	if (IsValid(StructureData))
	{
		return StructureData->FootprintExtent;
	}
	return IsValid(BoundsCollision) ? BoundsCollision->GetUnscaledBoxExtent() : FVector(150.f, 150.f, 150.f);
}

FVector AIFStructure::GetClosestSurfacePoint2D(const FVector& FromLocation) const
{
	FVector Point = GetClosestSurfacePoint(FromLocation);
	Point.Z = GetActorLocation().Z;
	return Point;
}

FVector AIFStructure::GetClosestSurfacePoint(const FVector& FromLocation) const
{
	return IFStructureBounds::FindClosestSurfacePoint(FootprintCollisionBoxes, BoundsCollision, GetActorLocation(), FromLocation);
}

FVector AIFStructure::GetSpreadCombatApproachPoint(const FVector& FromLocation, float CapsuleRadius, float LateralOffset) const
{
	return IFStructureBounds::ComputeSpreadCombatApproachPoint(
		FootprintCollisionBoxes,
		BoundsCollision,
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

	SetBoxesNavEnabled(FootprintCollisionBoxes, BoundsCollision, false);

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
	SetBoxesNavEnabled(FootprintCollisionBoxes, BoundsCollision, ShouldBlockNavigation());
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
	return HealthComponent->ApplyDamage(DamageAmount, InstigatorActor);
}

void AIFStructure::SetGenericTeamId(const FGenericTeamId& InTeamID)
{
	if (TeamID == InTeamID)
	{
		return;
	}

	const FGenericTeamId PreviousTeam = TeamID;
	TeamID = InTeamID;

	bFriendlySelected = false;
	bHostileRingHighlighted = false;
	RefreshSelectionRingVisual();
	RefreshOverheadWidget();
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

	if (FootprintCollisionBoxes.IsEmpty())
	{
		UpdateBox(BoundsCollision);
	}
	else
	{
		for (UBoxComponent* const Box : FootprintCollisionBoxes)
		{
			UpdateBox(Box);
		}
	}
}

bool AIFStructure::IsFootprintColliderBox(const UBoxComponent* Box) const
{
	return IsValid(Box) && Box != BoundsCollision;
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

		if (BoxRole == EIFCollisionRole::WalkableDeck || BoxRole == EIFCollisionRole::WalkableRamp)
		{
			Box->bDynamicObstacle = false;
			Box->CanCharacterStepUpOn = ECB_Yes;
			if (BoxRole == EIFCollisionRole::WalkableRamp)
			{
				// UE 5.8 Recast reads UBodySetup::WalkableSlopeOverride directly during voxelization,
				// so both component and BodySetup must be raised above the 43.3 deg ramp pitch.
				const FWalkableSlopeOverride SlopeOverride(WalkableSlope_Increase, 50.f);
				Box->SetWalkableSlopeOverride(SlopeOverride);
				if (UBodySetup* const BodySetup = Box->GetBodySetup())
				{
					BodySetup->WalkableSlopeOverride = SlopeOverride;
				}
			}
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
			// Dynamic obstacle exports a filled NavArea_Null prism, preventing hollow NavMesh islands inside Keeps/Towers.
			Box->bDynamicObstacle = true;
			Box->SetAreaClassOverride(bBlockNav ? UNavArea_Null::StaticClass() : UNavArea_Default::StaticClass());
			Box->SetCanEverAffectNavigation(bAlive);
		}

		FNavigationSystem::UpdateComponentData(*Box);
	};

	if (IsValid(BoundsCollision))
	{
		if (!FootprintCollisionBoxes.IsEmpty())
		{
			BoundsCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			BoundsCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
			BoundsCollision->bDynamicObstacle = false;
			BoundsCollision->SetCanEverAffectNavigation(false);
			FNavigationSystem::UpdateComponentData(*BoundsCollision);

			for (UBoxComponent* const Box : FootprintCollisionBoxes)
			{
				ConfigureBoxComponent(Box, ResolveBoxRole(Box));
			}
		}
		else
		{
			// Safety net for native-only spawns without Blueprint-authored FootprintBox components.
			ConfigureBoxComponent(BoundsCollision, EIFCollisionRole::SolidUnwalkable);
		}
	}

	if (IsValid(OverheadWidgetComponent))
	{
		const float ZOffset = IsValid(StructureData) ? StructureData->OverheadBarZOffset : (Extent.Z * 2.f + 40.f);
		OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, ZOffset));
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

	bHostileRingHighlighted = false;
	bFriendlySelected = false;
	RefreshSelectionRingVisual();

	if (IsValid(PerceptionStimuliSource))
	{
		PerceptionStimuliSource->UnregisterFromPerceptionSystem();
	}

	if (IsValid(BoundsCollision))
	{
		BoundsCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BoundsCollision->SetCollisionResponseToAllChannels(ECR_Ignore);
		BoundsCollision->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*BoundsCollision);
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

	if (IsValid(StructureData))
	{
		AddIfSet(StructureData->PreviewMesh);
	}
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
		if (Prim != BoundsCollision
			&& !(IsValid(AsBox) && FootprintCollisionBoxes.Contains(AsBox))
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
	if (!IsValid(StructureData))
	{
		return Result;
	}

	TArray<const UBoxComponent*> AuthoredBoxes;
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		if (const UBlueprintGeneratedClass* const BPGC = Cast<UBlueprintGeneratedClass>(GetClass());
			IsValid(BPGC) && IsValid(BPGC->SimpleConstructionScript))
		{
			for (const USCS_Node* const Node : BPGC->SimpleConstructionScript->GetAllNodes())
			{
				if (IsValid(Node))
				{
					if (const UBoxComponent* const BoxTemplate = Cast<UBoxComponent>(Node->ComponentTemplate);
						IsValid(BoxTemplate) && BoxTemplate->GetName().StartsWith(TEXT("FootprintBox_")))
					{
						AuthoredBoxes.Add(BoxTemplate);
					}
				}
			}
		}
	}
	else
	{
		TInlineComponentArray<UBoxComponent*> AllBoxes;
		GetComponents(AllBoxes);
		for (const UBoxComponent* const Box : AllBoxes)
		{
			if (IsFootprintColliderBox(Box))
			{
				AuthoredBoxes.Add(Box);
			}
		}
	}

	const TArray<FIFCollisionBox>& ExpectedBoxes = StructureData->CollisionBoxes;
	if (!ExpectedBoxes.IsEmpty() && AuthoredBoxes.Num() != ExpectedBoxes.Num())
	{
		Context.AddWarning(FText::Format(
			NSLOCTEXT("IronFieldStructure", "BoxCountDrift", "{0}: Blueprint has {1} authored footprint UBoxComponent(s), but {2} specifies {3} CollisionBoxes."),
			FText::FromString(GetName()),
			FText::AsNumber(AuthoredBoxes.Num()),
			FText::FromString(StructureData->GetName()),
			FText::AsNumber(ExpectedBoxes.Num())));
		Result = EDataValidationResult::Invalid;
	}
	else if (!ExpectedBoxes.IsEmpty())
	{
		for (int32 i = 0; i < ExpectedBoxes.Num(); ++i)
		{
			const FIFCollisionBox& Expected = ExpectedBoxes[i];
			const UBoxComponent* const Actual = AuthoredBoxes[i];
			if (!IsValid(Actual))
			{
				continue;
			}
			const FVector ActualExt = Actual->GetUnscaledBoxExtent();
			const FVector ActualLoc = Actual->GetRelativeLocation();
			if (!ActualExt.Equals(Expected.HalfExtent, 1.f) || !ActualLoc.Equals(Expected.LocalCenter, 1.f))
			{
				Context.AddWarning(FText::Format(
					NSLOCTEXT("IronFieldStructure", "BoxTransformDrift", "{0}: Blueprint box '{1}' does not match {2} CollisionBoxes[{3}]."),
					FText::FromString(GetName()),
					FText::FromString(Actual->GetName()),
					FText::FromString(StructureData->GetName()),
					FText::AsNumber(i)));
				Result = EDataValidationResult::Invalid;
			}
		}
	}

	return Result;
}
#endif
