#include "Character/IFBaseCharacter.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFUnitCrowdSubsystem.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CascadeFunctionLibrary.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFCombatTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "TimerManager.h"

const FName AIFBaseCharacter::CombatComponentName(TEXT("Combat"));

AIFBaseCharacter::AIFBaseCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;

	HealthComponent = CreateDefaultSubobject<UIFHealthComponent>(TEXT("Health"));
	StaminaComponent = CreateDefaultSubobject<UIFStaminaComponent>(TEXT("Stamina"));
	CombatComponent = CreateOptionalDefaultSubobject<UIFCombatComponent>(CombatComponentName);

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		Capsule->SetCanEverAffectNavigation(false);
		Capsule->bDynamicObstacle = false;
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		MeshComp->SetCanEverAffectNavigation(false);
		// Invalidate VSM shadow cache pages every frame and expand bounds to cover extended sword/axe swing arcs.
		MeshComp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Always;
		MeshComp->SetBoundsScale(2.0f);
	}
}

bool AIFBaseCharacter::IsDead() const
{
	return bHasDied || (IsValid(HealthComponent) && HealthComponent->IsDead());
}

float AIFBaseCharacter::GetTeamMoveSpeedMultiplier() const
{
	if (const UWorld* const World = GetWorld())
	{
		if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			return Economy->GetMoveSpeedMultiplier(TeamID.GetId());
		}
	}
	return 1.f;
}

void AIFBaseCharacter::EnterSlowTerrainVolume(const AActor* VolumeActor, float SpeedMultiplier)
{
	if (!IsValid(VolumeActor) || IsDead())
	{
		return;
	}
	const float ClampedMult = FMath::Clamp(SpeedMultiplier, 0.1f, 1.f);
	ActiveSlowTerrainVolumes.Add(VolumeActor, ClampedMult);
	HandleSlowTerrainMultiplierChanged();
}

void AIFBaseCharacter::LeaveSlowTerrainVolume(const AActor* VolumeActor)
{
	if (!VolumeActor)
	{
		return;
	}
	if (ActiveSlowTerrainVolumes.Remove(VolumeActor) > 0)
	{
		HandleSlowTerrainMultiplierChanged();
	}
}

void AIFBaseCharacter::ClearSlowTerrainVolumes()
{
	if (!ActiveSlowTerrainVolumes.IsEmpty())
	{
		ActiveSlowTerrainVolumes.Reset();
		HandleSlowTerrainMultiplierChanged();
	}
}

float AIFBaseCharacter::GetSlowTerrainSpeedMultiplier() const
{
	if (ActiveSlowTerrainVolumes.IsEmpty())
	{
		return 1.f;
	}

	float LowestMult = 1.f;
	for (auto It = ActiveSlowTerrainVolumes.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
			continue;
		}
		LowestMult = FMath::Min(LowestMult, It.Value());
	}
	return LowestMult;
}

void AIFBaseCharacter::EnterStealthForestZone(const AActor* ZoneActor)
{
	if (!IsValid(ZoneActor) || IsDead())
	{
		return;
	}
	ActiveStealthForestZones.FindOrAdd(ZoneActor) = 0u;
	RefreshStealthVisuals();
}

void AIFBaseCharacter::LeaveStealthForestZone(const AActor* ZoneActor)
{
	if (!ZoneActor)
	{
		return;
	}
	if (ActiveStealthForestZones.Remove(ZoneActor) > 0)
	{
		RefreshStealthVisuals();
	}
}

void AIFBaseCharacter::ClearStealthForestZones()
{
	ActiveStealthForestZones.Reset();
	CombatRevealEndTimeSeconds = -1.0;
	RefreshStealthVisuals();
}

void AIFBaseCharacter::SetStealthZoneProximityRevealMask(const AActor* ZoneActor, uint32 EnemyTeamMask)
{
	if (!IsValid(ZoneActor))
	{
		return;
	}
	if (uint32* const Existing = ActiveStealthForestZones.Find(ZoneActor))
	{
		*Existing = EnemyTeamMask;
	}
	RefreshStealthVisuals();
}

void AIFBaseCharacter::NotifyCombatReveal(float DurationSeconds)
{
	if (const UWorld* const World = GetWorld())
	{
		const double NewEnd = World->GetTimeSeconds() + static_cast<double>(FMath::Max(DurationSeconds, 0.5f));
		if (NewEnd > CombatRevealEndTimeSeconds)
		{
			CombatRevealEndTimeSeconds = NewEnd;
		}
	}
	RefreshStealthVisuals();
}

