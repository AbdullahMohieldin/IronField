#include "Combat/IFProjectile.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFProjectilePoolSubsystem.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Siege/IFSiegeEngine.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "CascadeFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

namespace IFProjectileInternal
{
	const FVector PoolParkLocation(0.f, 0.f, -50000.f);
}

AIFProjectile::AIFProjectile()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	CollisionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionSphere"));
	CollisionSphere->InitSphereRadius(18.f);
	CollisionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CollisionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionSphere->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(IFCollision::Damageable, ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionSphere->SetGenerateOverlapEvents(true);
	CollisionSphere->SetCanEverAffectNavigation(false);
	SetRootComponent(CollisionSphere);

	ProjectileMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ProjectileMesh"));
	ProjectileMesh->SetupAttachment(CollisionSphere);
	ProjectileMesh->SetRelativeScale3D(DefaultMeshScale);
	ProjectileMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	ProjectileMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ProjectileMesh->SetCanEverAffectNavigation(false);
	ProjectileMesh->SetCastShadow(false);

	TrailEffectComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("TrailEffect"));
	TrailEffectComponent->SetupAttachment(CollisionSphere);
	TrailEffectComponent->SetAutoActivate(false);
	TrailEffectComponent->SetCanEverAffectNavigation(false);

	CascadeTrailComponent = CreateDefaultSubobject<UParticleSystemComponent>(TEXT("CascadeTrail"));
	CascadeTrailComponent->SetupAttachment(CollisionSphere);
	CascadeTrailComponent->bAutoActivate = false;
	CascadeTrailComponent->SetCanEverAffectNavigation(false);

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->SetAutoActivate(false);
	ProjectileMovement->InitialSpeed = ProjectileSpeed;
	ProjectileMovement->MaxSpeed = ProjectileSpeed;
	ProjectileMovement->ProjectileGravityScale = DefaultGravityScale;
	ProjectileMovement->bInitialVelocityInLocalSpace = false;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bShouldBounce = false;

	// Expiration is driven deterministically by LifeSpanTimerHandle -> ReleaseToPool().
	InitialLifeSpan = 0.f;
}

void AIFProjectile::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(ProjectileMesh))
	{
		DefaultMeshScale = ProjectileMesh->GetRelativeScale3D();
		DefaultBoltMaterial = ProjectileMesh->GetMaterial(0);
	}

	if (IsValid(CollisionSphere))
	{
		CollisionSphere->OnComponentBeginOverlap.AddUniqueDynamic(this, &AIFProjectile::HandleSphereOverlap);
		CollisionSphere->OnComponentHit.AddUniqueDynamic(this, &AIFProjectile::HandleSphereHit);
	}
}

void AIFProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(CollisionSphere))
	{
		CollisionSphere->OnComponentBeginOverlap.RemoveDynamic(this, &AIFProjectile::HandleSphereOverlap);
		CollisionSphere->OnComponentHit.RemoveDynamic(this, &AIFProjectile::HandleSphereHit);
	}
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LifeSpanTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

