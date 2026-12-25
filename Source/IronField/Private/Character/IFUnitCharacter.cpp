#include "Character/IFUnitCharacter.h"
#include "Character/IFUnitMovementComponent.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFSiegeEngineAIController.h"
#include "AI/IFUnitAIController.h"
#include "Character/IFSiegeCrewComponent.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "AI/IFWorkerAIController.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Castle/IFStructure.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFProjectile.h"
#include "Combat/IFProjectilePoolSubsystem.h"
#include "CascadeFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/CollisionProfile.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Siege/IFSiegeEngine.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "TimerManager.h"
#include "UI/IFVitalBarsWidget.h"

AIFUnitCharacter::AIFUnitCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UIFUnitMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = false;

	AIControllerClass = AIFUnitAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	StaminaComponent->ConfigureStaminaDefaults(60.f, 14.f, 1.0f);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(39.f, 88.f);
		Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Capsule->SetCanEverAffectNavigation(false);
		Capsule->bDynamicObstacle = false;
	}
	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		// Keep mesh collision disabled while alive so Chaos does not sync 18 kinematic ragdoll bodies per unit; CapsuleComponent handles all queries.
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		MeshComp->SetCustomNavigableGeometry(EHasCustomNavigableGeometry::No);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		MeshComp->bEnableUpdateRateOptimizations = true;
		MeshComp->bComponentUseFixedSkelBounds = true;
		MeshComp->bUpdateOverlapsOnAnimationFinalize = false;
		MeshComp->SetAllowAnimCurveEvaluation(false);
		MeshComp->bSkipKinematicUpdateWhenInterpolating = true;
		MeshComp->bSkipBoundsUpdateWhenInterpolating = true;
		MeshComp->bDeferKinematicBoneUpdate = true;
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = true;
		Movement->bUseControllerDesiredRotation = false;
		Movement->RotationRate = FRotator(0.f, 720.f, 0.f);
		Movement->GetNavMovementProperties()->bUseAccelerationForPaths = true;
		Movement->MaxWalkSpeed = DefaultMoveSpeed;
		Movement->MaxAcceleration = 2200.f;
		Movement->BrakingDecelerationWalking = 2200.f;
		Movement->GroundFriction = 8.f;

		Movement->bEnablePhysicsInteraction = false;
		Movement->bAlwaysCheckFloor = false;
		Movement->bComponentShouldUpdatePhysicsVolume = false;
		Movement->DefaultLandMovementMode = MOVE_Walking;
		Movement->SetWalkableFloorAngle(48.f);
		Movement->MaxStepHeight = 45.f;
		Movement->bUseFlatBaseForFloorChecks = true;
		Movement->MaxSimulationTimeStep = 0.05f;
		Movement->MaxSimulationIterations = 8;
	}

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(GetRootComponent());
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetTickMode(ETickMode::Automatic);
	// DrawSize and overhead height are authored per Blueprint (BP_Unit_* OverheadVitals).
	OverheadWidgetComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);

	SelectionRingComponent = CreateDefaultSubobject<UDecalComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(GetRootComponent());
	SelectionRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	SelectionRingComponent->DecalSize = FVector(48.f, SelectionRingRadiusCm, SelectionRingRadiusCm);
	SelectionRingComponent->FadeScreenSize = 0.f;
	SelectionRingComponent->SetSortOrder(4);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetVisibility(false);
	{
		float CapsuleHalfHeight = 88.f;
		if (const UCapsuleComponent* const Capsule = GetCapsuleComponent())
		{
			CapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		}
		SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, -CapsuleHalfHeight));
	}

	SetGenericTeamId(FGenericTeamId(IFTeamIds::TeamB));
}

void AIFUnitCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (IsRangedUnit())
	{
		TArray<FSoftObjectPath> AssetPaths;
		if (const AIFProjectile* const ProjectileDefault = RangedAttackConfig.ProjectileClass.GetDefaultObject())
		{
			ProjectileDefault->GatherProjectileAssetPaths(AssetPaths);
		}
		if (!RangedAttackConfig.MuzzleFlashVFX.IsNull())
		{
			AssetPaths.AddUnique(RangedAttackConfig.MuzzleFlashVFX.ToSoftObjectPath());
		}
		for (const TSoftObjectPtr<UAnimMontage>& Montage : RangedAttackConfig.FireMontages)
		{
			if (!Montage.IsNull())
			{
				AssetPaths.AddUnique(Montage.ToSoftObjectPath());
			}
		}
		if (!AssetPaths.IsEmpty())
		{
			RangedPresentationLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(AssetPaths);
		}
	}

	if (IsWorkerUnit())
	{
		TArray<FSoftObjectPath> WorkerAssetPaths;
		if (!WorkerConfig.WorkBuildMontage.IsNull())
		{
			WorkerAssetPaths.AddUnique(WorkerConfig.WorkBuildMontage.ToSoftObjectPath());
		}
		if (!WorkerConfig.WorkToolMesh.IsNull())
		{
			if (UStaticMesh* const LoadedToolMesh = WorkerConfig.WorkToolMesh.Get())
			{
				AttachWorkToolMesh(LoadedToolMesh);
			}
			else
			{
				WorkerAssetPaths.AddUnique(WorkerConfig.WorkToolMesh.ToSoftObjectPath());
			}
		}
		if (!WorkerAssetPaths.IsEmpty())
		{
			TWeakObjectPtr<AIFUnitCharacter> WeakThis(this);
			WorkerPresentationLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				WorkerAssetPaths,
				FStreamableDelegate::CreateLambda([WeakThis]()
				{
					AIFUnitCharacter* const Self = WeakThis.Get();
					if (!IsValid(Self) || Self->IsDead())
					{
						return;
					}
					if (UStaticMesh* const ToolMesh = Self->WorkerConfig.WorkToolMesh.Get())
					{
						Self->AttachWorkToolMesh(ToolMesh);
					}
				}));
		}
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (FAnimUpdateRateParameters* const RateParams = MeshComp->AnimUpdateRateParams)
		{
			RateParams->bShouldUseLodMap = true;
			RateParams->LODToFrameSkipMap.Reset();
			RateParams->LODToFrameSkipMap.Add(0, 0);
			RateParams->LODToFrameSkipMap.Add(1, 1);
			RateParams->LODToFrameSkipMap.Add(2, 2);
			RateParams->LODToFrameSkipMap.Add(3, 3);
			RateParams->LODToFrameSkipMap.Add(4, 4);
			RateParams->bInterpolateSkippedFrames = true;
			// UE interpolates only for evaluation rates strictly below this limit (LOD4 evaluates every fifth frame).
			RateParams->MaxEvalRateForInterpolation = 6;
			RateParams->BaseNonRenderedUpdateRate = 8;
		}
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		// Movement values (MaxAcceleration, BrakingDecelerationWalking, GroundFriction,
		// RotationRate, bAlwaysCheckFloor, DefaultLandMovementMode, simulation limits)
		// are owned by the constructor + Blueprint defaults; BeginPlay only applies
		// possession-dependent state below so Blueprint edits always win.
		if (Movement->MovementMode == MOVE_NavWalking)
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
		// Unit AI uses navmesh-aware crowd following, not the separate RVO steering solver.
		Movement->SetAvoidanceEnabled(false);
		UnscaledDesiredMoveSpeed = DefaultMoveSpeed;
		Movement->MaxWalkSpeed = UnscaledDesiredMoveSpeed * GetTeamMoveSpeedMultiplier() * GetSlowTerrainSpeedMultiplier();
	}

	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.AddUniqueDynamic(this, &AIFUnitCharacter::HandleHealthChanged);
	}

	if (IsValid(OverheadWidgetComponent) && OverheadWidgetComponent->GetWidgetClass() != nullptr)
	{
		OverheadWidgetComponent->InitWidget();
		if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			OverheadWidget->BindToVitalComponents(GetHealthComponent(), StaminaComponent);
			FLinearColor BarColor = (GetGenericTeamId().GetId() == IFTeamIds::TeamA) ? AllyHealthBarColor : EnemyHealthBarColor;
			if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
			{
				BarColor = Registry->GetFactionConfig(GetGenericTeamId()).HealthBarColor;
			}
			OverheadWidget->SetHealthBarColor(BarColor);
		}
	}
	UpdateOverheadWidgetVisibility();

	// Sync SelectionRing decal extent & ground Z to subclass overrides (e.g., BatteringRam, SiegeTower).
	if (IsValid(SelectionRingComponent))
	{
		SelectionRingComponent->DecalSize = FVector(80.f, SelectionRingRadiusCm, SelectionRingRadiusCm);
		if (const UCapsuleComponent* const Capsule = GetCapsuleComponent())
		{
			SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, -Capsule->GetUnscaledCapsuleHalfHeight()));
		}
	}

	// Ground decals (selection rings, firing cones) must never bleed onto unit meshes.
	TArray<UMeshComponent*> MeshComponents;
	GetComponents<UMeshComponent>(MeshComponents);
	for (UMeshComponent* const MeshComponent : MeshComponents)
	{
		MeshComponent->SetReceivesDecals(false);
	}
	if (IsValid(SelectionRingComponent))
	{
		float CapsuleHalfHeight = 88.f;
		if (const UCapsuleComponent* const Capsule = GetCapsuleComponent())
		{
			CapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		}
		SelectionRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		SelectionRingComponent->SetRelativeScale3D(FVector::OneVector);
		SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, -CapsuleHalfHeight));
		SelectionRingComponent->DecalSize = FVector(48.f, SelectionRingRadiusCm, SelectionRingRadiusCm);
	}
	RefreshTacticalRingVisual();

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->RefreshAllTeamNetRates();
		}
	}
}

void AIFUnitCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (RangedPresentationLoadHandle.IsValid())
	{
		RangedPresentationLoadHandle->CancelHandle();
		RangedPresentationLoadHandle.Reset();
	}
	if (WorkerPresentationLoadHandle.IsValid())
	{
		WorkerPresentationLoadHandle->CancelHandle();
		WorkerPresentationLoadHandle.Reset();
	}
	StopWorkBuildMontage();
	bIsWorkingStructure = false;
	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &AIFUnitCharacter::HandleHealthChanged);
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollTransitionTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollFreezeTimerHandle);
		World->GetTimerManager().ClearTimer(RangedReleaseTimerHandle);
	}
	bIsRangedAttackPending = false;
	PendingRangedTarget.Reset();
	bIsPlanted = false;

	Super::EndPlay(EndPlayReason);
}