bool AIFBaseCharacter::IsHiddenFromTeam(FGenericTeamId ObservingTeam) const
{
	if (!IsAlive() || ActiveStealthForestZones.IsEmpty())
	{
		return false;
	}

	const uint8 ObserverRaw = ObservingTeam.GetId();
	if (ObserverRaw == TeamID.GetId() || ObserverRaw == IFTeamIds::Neutral || ObserverRaw >= 32)
	{
		return false;
	}

	if (const UWorld* const World = GetWorld())
	{
		if (CombatRevealEndTimeSeconds > 0.0 && World->GetTimeSeconds() < CombatRevealEndTimeSeconds)
		{
			return false;
		}
	}

	const uint32 ObserverBit = (1u << ObserverRaw);
	bool bHasValidZone = false;
	for (auto It = ActiveStealthForestZones.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
			continue;
		}
		bHasValidZone = true;
		if ((It.Value() & ObserverBit) != 0u)
		{
			return false;
		}
	}
	return bHasValidZone;
}

void AIFBaseCharacter::RefreshStealthVisuals()
{
	// Never hide the player's own TeamA units from the local player; hide ambushing enemy teams when stealthed from TeamA.
	const bool bShouldHide = (TeamID.GetId() != IFTeamIds::TeamA)
		&& IsHiddenFromTeam(FGenericTeamId(IFTeamIds::TeamA));
	if (bShouldHide != bIsVisuallyHiddenFromLocalPlayer)
	{
		bIsVisuallyHiddenFromLocalPlayer = bShouldHide;
		SetActorHiddenInGame(bShouldHide);
	}
}

void AIFBaseCharacter::SetGenericTeamId(const FGenericTeamId& InTeamID)
{
	TeamID = InTeamID;
	if (AAIController* const AIController = Cast<AAIController>(GetController()))
	{
		AIController->SetGenericTeamId(InTeamID);
	}
	ApplyTeamCollisionResponses();
	if (HasActorBegunPlay() && IsAlive())
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->RegisterCharacter(this);
			}
		}
	}
}

ETeamAttitude::Type AIFBaseCharacter::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::GetAttitudeTowards(this, &Other);
}

FVector AIFBaseCharacter::GetCrowdAgentLocation() const
{
	const UCharacterMovementComponent* const Movement = GetCharacterMovement();
	return IsValid(Movement) ? Movement->GetActorFeetLocation() : GetActorLocation();
}

FVector AIFBaseCharacter::GetCrowdAgentVelocity() const
{
	return GetVelocity();
}

void AIFBaseCharacter::GetCrowdAgentCollisions(float& CylinderRadius, float& CylinderHalfHeight) const
{
	if (const UCapsuleComponent* const Capsule = GetCapsuleComponent(); IsValid(Capsule))
	{
		Capsule->GetScaledCapsuleSize(CylinderRadius, CylinderHalfHeight);
	}
	else
	{
		CylinderRadius = 0.f;
		CylinderHalfHeight = 0.f;
	}
}

float AIFBaseCharacter::GetCrowdAgentMaxSpeed() const
{
	const UCharacterMovementComponent* const Movement = GetCharacterMovement();
	return IsValid(Movement) ? Movement->GetMaxSpeed() : 0.f;
}

void AIFBaseCharacter::BeginPlay()
{
	Super::BeginPlay();

	ApplyTeamCollisionResponses();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterCharacter(this);
		}
		if (UIFUnitCrowdSubsystem* const Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->RegisterCharacter(this);
		}
	}

	if (IsValid(HealthComponent))
	{
		HealthComponent->OnDeath.AddUniqueDynamic(this, &AIFBaseCharacter::HandleDeath);
	}
}

void AIFBaseCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearLocalHitstop();
	ActiveSlowTerrainVolumes.Reset();
	ActiveStealthForestZones.Reset();
	CombatRevealEndTimeSeconds = -1.0;

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnPresentationTimerHandle);
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCharacter(this);
		}
		if (UIFUnitCrowdSubsystem* const Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->UnregisterCharacter(this);
		}
	}

	if (IsValid(HealthComponent))
	{
		HealthComponent->OnDeath.RemoveDynamic(this, &AIFBaseCharacter::HandleDeath);
	}

	Super::EndPlay(EndPlayReason);
}