bool AIFProjectile::ComputeBallisticLaunchVelocity(
	const FVector& Start,
	const FVector& Target,
	float SpeedCmPerSec,
	float GravityScale,
	float WorldGravityZ,
	FVector& OutVelocity,
	bool bUseHighArc)
{
	OutVelocity = FVector::ZeroVector;
	const FVector Delta = Target - Start;
	if (Delta.ContainsNaN() || Delta.IsNearlyZero() || !FMath::IsFinite(SpeedCmPerSec)
		|| !FMath::IsFinite(GravityScale) || !FMath::IsFinite(WorldGravityZ))
	{
		return false;
	}

	const double Speed = FMath::Max(SpeedCmPerSec, 200.f);
	const double Gravity = -static_cast<double>(WorldGravityZ) * GravityScale;

	if (Gravity < 1.f)
	{
		OutVelocity = Delta.GetSafeNormal() * Speed;
		return true;
	}

	const FVector Delta2D(Delta.X, Delta.Y, 0.f);
	const double HorizDist = Delta2D.Size();
	if (HorizDist < 1.0)
	{
		return false;
	}

	double SpeedSquared = FMath::Square(Speed);
	if (bUseHighArc)
	{
		// Treat the authored mortar speed as a floor. At long range or uphill, add only enough
		// speed to reach the scattered aim point with a distinct high-arc solution.
		const double MinimumSpeedSquared = Gravity * (Delta.Size() + Delta.Z);
		SpeedSquared = FMath::Max(SpeedSquared, MinimumSpeedSquared * 1.08);
	}

	const double Discriminant = FMath::Square(SpeedSquared)
		- Gravity * (Gravity * FMath::Square(HorizDist) + 2.0 * Delta.Z * SpeedSquared);
	if (!FMath::IsFinite(Discriminant) || Discriminant < 0.0)
	{
		return false;
	}

	const double Root = FMath::Sqrt(Discriminant);
	const double TanAngle = (SpeedSquared + (bUseHighArc ? Root : -Root)) / (Gravity * HorizDist);
	const double HorizontalSpeed = FMath::Sqrt(SpeedSquared / (1.0 + FMath::Square(TanAngle)));
	const FVector Velocity = Delta2D * (HorizontalSpeed / HorizDist) + FVector(0.0, 0.0, HorizontalSpeed * TanAngle);
	if (Velocity.ContainsNaN() || Velocity.IsNearlyZero())
	{
		return false;
	}
	OutVelocity = Velocity;
	return true;
}

void AIFProjectile::ActivateFromPool(const FTransform& SpawnTransform, const FIFProjectileInitParams& Params)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	World->GetTimerManager().ClearTimer(LifeSpanTimerHandle);

	bInPool = false;
	bHasImpacted = false;
	FiringOwner = Params.OwnerActor;
	FiringInstigatorController = Params.InstigatorController;
	TeamID = Params.TeamID;
	SetOwner(Params.OwnerActor);
	SetInstigator(Cast<APawn>(Params.OwnerActor));

	float EffectiveDamage = FMath::Max(0.f, Params.BaseDamage);
	if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>(); IsValid(Economy))
	{
		EffectiveDamage *= Economy->GetCombatDamageMultiplier(TeamID.GetId());
	}
	Damage = EffectiveDamage;
	StructureDamageMultiplier = FMath::Max(0.1f, Params.StructureDamageMultiplier);
	SplashRadiusCm = FMath::Max(0.f, Params.SplashRadiusCm);

	// Teleport to muzzle before activating trails so ribbons never streak from the pool park location.
	const FVector LaunchVel = !Params.LaunchVelocity.IsNearlyZero()
		? Params.LaunchVelocity : SpawnTransform.GetRotation().GetForwardVector() * ProjectileSpeed;
	FTransform LaunchTransform = SpawnTransform;
	LaunchTransform.SetRotation(LaunchVel.ToOrientationQuat());
	SetActorTransform(LaunchTransform, false, nullptr, ETeleportType::TeleportPhysics);

	if (IsValid(ProjectileMesh))
	{
		const FVector DesiredScale = !Params.VisualScaleOverride.IsNearlyZero()
			? Params.VisualScaleOverride
			: DefaultMeshScale;
		ProjectileMesh->SetRelativeScale3D(DesiredScale);
	}

	// Rebuild collision ignores via CombatantRegistry to avoid world actor iteration.
	if (IsValid(CollisionSphere))
	{
		CollisionSphere->ClearMoveIgnoreActors();
		if (IsValid(Params.OwnerActor))
		{
			CollisionSphere->IgnoreActorWhenMoving(Params.OwnerActor, true);
		}
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
			IsValid(Registry))
		{
			TArray<AIFStructure*> FriendlyStructures;
			Registry->GetStructuresForTeam(TeamID, FriendlyStructures);
			for (AIFStructure* const Struct : FriendlyStructures)
			{
				if (IsValid(Struct))
				{
					CollisionSphere->IgnoreActorWhenMoving(Struct, true);
				}
			}
		}
		CollisionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		CollisionSphere->SetGenerateOverlapEvents(true);
	}
	if (bInPool || bHasImpacted)
	{
		// Enabling a sphere already touching a target can release this shot synchronously.
		return;
	}

	if (IsValid(ProjectileMovement))
	{
		const float LaunchSpeed = LaunchVel.Size();
		ProjectileMovement->SetUpdatedComponent(CollisionSphere);
		ProjectileMovement->ResetInterpolation();
		ProjectileMovement->bRotationFollowsVelocity = true;
		ProjectileMovement->bRotationRemainsVertical = false;
		ProjectileMovement->ProjectileGravityScale = (Params.GravityScale >= 0.f) ? Params.GravityScale : DefaultGravityScale;
		ProjectileMovement->InitialSpeed = LaunchSpeed;
		// Capping a ballistic shell's descent would invalidate the launch solution.
		ProjectileMovement->MaxSpeed = ProjectileMovement->ProjectileGravityScale > 0.f ? 0.f : LaunchSpeed;
		ProjectileMovement->Velocity = LaunchVel;
		ProjectileMovement->Activate(true);
	}

	SetActorHiddenInGame(false);
	ApplyProjectileVisuals();

	const float LifeTime = (Params.MaxLifeSpanSeconds > 0.f) ? Params.MaxLifeSpanSeconds : MaxLifeSpanSeconds;
	World->GetTimerManager().SetTimer(
		LifeSpanTimerHandle,
		this,
		&AIFProjectile::HandleLifeSpanExpired,
		FMath::Max(0.2f, LifeTime),
		false);
}