void AIFUnitCharacter::GetActorEyesViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	OutLocation = GetPawnViewLocation();
	OutRotation = GetActorRotation();
}

void AIFUnitCharacter::OnDeathStarted()
{
	bIsTacticalSelected = false;
	bSelectionRingDisplayEnabled = false;
	TacticalRingMode = EIFTacticalRingMode::None;
	RefreshTacticalRingVisual();

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		World->GetTimerManager().ClearTimer(RangedReleaseTimerHandle);
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->RefreshAllTeamNetRates();
		}
	}
	bIsRangedAttackPending = false;
	PendingRangedTarget.Reset();
	bIsPlanted = false;
	bIsWorkingStructure = false;
	StopWorkBuildMontage();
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

	if (IsValid(StaminaComponent))
	{
		StaminaComponent->StopContinuousDrain();
		StaminaComponent->SetComponentTickEnabled(false);
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement(); IsValid(Movement) && !Movement->IsFalling())
	{
		Movement->SetComponentTickEnabled(false);
	}

	// Stop, detach, and destroy the AIController immediately so corpses incur zero path-following cost.
	DetachFromSiegeCrew();
	AIFUnitAIController* const UnitAI = GetUnitController();
	AIFWorkerAIController* const WorkerAI = GetWorkerController();
	if (IsValid(UnitAI))
	{
		UnitAI->HandleUnitDied();
	}
	if (IsValid(WorkerAI))
	{
		WorkerAI->HandleWorkerDied();
	}

	DetachFromControllerPendingDestroy();

	if (IsValid(UnitAI))
	{
		UnitAI->Destroy();
	}
	if (IsValid(WorkerAI))
	{
		WorkerAI->Destroy();
	}

	const float RealLifeSpan = FMath::Clamp(CorpseLifeSpan, 4.f, 12.f);
	UWorld* const World = GetWorld();
	if (UIFUnitCrowdSubsystem* const Crowd = IsValid(World) ? World->GetSubsystem<UIFUnitCrowdSubsystem>() : nullptr;
		IsValid(Crowd))
	{
		Crowd->QueueCorpseCleanup(this, RealLifeSpan);
	}
	else
	{
		SetLifeSpan(RealLifeSpan);
	}

	if (bEnableRagdollDeath)
	{
		if (RagdollTransitionDelaySeconds > 0.f)
		{
			if (IsValid(World))
			{
				World->GetTimerManager().SetTimer(
					RagdollTransitionTimerHandle,
					this,
					&AIFUnitCharacter::ActivateRagdollDeath,
					RagdollTransitionDelaySeconds,
					false);
			}
		}
		else
		{
			ActivateRagdollDeath();
		}
	}
}

void AIFUnitCharacter::ActivateRagdollDeath()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollTransitionTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollFreezeTimerHandle);
		World->GetTimerManager().ClearTimer(RangedReleaseTimerHandle);
	}
	bIsRangedAttackPending = false;
	PendingRangedTarget.Reset();
	bIsPlanted = false;

	if (!IsDead())
	{
		return;
	}

	USkeletalMeshComponent* const MeshComp = GetMesh();
	UPhysicsAsset* const PhysAsset = IsValid(MeshComp) ? MeshComp->GetPhysicsAsset() : nullptr;
	if (!IsValid(MeshComp) || !IsValid(PhysAsset) || PhysAsset->SkeletalBodySetups.Num() == 0)
	{
		return;
	}

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Capsule->SetCanEverAffectNavigation(false);
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
		Movement->SetComponentTickEnabled(false);
	}

	if (UAnimInstance* const AnimInstance = MeshComp->GetAnimInstance())
	{
		AnimInstance->Montage_Stop(0.f);
	}

	MeshComp->bComponentUseFixedSkelBounds = false;

	auto ApplyRagdollCollision = [MeshComp]()
	{
		MeshComp->SetCustomNavigableGeometry(EHasCustomNavigableGeometry::No);
		MeshComp->SetCanEverAffectNavigation(false);
		MeshComp->SetCollisionObjectType(ECC_PhysicsBody);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		MeshComp->SetCollisionResponseToAllChannels(ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		MeshComp->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	};

	ApplyRagdollCollision();

	MeshComp->SetSimulatePhysics(true);
	MeshComp->SetAllBodiesSimulatePhysics(true);
	MeshComp->SetAllBodiesPhysicsBlendWeight(1.f);

	ApplyRagdollCollision();
	MeshComp->WakeAllRigidBodies();

	if (RagdollDeathImpulse > 0.f)
	{
		FVector ImpulseDir = GetLastDamageDirection().GetSafeNormal2D();
		if (ImpulseDir.IsNearlyZero())
		{
			ImpulseDir = (-GetActorForwardVector()).GetSafeNormal2D();
		}

		ImpulseDir = (ImpulseDir + FVector(0.f, 0.f, 0.25f)).GetSafeNormal();
		MeshComp->AddImpulse(ImpulseDir * RagdollDeathImpulse, NAME_None, true);
	}

	if (RagdollFreezeDelaySeconds > 0.f)
	{
		if (UWorld* const World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				RagdollFreezeTimerHandle,
				this,
				&AIFUnitCharacter::FreezeSettledRagdoll,
				RagdollFreezeDelaySeconds,
				false);
		}
	}
}