void AIFBaseCharacter::ApplyTeamCollisionResponses()
{
	if (bHasDied || IsDead())
	{
		return;
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		MeshComp->SetCanEverAffectNavigation(false);
		// Invalidate VSM shadow cache pages every frame and expand bounds to cover extended sword/axe swing arcs.
		MeshComp->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Always;
		MeshComp->SetBoundsScale(2.0f);
	}

	UCapsuleComponent* const Capsule = GetCapsuleComponent();
	if (!IsValid(Capsule))
	{
		return;
	}

	Capsule->SetCollisionObjectType(ECC_Pawn);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Capsule->SetGenerateOverlapEvents(true);
	Capsule->SetCanEverAffectNavigation(false);
	Capsule->bDynamicObstacle = false;

	Capsule->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Capsule->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Capsule->SetCollisionResponseToChannel(IFCollision::Damageable, ECR_Block);
	Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Capsule->CanCharacterStepUpOn = ECB_No;
	Capsule->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable, 0.f));
}

void AIFBaseCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	const UCharacterMovementComponent* const Movement = GetCharacterMovement();
	if (!IsValid(Movement))
	{
		return;
	}

	if (Movement->MovementMode == MOVE_Falling && PrevMovementMode != MOVE_Falling)
	{
		FallStartZ = GetActorLocation().Z;
		bTrackingFallStartZ = true;
	}
	else if (Movement->MovementMode != MOVE_Falling && PrevMovementMode != MOVE_Falling)
	{
		bTrackingFallStartZ = false;
	}
}

void AIFBaseCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	if (bTrackingFallStartZ && IsAlive() && IsValid(HealthComponent))
	{
		const float DropCm = FallStartZ - GetActorLocation().Z;
		if (DropCm > 360.f)
		{
			const float MaxHP = HealthComponent->GetMaxHealth();
			const float FallPct = (DropCm <= 450.f)
				? FMath::Lerp(0.05f, 0.20f, (DropCm - 360.f) / 90.f)
				: FMath::Lerp(0.20f, 0.70f, FMath::Clamp((DropCm - 450.f) / 450.f, 0.f, 1.f));
			const float RawFallDamage = MaxHP * FallPct;
			const float ClampedDamage = FMath::Min(RawFallDamage, FMath::Max(0.f, HealthComponent->GetCurrentHealth() - 1.f));
			if (ClampedDamage > 0.f)
			{
				HealthComponent->ApplyDamage(ClampedDamage, nullptr);
			}
		}
	}
	bTrackingFallStartZ = false;

	if (IsDead())
	{
		if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
		{
			Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Capsule->SetCanEverAffectNavigation(false);
		}
		if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
		{
			Movement->DisableMovement();
		}
	}
}

float AIFBaseCharacter::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (DamageAmount <= 0.f || !IsAlive())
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

	if (IsValid(CombatComponent) && CombatComponent->TryBlockIncomingDamage(DamageAmount, DamageCauser, EventInstigator))
	{
		return 0.f;
	}

	if (!IsValid(HealthComponent))
	{
		return 0.f;
	}

	AActor* InstigatorActor = IsValid(EventInstigator) ? static_cast<AActor*>(EventInstigator->GetPawn()) : nullptr;
	if (!IsValid(InstigatorActor) && IsValid(DamageCauser))
	{
		// Tower bolts pass the projectile as DamageCauser for directional hit-reacts; resolve OwningTower via Owner for retaliation aggro.
		if (AActor* const CauserOwner = DamageCauser->GetOwner(); IsValid(CauserOwner) && IFTeamUtils::AreHostile(this, CauserOwner))
		{
			InstigatorActor = CauserOwner;
		}
		else
		{
			InstigatorActor = DamageCauser;
		}
	}

	FVector PushDir = (IsValid(InstigatorActor) && InstigatorActor != this)
		? (GetActorLocation() - InstigatorActor->GetActorLocation()).GetSafeNormal2D()
		: FVector::ZeroVector;
	if (PushDir.IsNearlyZero())
	{
		PushDir = (-GetActorForwardVector()).GetSafeNormal2D();
	}
	LastDamageDirection = PushDir;

	const bool bIsHeavyStagger = DamageEvent.DamageTypeClass != nullptr
		&& DamageEvent.DamageTypeClass->IsChildOf(UIFHeavyMeleeDamageType::StaticClass());

	const float ModifiedDamage = DamageAmount * GetFormationDamageTakenMultiplier();
	Super::TakeDamage(ModifiedDamage, DamageEvent, EventInstigator, DamageCauser);
	const float ActualDamage = HealthComponent->ApplyDamage(ModifiedDamage, InstigatorActor);

	if (ActualDamage > 0.f)
	{
		if (const UWorld* const World = GetWorld())
		{
			if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
			{
				Registry->OnAnyCharacterDamaged.Broadcast(this, InstigatorActor, ActualDamage);
			}
		}

		if (IsAlive())
		{
			if (IsValid(CombatComponent))
			{
				CombatComponent->PlayDirectionalHitReact(DamageCauser, EventInstigator, bIsHeavyStagger);
			}
			if (IsValid(InstigatorActor))
			{
				OnDamagedByActor(InstigatorActor);
			}
		}
	}

	return ActualDamage;
}

