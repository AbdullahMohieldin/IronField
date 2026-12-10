#pragma once

#include "CoreMinimal.h"
#include "Combat/IFTeamTypes.h"
#include "GameFramework/Actor.h"
#include "IFTowerProjectile.generated.h"

class AIFStructure;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPrimitiveComponent;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/**
 * Lightweight ballistic energy bolt fired by AIFGuardTower.
 * Friendly-fire safe, ECC_Camera ignored, team-tinted bolt core + Niagara electric trail + impact spark burst.
 */
UCLASS()
class IRONFIELD_API AIFTowerProjectile : public AActor, public IGenericTeamAgentInterface
{
	GENERATED_BODY()

public:
	AIFTowerProjectile();

	void InitializeProjectile(
		AIFStructure* InOwningTower,
		FGenericTeamId InTeamID,
		float InDamage,
		const FVector& InLaunchDirection);

	UFUNCTION(BlueprintPure, Category = "IronField|Projectile")
	float GetProjectileSpeed() const { return ProjectileSpeed; }

	void GatherProjectileAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const;

	virtual void SetGenericTeamId(const FGenericTeamId& InTeamID) override { TeamID = InTeamID; }
	virtual FGenericTeamId GetGenericTeamId() const override { return TeamID; }
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<USphereComponent> CollisionSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UStaticMeshComponent> ProjectileMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UNiagaraComponent> TrailEffectComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Projectile|Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UMaterialInterface> BoltCoreMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> TrailVFXSystem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> TrailVFXSystemTeamB;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactVFXSystem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactVFXSystemTeamB;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor TeamABoltColor = FLinearColor(0.08f, 0.72f, 1.0f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor TeamBBoltColor = FLinearColor(1.0f, 0.10f, 0.06f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX")
	FLinearColor NeutralBoltColor = FLinearColor(0.95f, 0.68f, 0.18f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Projectile|VFX", meta = (ClampMin = "1.0"))
	float BoltEmissiveIntensity = 8.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Projectile", meta = (ClampMin = "100.0"))
	float ProjectileSpeed = 2200.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Projectile", meta = (ClampMin = "0.2"))
	float MaxLifeSpanSeconds = 2.5f;

private:
	FLinearColor ResolveTeamBoltColor() const;
	UNiagaraSystem* ResolveTeamVFXSystem(const TSoftObjectPtr<UNiagaraSystem>& DefaultSystem, const TSoftObjectPtr<UNiagaraSystem>& TeamBSystem) const;
	void ApplyProjectileVisuals();
	void SpawnImpactVFX(const FVector& Location, const FVector& Normal) const;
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

	TWeakObjectPtr<AIFStructure> OwningTower;
	FGenericTeamId TeamID = FGenericTeamId(IFTeamIds::Neutral);
	float Damage = 20.f;
	bool bHasImpacted = false;
};