void AIFProjectile::ReleaseToPool()
{
	if (bInPool)
	{
		return;
	}

	bInPool = true;
	bHasImpacted = true;

	UWorld* const World = GetWorld();
	if (IsValid(World))
	{
		World->GetTimerManager().ClearTimer(LifeSpanTimerHandle);
	}

	if (IsValid(ProjectileMovement))
	{
		ProjectileMovement->StopMovementImmediately();
		ProjectileMovement->Deactivate();
	}

	if (IsValid(CollisionSphere))
	{
		CollisionSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CollisionSphere->SetGenerateOverlapEvents(false);
		CollisionSphere->ClearMoveIgnoreActors();
	}

	if (IsValid(TrailEffectComponent))
	{
		TrailEffectComponent->DeactivateImmediate();
		TrailEffectComponent->SetAsset(nullptr);
	}
	if (IsValid(CascadeTrailComponent))
	{
		CascadeTrailComponent->DeactivateImmediate();
		CascadeTrailComponent->KillParticlesForced();
		// Tear down any ribbon endpoints before teleporting the recycled actor off-map.
		CascadeTrailComponent->SetTemplate(nullptr);
	}

	SetActorHiddenInGame(true);
	SetActorLocation(IFProjectileInternal::PoolParkLocation, false, nullptr, ETeleportType::TeleportPhysics);

	FiringOwner.Reset();
	FiringInstigatorController.Reset();
	TeamID = FGenericTeamId(IFTeamIds::Neutral);
	SetOwner(nullptr);
	SetInstigator(nullptr);

	if (bIsPoolManaged && IsValid(World))
	{
		if (UIFProjectilePoolSubsystem* const Pool = World->GetSubsystem<UIFProjectilePoolSubsystem>(); IsValid(Pool))
		{
			Pool->ReturnProjectile(this);
			return;
		}
	}

	Destroy();
}

void AIFProjectile::HandleLifeSpanExpired()
{
	ReleaseToPool();
}

void AIFProjectile::GatherProjectileAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const
{
	auto AddPath = [&OutAssetPaths](const auto& SoftPtr)
	{
		if (!SoftPtr.IsNull())
		{
			OutAssetPaths.AddUnique(SoftPtr.ToSoftObjectPath());
		}
	};
	for (const TPair<uint8, TSoftObjectPtr<UMaterialInterface>>& Pair : TeamBoltMaterials) { AddPath(Pair.Value); }
	for (const TPair<uint8, TSoftObjectPtr<UNiagaraSystem>>& Pair : TeamTrailNiagaraVFX) { AddPath(Pair.Value); }
	for (const TPair<uint8, TSoftObjectPtr<UNiagaraSystem>>& Pair : TeamImpactNiagaraVFX) { AddPath(Pair.Value); }
	for (const TPair<uint8, TSoftObjectPtr<UParticleSystem>>& Pair : TeamTrailCascadeVFX) { AddPath(Pair.Value); }
	for (const TPair<uint8, TSoftObjectPtr<UParticleSystem>>& Pair : TeamImpactCascadeVFX) { AddPath(Pair.Value); }
}