void AIFBaseCharacter::HandleDeath(AActor*)
{
	if (bHasDied)
	{
		return;
	}
	bHasDied = true;
	bRespawnMovementLocked = false;

	ClearLocalHitstop();

	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnPresentationTimerHandle);
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->UnregisterCharacter(this);
		}
		if (UIFUnitCrowdSubsystem* const Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->UnregisterCharacter(this);
		}
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-Death] %s died."), *GetName());

	if (IsValid(CombatComponent))
	{
		CombatComponent->HandleOwnerDeath();
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		if (UAnimInstance* const AnimInstance = MeshComp->GetAnimInstance())
		{
			// Passing nullptr stops all active montages across every slot group (UpperBody, FullBody, HitReact).
			AnimInstance->Montage_Stop(DeathMontageBlendOutTime, nullptr);
		}
	}

	ClearSlowTerrainVolumes();
	ClearStealthForestZones();
	StopMovementForDeath();
	DisableCollisionForDeath();
	OnDeathStarted();
	OnCharacterDied.Broadcast(this);
}

void AIFBaseCharacter::StopMovementForDeath()
{
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	if (!IsValid(Movement))
	{
		return;
	}

	Movement->StopMovementImmediately();

	if (!Movement->IsFalling())
	{
		Movement->DisableMovement();
	}

	Movement->bUseControllerDesiredRotation = false;
	Movement->bOrientRotationToMovement = false;
}

void AIFBaseCharacter::DisableCollisionForDeath()
{
	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		const UCharacterMovementComponent* const Movement = GetCharacterMovement();
		const bool bStillFalling = IsValid(Movement) && Movement->IsFalling();

		// Keep WorldStatic blocking while airborne so Landed() can disable collision on the floor.
		Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
		Capsule->SetCanEverAffectNavigation(false);
		if (bStillFalling)
		{
			Capsule->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		}
		else
		{
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetCanEverAffectNavigation(false);
	}
}

void AIFBaseCharacter::RestoreAliveState()
{
	bHasDied = false;
	bRespawnMovementLocked = false;
	bTrackingFallStartZ = false;
	FallStartZ = 0.f;
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnPresentationTimerHandle);
	}
	ClearLocalHitstop();
	ClearSlowTerrainVolumes();
	ClearStealthForestZones();
	LastDamageDirection = FVector::ZeroVector;

	const AIFBaseCharacter* const DefaultChar = GetClass()->GetDefaultObject<AIFBaseCharacter>();

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		if (const UCapsuleComponent* const DefaultCapsule = DefaultChar ? DefaultChar->GetCapsuleComponent() : nullptr)
		{
			Capsule->SetCollisionProfileName(DefaultCapsule->GetCollisionProfileName());
			Capsule->SetCollisionResponseToChannels(DefaultCapsule->GetCollisionResponseToChannels());
			Capsule->SetCollisionEnabled(DefaultCapsule->GetCollisionEnabled());
			Capsule->SetCanEverAffectNavigation(DefaultCapsule->CanEverAffectNavigation());
		}
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		if (const USkeletalMeshComponent* const DefaultMesh = DefaultChar ? DefaultChar->GetMesh() : nullptr)
		{
			MeshComp->SetCollisionProfileName(DefaultMesh->GetCollisionProfileName());
			MeshComp->SetCollisionObjectType(DefaultMesh->GetCollisionObjectType());
			MeshComp->SetCollisionResponseToChannels(DefaultMesh->GetCollisionResponseToChannels());
			// SetCollisionProfileName resets CollisionEnabled, so reapply the CDO mode after it.
			MeshComp->SetCollisionEnabled(DefaultMesh->GetCollisionEnabled());
			MeshComp->SetCanEverAffectNavigation(DefaultMesh->CanEverAffectNavigation());
		}
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->SetMovementMode(MOVE_Walking);
		Movement->FindFloor(GetActorLocation(), Movement->CurrentFloor, false);
		if (const UCharacterMovementComponent* const DefaultMovement = DefaultChar ? DefaultChar->GetCharacterMovement() : nullptr)
		{
			Movement->bOrientRotationToMovement = DefaultMovement->bOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = DefaultMovement->bUseControllerDesiredRotation;
		}
	}

	// Re-apply runtime capsule collision responses after restoring CDO defaults.
	ApplyTeamCollisionResponses();

	if (UWorld* const World = GetWorld())
	{
		if (UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->RegisterCharacter(this);
		}
		if (UIFUnitCrowdSubsystem* const Crowd = World->GetSubsystem<UIFUnitCrowdSubsystem>())
		{
			Crowd->RegisterCharacter(this);
		}
	}
}

