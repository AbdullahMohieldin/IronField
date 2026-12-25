#include "Siege/IFSiegeEngine.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Components/DecalComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"
#include "UI/IFVitalBarsWidget.h"

namespace
{
	constexpr float SiegeMoveSpeedTickThresholdSq = 25.f;
	constexpr float SiegeGroundInterpSpeed = 14.f;
}

AIFSiegeEngine::AIFSiegeEngine(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	SiegeRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SiegeRoot"));
	SetRootComponent(SiegeRoot);

	HullMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HullMesh"));
	HullMesh->SetupAttachment(SiegeRoot);
	HullMesh->SetRelativeLocation(FVector::ZeroVector);
	// Solid multi-hull collision: blocks units (ECC_Pawn) and projectiles while undocked, ignores Camera.
	HullMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	HullMesh->SetCollisionObjectType(ECC_Pawn);
	HullMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	HullMesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	HullMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	HullMesh->SetCollisionResponseToChannel(IFCollision::Damageable, ECR_Block);
	HullMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	HullMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	HullMesh->SetGenerateOverlapEvents(true);
	HullMesh->SetCanEverAffectNavigation(false);
	HullMesh->SetReceivesDecals(false);
	HullMesh->PrimaryComponentTick.bCanEverTick = false;

	MovementComponent = CreateDefaultSubobject<UFloatingPawnMovement>(TEXT("PawnMovement"));
	MovementComponent->MaxSpeed = 0.f; // Driven dynamically by CrewComponent speed multiplier.
	MovementComponent->Acceleration = 650.f;
	MovementComponent->Deceleration = 900.f;
	MovementComponent->TurningBoost = 4.f;
	MovementComponent->NavAgentProps.AgentRadius = 120.f;
	MovementComponent->NavAgentProps.AgentHeight = 240.f;

	HealthComponent = CreateDefaultSubobject<UIFHealthComponent>(TEXT("HealthComponent"));
	CrewComponent = CreateDefaultSubobject<UIFSiegeCrewComponent>(TEXT("SiegeCrew"));

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(SiegeRoot);
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, OverheadBarHeightCm));
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetDrawSize(FVector2D(110.f, 14.f));
	OverheadWidgetComponent->SetTickMode(ETickMode::Automatic);
	OverheadWidgetComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);
	OverheadWidgetComponent->SetComponentTickEnabled(false);

	SelectionRingComponent = CreateDefaultSubobject<UDecalComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(SiegeRoot);
	SelectionRingComponent->SetRelativeLocation(FVector::ZeroVector);
	SelectionRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	SelectionRingComponent->DecalSize = FVector(80.f, SelectionRingRadiusCm, SelectionRingRadiusCm);
	SelectionRingComponent->FadeScreenSize = 0.f;
	SelectionRingComponent->SetSortOrder(4);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetVisibility(false);
}

void AIFSiegeEngine::SetupStaticVisualComponent(UStaticMeshComponent* Comp, const FVector& RelativeLocation)
{
	if (!IsValid(Comp))
	{
		return;
	}
	Comp->SetRelativeLocation(RelativeLocation);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
	Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Comp->SetCanEverAffectNavigation(false);
	Comp->SetReceivesDecals(false);
	Comp->SetGenerateOverlapEvents(false);
	Comp->PrimaryComponentTick.bCanEverTick = false;
}

void AIFSiegeEngine::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(HealthComponent))
	{
		HealthComponent->InitializeHealth(MaxHealth);
		HealthComponent->OnHealthChanged.AddUniqueDynamic(this, &AIFSiegeEngine::HandleHealthChanged);
		HealthComponent->OnDeath.AddUniqueDynamic(this, &AIFSiegeEngine::HandleDeath);
	}

	if (IsValid(OverheadWidgetComponent))
	{
		OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, OverheadBarHeightCm));
		if (OverheadWidgetComponent->GetWidgetClass() != nullptr)
		{
			OverheadWidgetComponent->InitWidget();
			if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
			{
				OverheadWidget->BindToVitalComponents(HealthComponent, nullptr);
				FLinearColor BarColor = (TeamID.GetId() == IFTeamIds::TeamA) ? AllyHealthBarColor : EnemyHealthBarColor;
				if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
				{
					BarColor = Registry->GetFactionConfig(TeamID).HealthBarColor;
				}
				OverheadWidget->SetHealthBarColor(BarColor);
			}
		}
	}
	UpdateOverheadWidgetVisibility();

	if (IsValid(SelectionRingComponent))
	{
		SelectionRingComponent->SetRelativeLocation(FVector::ZeroVector);
		SelectionRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		SelectionRingComponent->SetRelativeScale3D(FVector::OneVector);
		SelectionRingComponent->DecalSize = FVector(80.f, SelectionRingRadiusCm, SelectionRingRadiusCm);
	}
	RefreshTacticalRingVisual();

	TArray<UMeshComponent*> MeshComponents;
	GetComponents<UMeshComponent>(MeshComponents);
	for (UMeshComponent* const MeshComp : MeshComponents)
	{
		MeshComp->SetReceivesDecals(false);
	}

	SnapToGround(0.f, true);
	ApplyTeamMaterialPalette();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterSiegeEngine(this);
		}
	}

	SetActorTickEnabled(false);
}