void AIFProjectile::ApplyProjectileVisuals()
{
	const uint8 RawTeamId = TeamID.GetId();
	const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld());
	const FIFFactionConfig* const FactionConfig = Registry ? &Registry->GetFactionConfig(RawTeamId) : nullptr;
	const FLinearColor BoltColor = FactionConfig ? FactionConfig->EnergyAccentColor : FLinearColor::White;

	if (IsValid(ProjectileMesh))
	{
		UMaterialInterface* ResolvedBoltMat = DefaultBoltMaterial;
		if (const TSoftObjectPtr<UMaterialInterface>* const OverrideMat = TeamBoltMaterials.Find(RawTeamId);
			OverrideMat && OverrideMat->IsValid())
		{
			ResolvedBoltMat = OverrideMat->Get();
		}
		else if (FactionConfig && IsValid(FactionConfig->ProjectileBoltMaterial))
		{
			ResolvedBoltMat = FactionConfig->ProjectileBoltMaterial;
		}

		if (IsValid(ResolvedBoltMat))
		{
			ProjectileMesh->SetMaterial(0, ResolvedBoltMat);
		}
	}

	UParticleSystem* CascadeTrailAsset = nullptr;
	if (const TSoftObjectPtr<UParticleSystem>* const OverrideCascade = TeamTrailCascadeVFX.Find(RawTeamId);
		OverrideCascade && OverrideCascade->IsValid())
	{
		CascadeTrailAsset = OverrideCascade->Get();
	}
	else if (FactionConfig && IsValid(FactionConfig->ProjectileTrailCascade))
	{
		CascadeTrailAsset = FactionConfig->ProjectileTrailCascade;
	}
	const bool bUseCascadeTrail = IsValid(CascadeTrailAsset) && IsValid(CascadeTrailComponent);

	if (IsValid(ProjectileMesh))
	{
		ProjectileMesh->SetVisibility(!(bUseCascadeTrail && bHideMeshWhenUsingCascadeTrail));
	}

	if (bUseCascadeTrail)
	{
		if (IsValid(TrailEffectComponent))
		{
			TrailEffectComponent->DeactivateImmediate();
		}
		CascadeTrailComponent->SetTemplate(CascadeTrailAsset);
		CascadeTrailComponent->SetRelativeScale3D(FVector(FMath::Max(0.1f, CascadeTrailScale)));
		CascadeTrailComponent->ResetParticles(true);
		CascadeTrailComponent->ActivateSystem(true);
	}
	else if (IsValid(TrailEffectComponent))
	{
		if (IsValid(CascadeTrailComponent))
		{
			CascadeTrailComponent->DeactivateImmediate();
		}
		UNiagaraSystem* TrailAsset = nullptr;
		if (const TSoftObjectPtr<UNiagaraSystem>* const OverrideNiagara = TeamTrailNiagaraVFX.Find(RawTeamId);
			OverrideNiagara && OverrideNiagara->IsValid())
		{
			TrailAsset = OverrideNiagara->Get();
		}
		else if (FactionConfig && IsValid(FactionConfig->ProjectileTrailNiagara))
		{
			TrailAsset = FactionConfig->ProjectileTrailNiagara;
		}
		if (IsValid(TrailAsset))
		{
			TrailEffectComponent->SetAsset(TrailAsset);
			TrailEffectComponent->SetColorParameter(TEXT("TeamColor"), BoltColor);
			TrailEffectComponent->Activate(true);
		}
	}
}