void AIFUnitCharacter::FreezeSettledRagdoll()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RagdollFreezeTimerHandle);
	}

	if (!IsDead())
	{
		return;
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->PutAllRigidBodiesToSleep();
		MeshComp->SetAllBodiesSimulatePhysics(false);
		MeshComp->SetSimulatePhysics(false);
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->bPauseAnims = true;
		MeshComp->SetComponentTickEnabled(false);
	}
}

void AIFUnitCharacter::OnDamagedByActor(AActor* InstigatorActor)
{
	if (AIFUnitAIController* const UnitAI = GetUnitController(); IsValid(UnitAI))
	{
		UnitAI->NotifyDamagedBy(InstigatorActor);
	}
}

void AIFUnitCharacter::SetDesiredMoveSpeed(float SpeedCmPerSec)
{
	UnscaledDesiredMoveSpeed = FMath::Max(SpeedCmPerSec, 50.f);
	const float EffectiveBase = (CohesiveMarchSpeedOverride > 0.f)
		? FMath::Min(UnscaledDesiredMoveSpeed, CohesiveMarchSpeedOverride)
		: UnscaledDesiredMoveSpeed;
	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		const float ClampedSpeed = FMath::Max(
			EffectiveBase * GetTeamMoveSpeedMultiplier() * GetSlowTerrainSpeedMultiplier() * GetFormationMoveSpeedMultiplier(),
			50.f);
		if (!FMath::IsNearlyEqual(Movement->MaxWalkSpeed, ClampedSpeed, 1.f))
		{
			Movement->MaxWalkSpeed = ClampedSpeed;
		}
	}
}

void AIFUnitCharacter::SetActiveFormation(EIFTacticalFormationType NewFormation)
{
	if (ActiveFormationType != NewFormation)
	{
		ActiveFormationType = NewFormation;
		SetDesiredMoveSpeed(UnscaledDesiredMoveSpeed);
	}
}

float AIFUnitCharacter::GetFormationDamageDealtMultiplier() const
{
	return IsWorkerUnit() ? 1.f : FIFFormationModifiers::GetForFormation(ActiveFormationType).DamageDealtMultiplier;
}

float AIFUnitCharacter::GetFormationDamageTakenMultiplier() const
{
	return IsWorkerUnit() ? 1.f : FIFFormationModifiers::GetForFormation(ActiveFormationType).DamageTakenMultiplier;
}

float AIFUnitCharacter::GetFormationMoveSpeedMultiplier() const
{
	return IsWorkerUnit() ? 1.f : FIFFormationModifiers::GetForFormation(ActiveFormationType).MoveSpeedMultiplier;
}

void AIFUnitCharacter::SetCohesiveMarchSpeedOverride(float SpeedCmPerSec)
{
	CohesiveMarchSpeedOverride = FMath::Max(SpeedCmPerSec, 0.f);
	SetDesiredMoveSpeed(UnscaledDesiredMoveSpeed);
}

void AIFUnitCharacter::ClearCohesiveMarchSpeedOverride()
{
	if (CohesiveMarchSpeedOverride > 0.f)
	{
		CohesiveMarchSpeedOverride = 0.f;
		SetDesiredMoveSpeed(UnscaledDesiredMoveSpeed);
	}
}

void AIFUnitCharacter::HandleTeamStarvationStateChanged(bool)
{
	SetDesiredMoveSpeed(UnscaledDesiredMoveSpeed);
}

AIFUnitAIController* AIFUnitCharacter::GetUnitController() const
{
	return Cast<AIFUnitAIController>(GetController());
}

AIFWorkerAIController* AIFUnitCharacter::GetWorkerController() const
{
	return Cast<AIFWorkerAIController>(GetController());
}

AIFSiegeEngineAIController* AIFUnitCharacter::GetSiegeEngineController() const
{
	return Cast<AIFSiegeEngineAIController>(GetController());
}

void AIFUnitCharacter::SetAssignedSiegeCrew(UIFSiegeCrewComponent* CrewComp)
{
	AssignedSiegeCrew = CrewComp;
}

void AIFUnitCharacter::DetachFromSiegeCrew()
{
	if (UIFSiegeCrewComponent* const CrewComp = AssignedSiegeCrew.Get())
	{
		AssignedSiegeCrew.Reset();
		CrewComp->RemoveCrewUnit(this);
	}
}

float AIFUnitCharacter::GetEffectiveAttackRange(const AActor* Target) const
{
	if (IsRangedUnit())
	{
		return FMath::Max(AttackRange, 0.f);
	}
	const float SelfRadius = GetSimpleCollisionRadius();
	if (Cast<AIFStructure>(Target) || Cast<AIFSiegeEngine>(Target))
	{
		// Structure and siege engine distances are measured to their outer surface, so skip target radius.
		return FMath::Max(AttackRange, 0.f) + SelfRadius;
	}

	const float TargetRadius = IsValid(Target) ? Target->GetSimpleCollisionRadius() : 0.f;
	return FMath::Max(AttackRange, 0.f) + SelfRadius + TargetRadius;
}

