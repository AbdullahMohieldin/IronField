#include "Character/IFUnitCharacter.h"

#include "AI/IFUnitAIController.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Castle/IFStructure.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "TimerManager.h"
#include "UI/IFVitalBarsWidget.h"

AIFUnitCharacter::AIFUnitCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;

	AIControllerClass = AIFUnitAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	StaminaComponent = CreateDefaultSubobject<UIFStaminaComponent>(TEXT("Stamina"));
	StaminaComponent->ConfigureStaminaDefaults(60.f, 12.f, 1.2f);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		// 28 cm radius keeps a 4 cm clearance margin inside the 32 cm RecastNavMesh AgentRadius on gates and stairs.
		Capsule->InitCapsuleSize(28.f, 88.f);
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
		Movement->bRequestedMoveUseAcceleration = true;
		Movement->MaxWalkSpeed = DefaultMoveSpeed;
		Movement->MaxAcceleration = 2200.f;
		Movement->BrakingDecelerationWalking = 2200.f;
		Movement->GroundFriction = 8.f;

		Movement->bUseRVOAvoidance = false;
		Movement->bEnablePhysicsInteraction = false;
		Movement->bAlwaysCheckFloor = false;
		Movement->bComponentShouldUpdatePhysicsVolume = false;
		Movement->DefaultLandMovementMode = MOVE_NavWalking;
		Movement->SetWalkableFloorAngle(48.f);
		// Sweep during NavWalking so walls, closed gates, and enemy capsules still block cleanly.
		Movement->bSweepWhileNavWalking = true;
		Movement->NavMeshProjectionInterval = 0.05f;
		Movement->NavMeshProjectionInterpSpeed = 25.f;
		Movement->MaxSimulationTimeStep = 0.15f;
		Movement->MaxSimulationIterations = 4;
	}

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(GetRootComponent());
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetTickMode(ETickMode::Automatic);
	OverheadWidgetComponent->SetDrawSize(FVector2D(48.f, 6.f));
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, 118.f));
	OverheadWidgetComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);

	SelectionRingComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(GetRootComponent());
	SelectionRingComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SelectionRingComponent->SetGenerateOverlapEvents(false);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetCastShadow(false);
	SelectionRingComponent->bReceivesDecals = false;
	SelectionRingComponent->SetVisibility(false);
	UpdateSelectionRingTransform();

	SetGenericTeamId(FGenericTeamId(IFTeamIds::TeamB));
}

void AIFUnitCharacter::BeginPlay()
{
	Super::BeginPlay();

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
			RateParams->MaxEvalRateForInterpolation = 4;
			RateParams->BaseNonRenderedUpdateRate = 8;
		}
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->DefaultLandMovementMode = MOVE_NavWalking;
		Movement->bSweepWhileNavWalking = true;
		Movement->NavMeshProjectionInterval = 0.05f;
		Movement->NavMeshProjectionInterpSpeed = 25.f;
		if (Movement->MovementMode == MOVE_Walking)
		{
			Movement->SetMovementMode(MOVE_NavWalking);
		}
		Movement->MaxWalkSpeed = DefaultMoveSpeed;
		Movement->MaxAcceleration = 2200.f;
		Movement->BrakingDecelerationWalking = 2200.f;
		Movement->GroundFriction = 8.f;
		Movement->RotationRate = FRotator(0.f, 720.f, 0.f);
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
			OverheadWidget->SetHealthBarColor(
				(GetGenericTeamId().GetId() == IFTeamIds::TeamA) ? AllyHealthBarColor : EnemyHealthBarColor);
		}
	}
	UpdateOverheadWidgetVisibility();

	UpdateSelectionRingTransform();
	if (IsValid(SelectionRingComponent) && IsValid(SelectionRingMesh))
	{
		SelectionRingComponent->SetStaticMesh(SelectionRingMesh);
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
	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &AIFUnitCharacter::HandleHealthChanged);
	}

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OverheadCullTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollTransitionTimerHandle);
		World->GetTimerManager().ClearTimer(RagdollFreezeTimerHandle);
	}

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
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->RefreshAllTeamNetRates();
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
	AIFUnitAIController* const UnitAI = GetUnitController();
	if (IsValid(UnitAI))
	{
		UnitAI->HandleUnitDied();
	}

	DetachFromControllerPendingDestroy();

	if (IsValid(UnitAI))
	{
		UnitAI->Destroy();
	}

	if (CorpseLifeSpan > 0.f)
	{
		SetLifeSpan(CorpseLifeSpan);
	}

	if (bEnableRagdollDeath)
	{
		if (RagdollTransitionDelaySeconds > 0.f)
		{
			if (UWorld* const World = GetWorld())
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
	}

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
		MeshComp->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Ignore);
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
	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		const float ClampedSpeed = FMath::Max(SpeedCmPerSec, 50.f);
		if (!FMath::IsNearlyEqual(Movement->MaxWalkSpeed, ClampedSpeed, 1.f))
		{
			Movement->MaxWalkSpeed = ClampedSpeed;
		}
	}
}