void AIFProjectile::SpawnImpactVFX(const FVector& Location, const FVector& Normal) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const uint8 RawTeamId = TeamID.GetId();
	const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(World);
	const FIFFactionConfig* const FactionConfig = Registry ? &Registry->GetFactionConfig(RawTeamId) : nullptr;
	const FRotator SpawnRot = Normal.IsNearlyZero() ? GetActorRotation() : Normal.Rotation();
	const FVector SpawnLoc = Location + Normal.GetSafeNormal() * 10.f;

	UParticleSystem* CascadeImpact = nullptr;
	if (const TSoftObjectPtr<UParticleSystem>* const OverrideCascade = TeamImpactCascadeVFX.Find(RawTeamId);
		OverrideCascade && OverrideCascade->IsValid())
	{
		CascadeImpact = OverrideCascade->Get();
	}
	else if (FactionConfig && IsValid(FactionConfig->ProjectileImpactCascade))
	{
		CascadeImpact = FactionConfig->ProjectileImpactCascade;
	}
	if (IsValid(CascadeImpact))
	{
		UCascadeFunctionLibrary::SpawnEmitterAtLocation(
			World,
			CascadeImpact,
			SpawnLoc,
			SpawnRot,
			FVector(FMath::Max(0.1f, CascadeImpactScale)),
			true,
			EPSCPoolMethod::AutoRelease,
			true);
		return;
	}

	UNiagaraSystem* ImpactAsset = nullptr;
	if (const TSoftObjectPtr<UNiagaraSystem>* const OverrideNiagara = TeamImpactNiagaraVFX.Find(RawTeamId);
		OverrideNiagara && OverrideNiagara->IsValid())
	{
		ImpactAsset = OverrideNiagara->Get();
	}
	else if (FactionConfig && IsValid(FactionConfig->ProjectileImpactNiagara))
	{
		ImpactAsset = FactionConfig->ProjectileImpactNiagara;
	}
	if (!IsValid(ImpactAsset))
	{
		return;
	}

	if (UNiagaraComponent* const Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World,
		ImpactAsset,
		SpawnLoc,
		SpawnRot,
		FVector::OneVector,
		true,
		false,
		ENCPoolMethod::AutoRelease))
	{
		const FLinearColor ImpactColor = FactionConfig ? FactionConfig->EnergyAccentColor : FLinearColor::White;
		Effect->SetColorParameter(TEXT("TeamColor"), ImpactColor);
		Effect->Activate(true);
	}
}