void AIFSiegeEngine::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(HealthComponent))
	{
		HealthComponent->OnHealthChanged.RemoveDynamic(this, &AIFSiegeEngine::HandleHealthChanged);
		HealthComponent->OnDeath.RemoveDynamic(this, &AIFSiegeEngine::HandleDeath);
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterSiegeEngine(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

bool AIFSiegeEngine::IsDead() const
{
	return bHasDied || (IsValid(HealthComponent) && HealthComponent->IsDead());
}

bool AIFSiegeEngine::IsAlive() const
{
	return !IsDead();
}

void AIFSiegeEngine::SetGenericTeamId(const FGenericTeamId& InTeamID)
{
	TeamID = InTeamID;

	if (IGenericTeamAgentInterface* const ControllerTeam = Cast<IGenericTeamAgentInterface>(GetController()))
	{
		ControllerTeam->SetGenericTeamId(InTeamID);
	}

	if (HasActorBegunPlay())
	{
		ApplyTeamMaterialPalette();

		if (IsValid(OverheadWidgetComponent))
		{
			if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
			{
				FLinearColor BarColor = (TeamID.GetId() == IFTeamIds::TeamA) ? AllyHealthBarColor : EnemyHealthBarColor;
				if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
				{
					BarColor = Registry->GetFactionConfig(TeamID).HealthBarColor;
				}
				OverheadWidget->SetHealthBarColor(BarColor);
			}
		}

		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->RegisterSiegeEngine(this);
			}
		}
	}
}

ETeamAttitude::Type AIFSiegeEngine::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(TeamID, IFTeamUtils::GetActorTeamId(&Other));
}

FVector AIFSiegeEngine::GetClosestSurfacePoint2D(const FVector& FromLocation) const
{
	const FVector Center = GetActorLocation();
	const FVector ToFrom = (FromLocation - Center).GetSafeNormal2D();
	if (ToFrom.IsNearlyZero())
	{
		return Center + GetActorForwardVector().GetSafeNormal2D() * CombatRadiusCm;
	}
	return FVector(Center.X + ToFrom.X * CombatRadiusCm, Center.Y + ToFrom.Y * CombatRadiusCm, Center.Z);
}

float AIFSiegeEngine::GetHorizontalSurfaceDistance(const FVector& FromLocation) const
{
	const float CenterDist = FVector::Dist2D(GetActorLocation(), FromLocation);
	return FMath::Max(0.f, CenterDist - CombatRadiusCm);
}

void AIFSiegeEngine::ApplyTeamMaterialPalette()
{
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

	TArray<UStaticMeshComponent*> MeshParts;
	GetComponents<UStaticMeshComponent>(MeshParts);

	for (UStaticMeshComponent* const MeshComp : MeshParts)
	{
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

void AIFSiegeEngine::NotifyMovementActive()
{
	if (IsAlive())
	{
		if (IsValid(MovementComponent) && IsValid(CrewComponent))
		{
			MovementComponent->MaxSpeed = DefaultMoveSpeed * CrewComponent->GetCrewSpeedMultiplier();
		}
		SetActorTickEnabled(true);
	}
}

void AIFSiegeEngine::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsAlive())
	{
		SetActorTickEnabled(false);
		return;
	}

	if (IsValid(MovementComponent) && IsValid(CrewComponent))
	{
		MovementComponent->MaxSpeed = DefaultMoveSpeed * CrewComponent->GetCrewSpeedMultiplier();
	}

	UpdateMovementOrientation(DeltaSeconds);
	SnapToGround(DeltaSeconds, false);
	RefreshTickState();
}

void AIFSiegeEngine::UpdateMovementOrientation(float DeltaSeconds)
{
	const FVector Vel2D(GetVelocity().X, GetVelocity().Y, 0.f);
	if (Vel2D.SizeSquared() <= SiegeMoveSpeedTickThresholdSq)
	{
		return;
	}

	const FRotator CurrentRot = GetActorRotation();
	const FRotator TargetRot(0.f, Vel2D.Rotation().Yaw, 0.f);
	const FRotator NewRot = FMath::RInterpConstantTo(CurrentRot, TargetRot, DeltaSeconds, TurnRateDegPerSec);
	SetActorRotation(NewRot);
}