float AIFUnitCharacter::GetMaxMeleeEngagementRange(const AActor* Target) const
{
	return GetEffectiveAttackRange(Target) + FMath::Max(AttackRangeBuffer, 0.f);
}

void AIFUnitCharacter::NotifyHit(UPrimitiveComponent* MyComp, AActor* Other, UPrimitiveComponent* OtherComp,
	bool bSelfMoved, FVector HitLocation, FVector HitNormal, FVector NormalImpulse, const FHitResult& Hit)
{
	Super::NotifyHit(MyComp, Other, OtherComp, bSelfMoved, HitLocation, HitNormal, NormalImpulse, Hit);
	if (bSelfMoved || MyComp != GetCapsuleComponent() || IsDead() || Hit.bStartPenetrating)
	{
		return;
	}
	AIFBaseCharacter* Traveller = Cast<AIFBaseCharacter>(Other);
	if (IsValid(Traveller) && OtherComp == Traveller->GetCapsuleComponent() && Traveller->IsAlive() && IFTeamUtils::AreFriendly(this, Traveller))
	{
		if (AIFUnitAIController* AI = GetUnitController())
		{
			AI->NotifyFriendlyBlocked(Traveller);
		}
	}
}

float AIFUnitCharacter::GetMinAttackRange() const
{
	constexpr float DefaultSiegeMinRange = 375.f;
	if (IsRangedUnit() && RangedAttackConfig.MinRange > 0.f)
	{
		return RangedAttackConfig.MinRange;
	}
	return IsSiegeUnit() ? DefaultSiegeMinRange : 0.f;
}

float AIFUnitCharacter::GetHorizontalDistanceToTarget(const AActor* Target) const
{
	if (!IsValid(Target))
	{
		return TNumericLimits<float>::Max();
	}

	if (const AIFStructure* const Structure = Cast<AIFStructure>(Target))
	{
		return Structure->GetHorizontalSurfaceDistance(GetActorLocation());
	}
	if (const AIFSiegeEngine* const SiegeEngine = Cast<AIFSiegeEngine>(Target))
	{
		return SiegeEngine->GetHorizontalSurfaceDistance(GetActorLocation());
	}

	return FVector::Dist2D(GetActorLocation(), Target->GetActorLocation());
}

bool AIFUnitCharacter::IsTargetWithinAttackRange(const AActor* Target, bool bAllowMeleeHoldBuffer) const
{
	if (!IsValid(Target))
	{
		return false;
	}

	const float MaxHorizRange = bAllowMeleeHoldBuffer && !IsRangedUnit() ? GetMaxMeleeEngagementRange(Target) : GetEffectiveAttackRange(Target);
	const float Distance = GetHorizontalDistanceToTarget(Target);
	if (Distance < GetMinAttackRange() || Distance > MaxHorizRange)
	{
		return false;
	}

	const float SelfZ = GetActorLocation().Z;
	const float AllowedVerticalDelta = IsRangedUnit() ? 450.f : MaxMeleeVerticalDistance;
	if (const AIFStructure* const Structure = Cast<AIFStructure>(Target))
	{
		const FVector SurfacePoint3D = Structure->GetClosestSurfacePoint(GetActorLocation());
		return FMath::Abs(SurfacePoint3D.Z - SelfZ) <= AllowedVerticalDelta;
	}

	return FMath::Abs(Target->GetActorLocation().Z - SelfZ) <= AllowedVerticalDelta;
}

bool AIFUnitCharacter::IsTargetTooCloseForAttack(const AActor* Target) const
{
	return IsValid(Target) && GetHorizontalDistanceToTarget(Target) < GetMinAttackRange();
}

FVector AIFUnitCharacter::GetRangedMuzzleLocation() const
{
	if (const USkeletalMeshComponent* const SkelMesh = GetMesh();
		IsValid(SkelMesh) && !RangedAttackConfig.MuzzleSocketName.IsNone() && SkelMesh->DoesSocketExist(RangedAttackConfig.MuzzleSocketName))
	{
		return SkelMesh->GetSocketLocation(RangedAttackConfig.MuzzleSocketName);
	}

	return GetActorTransform().TransformPosition(RangedAttackConfig.MuzzleFallbackOffset);
}

bool AIFUnitCharacter::HasLineOfSightToTarget(const AActor* Target) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsValid(Target))
	{
		return false;
	}

	// High-arc mortar artillery (Siege) fires over walls and obstacles without needing direct horizontal LOS.
	if (RangedAttackConfig.bUseHighArcTrajectory || IsSiegeUnit())
	{
		return true;
	}

	const FVector MuzzleLoc = GetRangedMuzzleLocation();
	FVector AimPoint = Target->GetActorLocation();
	if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
	{
		AimPoint = StructTarget->GetProjectileAimPoint(MuzzleLoc);
	}
	else if (const AIFSiegeEngine* const SiegeTarget = Cast<AIFSiegeEngine>(Target))
	{
		AimPoint = SiegeTarget->GetClosestSurfacePoint2D(MuzzleLoc) + FVector(0.f, 0.f, 120.f);
	}

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFUnitRangedLOS), false);
	TraceParams.AddIgnoredActor(this);
	TraceParams.AddIgnoredActor(Target);

	FHitResult Hit;
	return !World->SweepSingleByChannel(
		Hit,
		MuzzleLoc,
		AimPoint,
		FQuat::Identity,
		ECC_Visibility,
		FCollisionShape::MakeSphere(10.f),
		TraceParams);
}