void AIFBaseCharacter::PlayRespawnPresentation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	World->GetTimerManager().ClearTimer(RespawnPresentationTimerHandle);

	if (bLockMovementDuringRespawnMontage && IsValid(RespawnMontage))
	{
		if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
			bRespawnMovementLocked = true;
		}
	}

	if (RespawnPresentationDelaySeconds > KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().SetTimer(
			RespawnPresentationTimerHandle,
			this,
			&AIFBaseCharacter::ExecuteRespawnPresentation,
			RespawnPresentationDelaySeconds,
			false);
	}
	else
	{
		ExecuteRespawnPresentation();
	}
}

void AIFBaseCharacter::ExecuteRespawnPresentation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || IsDead())
	{
		return;
	}

	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	const FVector FeetLocation = IsValid(Movement) ? Movement->GetActorFeetLocation() : GetActorLocation();
	const FRotator SpawnRotation(0.f, GetActorRotation().Yaw, 0.f);

	if (IsValid(RespawnNiagaraVFX))
	{
		if (UNiagaraComponent* const Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World, RespawnNiagaraVFX, FeetLocation, SpawnRotation, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease))
		{
			const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(World);
			const FIFFactionConfig* const Config = IsValid(Registry) ? Registry->FindFactionConfig(TeamID.GetId()) : nullptr;
			if (Config && !RespawnVFXColorParameter.IsNone())
			{
				Effect->SetColorParameter(RespawnVFXColorParameter, Config->EnergyAccentColor);
			}
		}
	}
	else if (IsValid(RespawnCascadeVFX))
	{
		UCascadeFunctionLibrary::SpawnEmitterAtLocation(World, RespawnCascadeVFX, FeetLocation, SpawnRotation, true);
	}

	if (!IsValid(RespawnMontage))
	{
		HandleRespawnMontageBlendingOut(nullptr, true);
		return;
	}
	USkeletalMeshComponent* const MeshComp = GetMesh();
	UAnimInstance* const AnimInstance = IsValid(MeshComp) ? MeshComp->GetAnimInstance() : nullptr;
	if (!IsValid(AnimInstance) || AnimInstance->Montage_Play(RespawnMontage, 1.f) <= 0.f)
	{
		HandleRespawnMontageBlendingOut(nullptr, true);
		return;
	}

	if (bRespawnMovementLocked)
	{
		FOnMontageBlendingOutStarted BlendingOutDelegate;
		BlendingOutDelegate.BindUObject(this, &AIFBaseCharacter::HandleRespawnMontageBlendingOut);
		AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, RespawnMontage);
	}
}

void AIFBaseCharacter::HandleRespawnMontageBlendingOut(UAnimMontage*, bool)
{
	if (!bRespawnMovementLocked)
	{
		return;
	}
	bRespawnMovementLocked = false;

	if (IsDead())
	{
		return;
	}
	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->SetMovementMode(MOVE_Walking);
	}
}

void AIFBaseCharacter::ApplyLocalHitstop(float DurationSeconds, float TimeDilation)
{
	if (DurationSeconds <= 0.f || !IsAlive())
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	// Per-actor dilation freezes only the attacker and victim without slowing global world time.
	CustomTimeDilation = FMath::Clamp(TimeDilation, 0.01f, 1.f);
	bInLocalHitstop = true;
	World->GetTimerManager().SetTimer(HitstopTimerHandle, this, &AIFBaseCharacter::ClearLocalHitstop, DurationSeconds, false);
}

void AIFBaseCharacter::ClearLocalHitstop()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitstopTimerHandle);
	}

	if (bInLocalHitstop)
	{
		bInLocalHitstop = false;
		CustomTimeDilation = 1.f;
	}
}
