#pragma once

#include "CoreMinimal.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "IFProjectile.generated.h"

class AController;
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
	float GravityScale = -1.f;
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

	/** Uniform scale applied to CascadeTrailComponent. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "0.1"))
	float CascadeTrailScale = 1.0f;

	/** When true and a Cascade trail is active, hides ProjectileMesh so the particle system provides the full projectile visual. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	bool bHideMeshWhenUsingCascadeTrail = false;

	/** Uniform scale applied to Cascade impact VFX on detonation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "0.1"))
	float CascadeImpactScale = 1.0f;

	/** Optional per-team saved bolt Material Instances overriding DA_FactionRegistry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TMap<uint8, TSoftObjectPtr<UMaterialInterface>> TeamBoltMaterials;

	/** Optional per-team Niagara trail systems overriding DA_FactionRegistry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TMap<uint8, TSoftObjectPtr<UNiagaraSystem>> TeamTrailNiagaraVFX;

	/** Optional per-team Niagara impact systems overriding DA_FactionRegistry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TMap<uint8, TSoftObjectPtr<UNiagaraSystem>> TeamImpactNiagaraVFX;

	/** Optional per-team Cascade trail systems overriding DA_FactionRegistry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TMap<uint8, TSoftObjectPtr<UParticleSystem>> TeamTrailCascadeVFX;

	/** Optional per-team Cascade impact systems overriding DA_FactionRegistry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TMap<uint8, TSoftObjectPtr<UParticleSystem>> TeamImpactCascadeVFX;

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
	void ApplyProjectileVisuals();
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
	TObjectPtr<UMaterialInterface> DefaultBoltMaterial;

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