bool AIFUnitCharacter::CanStartRangedAttack() const
{
	const UWorld* const World = GetWorld();
	if (!IsRangedUnit() || IsDead() || bIsRangedAttackPending || !IsValid(World))
	{
		return false;
	}

	if (const UIFCombatComponent* const Combat = GetCombatComponent(); IsValid(Combat) && Combat->IsMovementLocked())
	{
		return false;
	}

	return World->GetTimeSeconds() >= NextRangedFireAllowedTime;
}

bool AIFUnitCharacter::TryStartRangedAttack(AActor* Target)
{
	UWorld* const World = GetWorld();
	if (!CanStartRangedAttack() || !UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target)
		|| !IsTargetWithinAttackRange(Target))
	{
		return false;
	}
	if (!IsSiegeUnit() && !RangedAttackConfig.bUseHighArcTrajectory && !HasLineOfSightToTarget(Target))
	{
		return false;
	}

	NextRangedFireAllowedTime = World->GetTimeSeconds() + FMath::Max(0.2f, RangedAttackConfig.FireIntervalSeconds);
	PendingRangedTarget = Target;
	bIsRangedAttackPending = true;
	NotifyCombatReveal();

	// Play natural alternating fire montage when authored on the unit Blueprint.
	if (!RangedAttackConfig.FireMontages.IsEmpty())
	{
		const int32 MontageIdx = NextFireMontageIndex % RangedAttackConfig.FireMontages.Num();
		++NextFireMontageIndex;

		UAnimMontage* const Montage = RangedAttackConfig.FireMontages[MontageIdx].Get();
		if (IsValid(Montage))
		{
			if (UAnimInstance* const AnimInst = IsValid(GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr)
			{
				AnimInst->Montage_Play(Montage, 1.f);
			}
		}
	}

	const float ReleaseDelay = FMath::Max(0.f, RangedAttackConfig.FireReleaseDelaySeconds);
	if (ReleaseDelay <= KINDA_SMALL_NUMBER)
	{
		ExecutePendingRangedRelease();
	}
	else
	{
		World->GetTimerManager().SetTimer(
			RangedReleaseTimerHandle,
			this,
			&AIFUnitCharacter::ExecutePendingRangedRelease,
			ReleaseDelay,
			false);
	}

	return true;
}

void AIFUnitCharacter::CancelPendingRangedAttack()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RangedReleaseTimerHandle);
	}
	bIsRangedAttackPending = false;
	PendingRangedTarget.Reset();

	if (UAnimInstance* const AnimInst = IsValid(GetMesh()) ? GetMesh()->GetAnimInstance() : nullptr)
	{
		if (UAnimMontage* const ActiveMontage = AnimInst->GetCurrentActiveMontage(); IsValid(ActiveMontage))
		{
			for (const TSoftObjectPtr<UAnimMontage>& FireMontage : RangedAttackConfig.FireMontages)
			{
				if (FireMontage.Get() == ActiveMontage)
				{
					AnimInst->Montage_Stop(0.15f, ActiveMontage);
					break;
				}
			}
		}
	}
}

