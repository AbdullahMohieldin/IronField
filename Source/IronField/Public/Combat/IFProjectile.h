#pragma once

#include "CoreMinimal.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "IFProjectile.generated.h"

class AController;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UParticleSystem;
class UParticleSystemComponent;
class UPrimitiveComponent;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/**
 * Runtime launch parameters passed when acquiring a pooled AIFProjectile.
 */
struct IRONFIELD_API FIFProjectileInitParams
{
	AActor* OwnerActor = nullptr;
	AController* InstigatorController = nullptr;
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::Neutral);
	float BaseDamage = 20.f;
	float StructureDamageMultiplier = 1.f;
	float SplashRadiusCm = 0.f;
	FVector LaunchVelocity = FVector::ZeroVector;
	float GravityScale = 0.f;
	float MaxLifeSpanSeconds = 0.f;
	FVector VisualScaleOverride = FVector::ZeroVector;
};

/**
 * Pooled ballistic projectile shared by Guard Towers, Marksmen, and Siege units.
 * Zero Actor Tick; expiration is driven by FTimerHandle releasing back to UIFProjectilePoolSubsystem.
 * Supports straight energy bolts, analytic arced artillery shells, structure damage multipliers,
 * and friendly-fire-safe radial splash.
 */
UCLASS()
class IRONFIELD_API AIFProjectile : public AActor, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AIFProjectile();

	void ActivateFromPool(const FTransform& SpawnTransform, const FIFProjectileInitParams& Params);
	void ReleaseToPool();

	void SetPoolManaged(bool bManaged) { bIsPoolManaged = bManaged; }
	bool IsPoolManaged() const { return bIsPoolManaged; }
	bool IsInPool() const { return bInPool; }

	UFUNCTION(BlueprintPure, Category = "IronField|Projectile")
	float GetProjectileSpeed() const { return ProjectileSpeed; }

	UFUNCTION(BlueprintPure, Category = "IronField|Projectile")
	float GetDefaultGravityScale() const { return DefaultGravityScale; }

	void GatherProjectileAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const;

	/** Computes an analytic ballistic launch velocity from Start to Target under gravity.
	 *  Set bUseHighArc = true for mortar shells that lob high over walls. */
	static bool ComputeBallisticLaunchVelocity(
		const FVector& Start,
		const FVector& Target,
		float SpeedCmPerSec,
		float GravityScale,
		float WorldGravityZ,
		FVector& OutVelocity,
		bool bUseHighArc = false);

	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override { TeamID = InTeamID; }
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<USphereComponent> CollisionSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UStaticMeshComponent> ProjectileMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UNiagaraComponent> TrailEffectComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UParticleSystemComponent> CascadeTrailComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	/** Emissive material applied to ProjectileMesh and tinted by team color. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UMaterialInterface> BoltCoreMaterial;

	/** Niagara trail system used by Team A and neutral projectiles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> TrailVFXSystem;

	/** Niagara trail system used by Team B projectiles (falls back to TrailVFXSystem if unset). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> TrailVFXSystemTeamB;

	/** Niagara burst system spawned on impact for Team A and neutral projectiles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactVFXSystem;

	/** Niagara burst system spawned on impact for Team B projectiles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactVFXSystemTeamB;

	/** Optional Cascade projectile/trail particle system (overrides Niagara ribbon trail when set). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UParticleSystem> CascadeTrailVFX;

	/** Optional Cascade projectile/trail particle system for Team B (falls back to CascadeTrailVFX). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UParticleSystem> CascadeTrailVFXTeamB;

	/** Uniform scale applied to CascadeTrailComponent. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "0.1"))
	float CascadeTrailScale = 1.0f;

	/** When true and CascadeTrailVFX is active, hides ProjectileMesh so the particle system provides the full projectile visual. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	bool bHideMeshWhenUsingCascadeTrail = false;

	/** Optional Cascade impact explosion/burst particle system (overrides Niagara impact when set, pooled AutoRelease). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UParticleSystem> CascadeImpactVFX;

	/** Optional Cascade impact particle system for Team B (falls back to CascadeImpactVFX). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UParticleSystem> CascadeImpactVFXTeamB;

	/** Uniform scale applied to CascadeImpactVFX on detonation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "0.1"))
	float CascadeImpactScale = 1.0f;

	/** Core bolt color applied when fired by Team A. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor TeamABoltColor = FLinearColor(0.08f, 0.72f, 1.0f, 1.0f);

	/** Core bolt color applied when fired by Team B. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor TeamBBoltColor = FLinearColor(1.0f, 0.10f, 0.06f, 1.0f);

	/** Core bolt color applied when fired by neutral sources. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor NeutralBoltColor = FLinearColor(0.95f, 0.68f, 0.18f, 1.0f);

	/** Emissive brightness multiplier for the projectile core material. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "1.0"))
	float BoltEmissiveIntensity = 8.0f;

	/** Default linear launch speed of this projectile (cm/s). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Projectile", meta = (ClampMin = "100.0", DisplayName = "Projectile Speed (cm/s)"))
	float ProjectileSpeed = 2200.f;

	/** Default gravity scale (0 = straight energy bolt, >0 = arced ballistic shell). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Projectile", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float DefaultGravityScale = 0.f;

	/** Safety timeout before an unimpacted projectile automatically returns to the pool (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Projectile", meta = (ClampMin = "0.2", DisplayName = "Max Life Span (s)"))
	float MaxLifeSpanSeconds = 3.0f;

private:
	FLinearColor ResolveTeamBoltColor() const;
	UNiagaraSystem* ResolveTeamVFXSystem(const TSoftObjectPtr<UNiagaraSystem>& DefaultSystem, const TSoftObjectPtr<UNiagaraSystem>& TeamBSystem) const;
	UParticleSystem* ResolveTeamCascadeSystem(const TSoftObjectPtr<UParticleSystem>& DefaultSystem, const TSoftObjectPtr<UParticleSystem>& TeamBSystem) const;
	void ApplyProjectileVisuals(bool bResetTrail);
	void SpawnImpactVFX(const FVector& Location, const FVector& Normal) const;
	void ApplyDirectAndSplashDamage(AActor* DirectHitActor, const FVector& ImpactLocation);
	void HandleLifeSpanExpired();

	UFUNCTION()
	void HandleSphereOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleSphereHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BoltMID;

	TWeakObjectPtr<AActor> FiringOwner;
	TWeakObjectPtr<AController> FiringInstigatorController;
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::Neutral);
	FVector DefaultMeshScale = FVector(1.6f, 0.20f, 0.20f);
	float Damage = 20.f;
	float StructureDamageMultiplier = 1.f;
	float SplashRadiusCm = 0.f;
	bool bHasImpacted = false;
	bool bIsPoolManaged = false;
	bool bInPool = false;

	FTimerHandle LifeSpanTimerHandle;
};