AIFUnitAIController* AIFUnitCharacter::GetUnitController() const
{
	return Cast<AIFUnitAIController>(GetController());
}

float AIFUnitCharacter::GetEffectiveAttackRange(const AActor* Target) const
{
	const float SelfRadius = GetSimpleCollisionRadius();
	if (Cast<AIFStructure>(Target))
	{
		// Structure distance is already measured to the box surface, so skip target radius.
		return FMath::Max(AttackRange, 0.f) + SelfRadius;
	}

	const float TargetRadius = IsValid(Target) ? Target->GetSimpleCollisionRadius() : 0.f;
	return FMath::Max(AttackRange, 0.f) + SelfRadius + TargetRadius;
}

float AIFUnitCharacter::GetMaxMeleeEngagementRange(const AActor* Target) const
{
	return GetEffectiveAttackRange(Target) + FMath::Max(AttackRangeBuffer, 0.f);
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

	return FVector::Dist2D(GetActorLocation(), Target->GetActorLocation());
}

bool AIFUnitCharacter::IsTargetInMeleeReach(const AActor* Target, bool bAllowHoldBuffer) const
{
	if (!IsValid(Target))
	{
		return false;
	}

	const float MaxHorizRange = bAllowHoldBuffer ? GetMaxMeleeEngagementRange(Target) : GetEffectiveAttackRange(Target);
	if (GetHorizontalDistanceToTarget(Target) > MaxHorizRange)
	{
		return false;
	}

	const float SelfZ = GetActorLocation().Z;
	if (const AIFStructure* const Structure = Cast<AIFStructure>(Target))
	{
		const FVector SurfacePoint3D = Structure->GetClosestSurfacePoint(GetActorLocation());
		return FMath::Abs(SurfacePoint3D.Z - SelfZ) <= MaxMeleeVerticalDistance;
	}

	return FMath::Abs(Target->GetActorLocation().Z - SelfZ) <= MaxMeleeVerticalDistance;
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
	if (bShowNow && OverheadWidgetMaxDrawDistance > 0.f)
	{
		if (const UWorld* const World = GetWorld())
		{
			if (const APlayerController* const PC = World->GetFirstPlayerController(); IsValid(PC) && IsValid(PC->PlayerCameraManager))
			{
				const FVector CameraLoc = PC->PlayerCameraManager->GetCameraLocation();
				bShowNow = FVector::DistSquared(GetActorLocation(), CameraLoc) <= FMath::Square(OverheadWidgetMaxDrawDistance);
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
			SelectionRingComponent->SetMaterial(0, SelectionRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
		return;
	}

	if (TacticalRingMode == EIFTacticalRingMode::HostileTarget)
	{
		const bool bAllowed = (GetGenericTeamId().GetId() != IFTeamIds::TeamA) && IsValid(HostileTargetRingMaterial);
		if (bAllowed)
		{
			SelectionRingComponent->SetMaterial(0, HostileTargetRingMaterial);
		}
		SelectionRingComponent->SetVisibility(bAllowed);
	}
}

void AIFUnitCharacter::UpdateSelectionRingTransform()
{
	if (!IsValid(SelectionRingComponent))
	{
		return;
	}

	float CapsuleHalfHeight = 88.f;
	if (const UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		CapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	}

	SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, -(CapsuleHalfHeight - SelectionRingGroundClearance)));
}