void AIFUnitCharacter::ExecutePendingRangedRelease()
{
	bIsRangedAttackPending = false;

	UWorld* const World = GetWorld();
	AActor* const Target = PendingRangedTarget.Get();
	PendingRangedTarget.Reset();

	if (!IsValid(World) || IsDead() || !IsValid(Target))
	{
		return;
	}
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(GetGenericTeamId(), Target) || !IsTargetWithinAttackRange(Target))
	{
		return;
	}
	if (!IsSiegeUnit() && !RangedAttackConfig.bUseHighArcTrajectory && !HasLineOfSightToTarget(Target))
	{
		return;
	}

	UIFProjectilePoolSubsystem* const Pool = World->GetSubsystem<UIFProjectilePoolSubsystem>();
	if (!IsValid(Pool))
	{
		return;
	}

	const bool bIsMortar = RangedAttackConfig.bUseHighArcTrajectory || IsSiegeUnit();
	const FVector MuzzleLoc = GetRangedMuzzleLocation();
	FVector AimPoint = Target->GetActorLocation() + (bIsMortar ? FVector(0.f, 0.f, 15.f) : FVector::ZeroVector);
	if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
	{
		AimPoint = StructTarget->GetProjectileAimPoint(MuzzleLoc) + (bIsMortar ? FVector(0.f, 0.f, 25.f) : FVector::ZeroVector);
	}
	else if (const AIFSiegeEngine* const SiegeTarget = Cast<AIFSiegeEngine>(Target))
	{
		AimPoint = SiegeTarget->GetClosestSurfacePoint2D(MuzzleLoc) + FVector(0.f, 0.f, 120.f);
	}

	const float Speed = FMath::Max(300.f, RangedAttackConfig.ProjectileSpeed);
	const float GravityScale = FMath::Max(0.f, RangedAttackConfig.ProjectileGravityScale);

	// Direct-fire units lead moving targets; slow mortar shells do not lead and can miss moving units.
	if (!bIsMortar && Cast<AIFStructure>(Target) == nullptr)
	{
		const float Dist = FVector::Dist(MuzzleLoc, AimPoint);
		const float LeadTime = FMath::Clamp(Dist / Speed, 0.f, 0.85f);
		FVector TargetVel = Target->GetVelocity();
		TargetVel.Z = FMath::Clamp(TargetVel.Z, -150.f, 150.f);
		AimPoint += TargetVel * LeadTime;
	}

	const float SplashRadius = FMath::Max(0.f, RangedAttackConfig.ImpactSplashRadiusCm);
	const float ScatterRadius = bIsMortar
		? FMath::Max3(RangedAttackConfig.ProjectileScatterRadiusCm, 155.f, SplashRadius * 1.25f + 20.f)
		: RangedAttackConfig.ProjectileScatterRadiusCm;
	if (ScatterRadius > 1.f)
	{
		const float AngleRad = FMath::FRandRange(0.f, 2.f * PI);
		const float RadiusCm = FMath::Sqrt(FMath::FRand()) * ScatterRadius;
		AimPoint.X += FMath::Cos(AngleRad) * RadiusCm;
		AimPoint.Y += FMath::Sin(AngleRad) * RadiusCm;
	}

	if (bIsMortar)
	{
		if (const ACharacter* const TargetCharacter = Cast<ACharacter>(Target))
		{
			AimPoint.Z = TargetCharacter->GetActorLocation().Z - TargetCharacter->GetSimpleCollisionHalfHeight();
			FHitResult GroundHit;
			// Scatter across the terrain around the target, including when it stands on a slope.
			if (World->LineTraceSingleByObjectType(GroundHit, AimPoint + FVector(0.f, 0.f, 120.f),
				AimPoint - FVector(0.f, 0.f, 240.f), FCollisionObjectQueryParams(ECC_WorldStatic)))
			{
				AimPoint.Z = GroundHit.ImpactPoint.Z;
			}
		}
	}

	FVector LaunchVelocity = FVector::ZeroVector;
	if (!AIFProjectile::ComputeBallisticLaunchVelocity(
		MuzzleLoc, AimPoint, Speed, GravityScale, World->GetGravityZ(), LaunchVelocity, bIsMortar))
	{
		return;
	}

	const FTransform SpawnTransform(LaunchVelocity.GetSafeNormal().Rotation(), MuzzleLoc);
	TSubclassOf<AIFProjectile> ProjClass = RangedAttackConfig.ProjectileClass;
	if (!IsValid(ProjClass))
	{
		ProjClass = AIFProjectile::StaticClass();
	}

	FIFProjectileInitParams Params;
	Params.OwnerActor = this;
	Params.InstigatorController = GetController();
	Params.TeamID = GetGenericTeamId();
	Params.BaseDamage = RangedAttackConfig.ProjectileDamage * GetFormationDamageDealtMultiplier();
	Params.StructureDamageMultiplier = RangedAttackConfig.StructureDamageMultiplier;
	Params.SplashRadiusCm = SplashRadius;
	Params.LaunchVelocity = LaunchVelocity;
	Params.GravityScale = GravityScale;
	Params.VisualScaleOverride = RangedAttackConfig.ProjectileVisualScale;
	Params.MaxLifeSpanSeconds = bIsMortar ? 7.5f : ((GravityScale > 0.f) ? 4.5f : 2.5f);

	Pool->AcquireProjectile(ProjClass, SpawnTransform, Params);

	if (UParticleSystem* const MuzzleFX = RangedAttackConfig.MuzzleFlashVFX.Get())
	{
		FRotator FlashRotation = SpawnTransform.Rotator();
		if (bIsMortar && IsValid(GetMesh()) && GetMesh()->DoesSocketExist(RangedAttackConfig.MuzzleSocketName))
		{
			// The flash follows the barrel; the shell follows the independently solved mortar arc.
			FlashRotation = GetMesh()->GetSocketRotation(RangedAttackConfig.MuzzleSocketName);
		}
		UCascadeFunctionLibrary::SpawnEmitterAtLocation(World, MuzzleFX, MuzzleLoc, FlashRotation,
			FVector(FMath::Max(0.1f, RangedAttackConfig.MuzzleFlashScale)), true, EPSCPoolMethod::AutoRelease);
	}
}

void AIFUnitCharacter::SetWorkingStructure(bool bWorking)
{
	if (bIsWorkingStructure == bWorking)
	{
		return;
	}

	bIsWorkingStructure = bWorking;
	if (bWorking && IsAlive())
	{
		EnsureWorkBuildMontagePlaying();
	}
	else
	{
		StopWorkBuildMontage();
	}
}

void AIFUnitCharacter::EnsureWorkBuildMontagePlaying()
{
	if (!IsWorkerUnit() || !bIsWorkingStructure || IsDead())
	{
		return;
	}

	UAnimMontage* const WorkMontage = WorkerConfig.WorkBuildMontage.Get();
	USkeletalMeshComponent* const MeshComp = GetMesh();
	UAnimInstance* const AnimInst = IsValid(MeshComp) ? MeshComp->GetAnimInstance() : nullptr;
	if (!IsValid(WorkMontage) || !IsValid(AnimInst) || AnimInst->IsAnyMontagePlaying())
	{
		return;
	}

	AnimInst->Montage_Play(WorkMontage, FMath::Max(0.1f, WorkerConfig.WorkBuildPlayRate));
}