void AIFSiegeEngine::SnapToGround(float DeltaSeconds, bool bInstant)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const FVector Loc = GetActorLocation();
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFSiegeGroundSnap), false, this);
	FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);

	float TargetZ = Loc.Z;
	bool bFoundGround = false;

	FHitResult GroundHit;
	if (World->LineTraceSingleByObjectType(
		GroundHit,
		FVector(Loc.X, Loc.Y, Loc.Z + 180.f),
		FVector(Loc.X, Loc.Y, Loc.Z - 350.f),
		ObjParams,
		TraceParams))
	{
		TargetZ = GroundHit.ImpactPoint.Z;
		bFoundGround = true;
	}
	else if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(Loc, Projected, FVector(120.f, 120.f, 350.f)))
		{
			TargetZ = Projected.Location.Z;
			bFoundGround = true;
		}
	}

	if (bFoundGround && !FMath::IsNearlyEqual(Loc.Z, TargetZ, 0.25f))
	{
		const float NewZ = bInstant ? TargetZ : FMath::FInterpTo(Loc.Z, TargetZ, DeltaSeconds, SiegeGroundInterpSpeed);
		SetActorLocation(FVector(Loc.X, Loc.Y, NewZ), false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void AIFSiegeEngine::RefreshTickState()
{
	const bool bMoving = GetVelocity().SizeSquared2D() > SiegeMoveSpeedTickThresholdSq;
	if (!bMoving && !WantsExtraTick())
	{
		SetActorTickEnabled(false);
	}
}

float AIFSiegeEngine::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	if (DamageAmount <= 0.f || !IsAlive() || !IsValid(HealthComponent))
	{
		return 0.f;
	}

	AActor* InstigatorActor = IsValid(DamageCauser) ? DamageCauser : nullptr;
	if (!IsValid(InstigatorActor) && IsValid(EventInstigator))
	{
		InstigatorActor = EventInstigator->GetPawn();
	}

	const float AppliedDamage = HealthComponent->ApplyDamage(DamageAmount, InstigatorActor);
	if (AppliedDamage > 0.f)
	{
		if (const UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->OnAnySiegeDamaged.Broadcast(this, InstigatorActor, AppliedDamage);
			}
		}
	}
	return AppliedDamage;
}

void AIFSiegeEngine::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFSiegeEngine::HandleDeath(AActor*)
{
	if (bHasDied)
	{
		return;
	}
	bHasDied = true;

	bIsTacticalSelected = false;
	bSelectionRingDisplayEnabled = false;
	TacticalRingMode = EIFTacticalRingMode::None;
	RefreshTacticalRingVisual();

	SetActorTickEnabled(false);

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterSiegeEngine(this);
		}
	}

	bOverheadWidgetLogicallyVisible = false;
	bOverheadWidgetCurrentlyShown = false;
	if (IsValid(OverheadWidgetComponent))
	{
		if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			OverheadWidget->UnbindVitalComponents();
			OverheadWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		OverheadWidgetComponent->SetVisibility(false);
		OverheadWidgetComponent->SetWidget(nullptr);
		OverheadWidgetComponent->SetComponentTickEnabled(false);
	}

	if (IsValid(CrewComponent))
	{
		CrewComponent->ReleaseAllCrew();
	}

	if (IsValid(MovementComponent))
	{
		MovementComponent->StopMovementImmediately();
		MovementComponent->SetComponentTickEnabled(false);
	}

	OnEngineDestroyed();

	if (IsValid(HullMesh))
	{
		HullMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HullMesh->SetCanEverAffectNavigation(false);
	}

	OnSiegeEngineDestroyed.Broadcast(this);

	AController* const PossessingController = GetController();
	DetachFromControllerPendingDestroy();
	if (IsValid(PossessingController) && !PossessingController->IsPlayerController())
	{
		PossessingController->Destroy();
	}

	SetLifeSpan(DestroyedLifeSpanSeconds);
}