void AIFProjectile::ApplyDirectAndSplashDamage(AActor* DirectHitActor, const FVector& ImpactLocation)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	AController* const InstigatorCtrl = FiringInstigatorController.IsValid()
		? FiringInstigatorController.Get()
		: (FiringOwner.IsValid() ? FiringOwner->GetInstigatorController() : nullptr);

	// Single-target projectile (no splash radius).
	if (SplashRadiusCm <= 1.f)
	{
		if (IsValid(DirectHitActor) && IFTeamUtils::AreHostile(this, DirectHitActor))
		{
			const bool bIsStructure = Cast<AIFStructure>(DirectHitActor) != nullptr;
			const float AppliedDmg = bIsStructure ? (Damage * StructureDamageMultiplier) : Damage;
			UGameplayStatics::ApplyDamage(DirectHitActor, AppliedDmg, InstigatorCtrl, this, UDamageType::StaticClass());
		}
		return;
	}

	// Circular AoE mortar impact: distance-based falloff (100% at center -> 30% at outer edge),
	// triggered on any ground, unit, or structure impact without double-damaging the direct hit target.
	TSet<AActor*> CandidateTargets;
	if (IsValid(DirectHitActor) && IFTeamUtils::AreHostile(this, DirectHitActor))
	{
		CandidateTargets.Add(DirectHitActor);
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams ObjParams(ECC_Pawn);
	ObjParams.AddObjectTypesToQuery(IFCollision::Damageable);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFProjectileSplash), false);
	QueryParams.AddIgnoredActor(this);
	if (FiringOwner.IsValid())
	{
		QueryParams.AddIgnoredActor(FiringOwner.Get());
	}

	if (World->OverlapMultiByObjectType(
		Overlaps,
		ImpactLocation,
		FQuat::Identity,
		ObjParams,
		FCollisionShape::MakeSphere(SplashRadiusCm),
		QueryParams))
	{
		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (AActor* const OverlapActor = Overlap.GetActor(); IsValid(OverlapActor))
			{
				CandidateTargets.Add(OverlapActor);
			}
		}
	}

	for (AActor* const BlastTarget : CandidateTargets)
	{
		if (!IsValid(BlastTarget) || !IFTeamUtils::AreHostile(this, BlastTarget))
		{
			continue;
		}
		if (const AIFBaseCharacter* const HitChar = Cast<AIFBaseCharacter>(BlastTarget); IsValid(HitChar) && HitChar->IsDead())
		{
			continue;
		}
		if (const AIFSiegeEngine* const HitSiege = Cast<AIFSiegeEngine>(BlastTarget); IsValid(HitSiege) && HitSiege->IsDead())
		{
			continue;
		}
		const AIFStructure* const HitStruct = Cast<AIFStructure>(BlastTarget);
		if (IsValid(HitStruct) && !HitStruct->IsStructureAlive())
		{
			continue;
		}

		float DistToCenter = FVector::Dist2D(ImpactLocation, BlastTarget->GetActorLocation());
		if (IsValid(HitStruct))
		{
			DistToCenter = FVector::Dist2D(ImpactLocation, HitStruct->GetClosestSurfacePoint(ImpactLocation));
		}
		if (BlastTarget != DirectHitActor && DistToCenter > SplashRadiusCm)
		{
			continue;
		}

		const float DistAlpha = FMath::Clamp(DistToCenter / SplashRadiusCm, 0.f, 1.f);
		const float Falloff = FMath::Lerp(1.0f, 0.30f, DistAlpha);
		const float BaseRoleDmg = IsValid(HitStruct) ? (Damage * StructureDamageMultiplier) : Damage;
		UGameplayStatics::ApplyDamage(BlastTarget, BaseRoleDmg * Falloff, InstigatorCtrl, this, UDamageType::StaticClass());
	}
}

ETeamAttitude::Type AIFProjectile::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(TeamID, IFTeamUtils::GetActorTeamId(&Other));
}

void AIFProjectile::HandleSphereOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32,
	bool,
	const FHitResult&)
{
	if (bHasImpacted || bInPool || !IsValid(OtherActor) || OtherActor == this || OtherActor == FiringOwner.Get())
	{
		return;
	}

	if (!IFTeamUtils::AreHostile(this, OtherActor))
	{
		return;
	}

	if (const AIFBaseCharacter* const HitChar = Cast<AIFBaseCharacter>(OtherActor); IsValid(HitChar) && HitChar->IsDead())
	{
		return;
	}
	if (const AIFSiegeEngine* const HitSiege = Cast<AIFSiegeEngine>(OtherActor); IsValid(HitSiege) && HitSiege->IsDead())
	{
		return;
	}

	bHasImpacted = true;
	const FVector ImpactLoc = GetActorLocation();
	ApplyDirectAndSplashDamage(OtherActor, ImpactLoc);
	SpawnImpactVFX(ImpactLoc, -GetActorForwardVector());
	ReleaseToPool();
}

void AIFProjectile::HandleSphereHit(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	FVector,
	const FHitResult& Hit)
{
	if (bHasImpacted || bInPool || OtherActor == FiringOwner.Get())
	{
		return;
	}

	if (IsValid(OtherActor) && IFTeamUtils::AreFriendly(this, OtherActor))
	{
		if (IsValid(CollisionSphere))
		{
			CollisionSphere->IgnoreActorWhenMoving(OtherActor, true);
		}
		return;
	}

	bHasImpacted = true;
	const FVector ImpactLoc = Hit.bBlockingHit ? FVector(Hit.ImpactPoint) : GetActorLocation();
	const FVector ImpactNorm = Hit.bBlockingHit ? FVector(Hit.ImpactNormal) : -GetActorForwardVector();
	ApplyDirectAndSplashDamage(OtherActor, ImpactLoc);
	SpawnImpactVFX(ImpactLoc, ImpactNorm);
	ReleaseToPool();
}