void AIFUnitCharacter::StopWorkBuildMontage()
{
	UAnimMontage* const WorkMontage = WorkerConfig.WorkBuildMontage.Get();
	USkeletalMeshComponent* const MeshComp = GetMesh();
	UAnimInstance* const AnimInst = IsValid(MeshComp) ? MeshComp->GetAnimInstance() : nullptr;
	if (IsValid(AnimInst) && IsValid(WorkMontage) && AnimInst->Montage_IsPlaying(WorkMontage))
	{
		AnimInst->Montage_Stop(FMath::Max(0.f, WorkerConfig.WorkMontageBlendOutSeconds), WorkMontage);
	}
}

void AIFUnitCharacter::AttachWorkToolMesh(UStaticMesh* ToolMesh)
{
	if (!IsWorkerUnit() || !IsValid(ToolMesh) || IsValid(WorkToolComponent))
	{
		return;
	}

	USkeletalMeshComponent* const MeshComp = GetMesh();
	if (!IsValid(MeshComp) || WorkerConfig.WorkToolSocketName.IsNone() || !MeshComp->DoesSocketExist(WorkerConfig.WorkToolSocketName))
	{
		return;
	}

	UStaticMeshComponent* const ToolComp = NewObject<UStaticMeshComponent>(this, TEXT("WorkerToolMesh"), RF_Transient);
	if (!IsValid(ToolComp))
	{
		return;
	}

	ToolComp->SetStaticMesh(ToolMesh);
	ToolComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	ToolComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ToolComp->SetGenerateOverlapEvents(false);
	ToolComp->SetCanEverAffectNavigation(false);
	ToolComp->SetReceivesDecals(false);
	ToolComp->SetupAttachment(MeshComp, WorkerConfig.WorkToolSocketName);
	ToolComp->RegisterComponent();
	WorkToolComponent = ToolComp;
}

void AIFUnitCharacter::SetTacticalSelected(bool bSelected, bool bShowRingNow)
{
	if (bSelected && GetGenericTeamId().GetId() != IFTeamIds::TeamA)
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

void AIFUnitCharacter::SetSelectionRingDisplayVisible(bool bVisible)
{
	bSelectionRingDisplayEnabled = bVisible;
	RefreshTacticalRingVisual();
	UpdateOverheadWidgetVisibility();
}

void AIFUnitCharacter::SetHostileTargetHighlighted(bool bHighlighted)
{
	if (bHighlighted && GetGenericTeamId().GetId() == IFTeamIds::TeamA)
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

void AIFUnitCharacter::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFUnitCharacter::UpdateOverheadWidgetVisibility()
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

	const UIFHealthComponent* const Health = GetHealthComponent();
	const bool bDamaged = IsValid(Health)
		&& (Health->GetCurrentHealth() < Health->GetMaxHealth() - KINDA_SMALL_NUMBER);
	const bool bHostileTargeted = (TacticalRingMode == EIFTacticalRingMode::HostileTarget);
	const bool bShouldShow = bDamaged || bHostileTargeted;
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
				&AIFUnitCharacter::RefreshOverheadWidgetCullState,
				Interval,
				true,
				InitialDelay);
		}
	}

	RefreshOverheadWidgetCullState();
}

void AIFUnitCharacter::RefreshOverheadWidgetCullState()
{
	if (!bOverheadWidgetLogicallyVisible || !IsAlive())
	{
		ApplyOverheadWidgetRenderState(false);
		return;
	}

	bool bShowNow = WasRecentlyRendered(0.35f);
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
				if (bShowNow)
				{
					// Screen-space UWidgetComponents ignore depth; hide overhead bars when solid walls/gates block sight.
					FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(OverheadBarLOS), false, this);
					if (const APawn* const ViewerPawn = PC->GetPawn())
					{
						TraceParams.AddIgnoredActor(ViewerPawn);
					}
					FCollisionObjectQueryParams ObjParams;
					ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
					ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
					FHitResult Hit;
					const FVector TargetHead = GetActorLocation() + FVector(0.f, 0.f, 100.f);
					if (World->LineTraceSingleByObjectType(Hit, CameraLoc, TargetHead, ObjParams, TraceParams))
					{
						bShowNow = false;
					}
				}
			}
		}
	}

	ApplyOverheadWidgetRenderState(bShowNow);
}

void AIFUnitCharacter::ApplyOverheadWidgetRenderState(bool bShowNow)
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

void AIFUnitCharacter::RefreshTacticalRingVisual()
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
		const bool bAllowed = (GetGenericTeamId().GetId() == IFTeamIds::TeamA) && bIsTacticalSelected && bSelectionRingDisplayEnabled;
		if (bAllowed && IsValid(SelectionRingMaterial))
		{
			SelectionRingComponent->SetDecalMaterial(SelectionRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
		return;
	}

	if (TacticalRingMode == EIFTacticalRingMode::HostileTarget)
	{
		const bool bAllowed = (GetGenericTeamId().GetId() != IFTeamIds::TeamA) && IsValid(HostileTargetRingMaterial);
		if (bAllowed)
		{
			SelectionRingComponent->SetDecalMaterial(HostileTargetRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
	}
}