void AIFSiegeEngine::SetTacticalSelected(bool bSelected, bool bShowRingNow)
{
	if (bSelected && TeamID.GetId() != IFTeamIds::TeamA)
	{
		bSelected = false;
	}

	bIsTacticalSelected = bSelected && IsAlive();
	bSelectionRingDisplayEnabled = bShowRingNow;

	if (bIsTacticalSelected)
	{
		TacticalRingMode = EIFTacticalRingMode::SelectedAlly;
	}
	else if (TacticalRingMode == EIFTacticalRingMode::SelectedAlly)
	{
		TacticalRingMode = EIFTacticalRingMode::None;
	}

	RefreshTacticalRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFSiegeEngine::SetSelectionRingDisplayVisible(bool bVisible)
{
	bSelectionRingDisplayEnabled = bVisible;
	RefreshTacticalRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFSiegeEngine::SetHostileTargetHighlighted(bool bHighlighted)
{
	if (bHighlighted && TeamID.GetId() == IFTeamIds::TeamA)
	{
		bHighlighted = false;
	}

	if (bHighlighted && IsAlive())
	{
		TacticalRingMode = EIFTacticalRingMode::HostileTarget;
	}
	else if (TacticalRingMode == EIFTacticalRingMode::HostileTarget)
	{
		TacticalRingMode = EIFTacticalRingMode::None;
	}

	RefreshTacticalRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFSiegeEngine::RefreshTacticalRingVisual()
{
	if (!IsValid(SelectionRingComponent))
	{
		return;
	}

	SelectionRingComponent->DecalSize = FVector(80.f, SelectionRingRadiusCm, SelectionRingRadiusCm);

	if (!IsAlive() || TacticalRingMode == EIFTacticalRingMode::None)
	{
		SelectionRingComponent->SetVisibility(false);
		return;
	}

	if (TacticalRingMode == EIFTacticalRingMode::SelectedAlly)
	{
		const bool bAllowed = (TeamID.GetId() == IFTeamIds::TeamA) && bIsTacticalSelected && bSelectionRingDisplayEnabled;
		if (bAllowed && IsValid(SelectionRingMaterial))
		{
			SelectionRingComponent->SetDecalMaterial(SelectionRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
		return;
	}

	if (TacticalRingMode == EIFTacticalRingMode::HostileTarget)
	{
		const bool bAllowed = (TeamID.GetId() != IFTeamIds::TeamA) && IsValid(HostileTargetRingMaterial);
		if (bAllowed)
		{
			SelectionRingComponent->SetDecalMaterial(HostileTargetRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
	}
}

void AIFSiegeEngine::UpdateOverheadWidgetVisibility()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	if (!IsAlive())
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		}
		bOverheadWidgetLogicallyVisible = false;
		bOverheadWidgetCurrentlyShown = false;
		if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
		{
			OverheadWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		OverheadWidgetComponent->SetVisibility(false);
		OverheadWidgetComponent->SetWidget(nullptr);
		OverheadWidgetComponent->SetComponentTickEnabled(false);
		return;
	}

	const bool bDamaged = IsValid(HealthComponent)
		&& (HealthComponent->GetCurrentHealth() < HealthComponent->GetMaxHealth() - KINDA_SMALL_NUMBER);
	const bool bHostileTargeted = (TacticalRingMode == EIFTacticalRingMode::HostileTarget);
	const bool bShouldShow = bDamaged || bIsTacticalSelected || bHostileTargeted;
	bOverheadWidgetLogicallyVisible = bShouldShow;

	if (!bShouldShow)
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		}
		ApplyOverheadWidgetRenderState(false);
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		if (!TimerManager.IsTimerActive(OverheadCullTimerHandle))
		{
			const float Interval = FMath::Max(OverheadWidgetCullIntervalSeconds, 0.05f);
			const float InitialDelay = FMath::FRandRange(0.02f, Interval);
			TimerManager.SetTimer(
				OverheadCullTimerHandle,
				this,
				&AIFSiegeEngine::RefreshOverheadWidgetCullState,
				Interval,
				true,
				InitialDelay);
		}
	}

	RefreshOverheadWidgetCullState();
}

void AIFSiegeEngine::RefreshOverheadWidgetCullState()
{
	if (!bOverheadWidgetLogicallyVisible || !IsAlive())
	{
		ApplyOverheadWidgetRenderState(false);
		return;
	}

	bool bShowNow = WasRecentlyRendered(0.5f) || bIsTacticalSelected;
	if (bShowNow)
	{
		if (const UWorld* const World = GetWorld())
		{
			if (const APlayerController* const PC = World->GetFirstPlayerController(); IsValid(PC) && IsValid(PC->PlayerCameraManager))
			{
				const FVector CameraLoc = PC->PlayerCameraManager->GetCameraLocation();
				if (OverheadWidgetMaxDrawDistance > 0.f)
				{
					bShowNow = FVector::DistSquared(GetActorLocation(), CameraLoc) <= FMath::Square(OverheadWidgetMaxDrawDistance);
				}
			}
		}
	}

	ApplyOverheadWidgetRenderState(bShowNow);
}

void AIFSiegeEngine::ApplyOverheadWidgetRenderState(bool bShowNow)
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	const bool bStateChanged = (bOverheadWidgetCurrentlyShown != bShowNow);
	bOverheadWidgetCurrentlyShown = bShowNow;

	OverheadWidgetComponent->SetVisibility(true);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(bShowNow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShowNow && bStateChanged)
		{
			if (UIFVitalBarsWidget* const VitalWidget = Cast<UIFVitalBarsWidget>(OverheadWidget))
			{
				VitalWidget->SyncFromBoundComponents();
			}
		}
	}
	if (!bShowNow)
	{
		OverheadWidgetComponent->UpdateWidget();
	}
	OverheadWidgetComponent->SetComponentTickEnabled(bShowNow);
}
