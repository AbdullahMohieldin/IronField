#pragma once

#include "CoreMinimal.h"
#include "Combat/IFProjectile.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFProjectilePoolSubsystem.generated.h"

/**
 * Zero-tick runtime object pool for AIFProjectile actors shared across Guard Towers,
 * Marksmen, and Siege units. Eliminates SpawnActor/Destroy GC churn during large battles.
 */
UCLASS()
class IRONFIELD_API UIFProjectilePoolSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	/** Acquires a pooled projectile (or spawns a new one if the free list is empty) and launches it. */
	AIFProjectile* AcquireProjectile(
		TSubclassOf<AIFProjectile> ProjectileClass,
		const FTransform& SpawnTransform,
		const FIFProjectileInitParams& Params);

	/** Returns an inactive projectile back into its per-class free list (destroying excess past cap). */
	void ReturnProjectile(AIFProjectile* Projectile);

	/** Pre-allocates up to Count inactive projectiles for a class to avoid first-volley hitches. */
	void PrewarmPool(TSubclassOf<AIFProjectile> ProjectileClass, int32 Count);

	UFUNCTION(BlueprintPure, Category = "IronField|Pooling")
	int32 GetTotalAcquiredCount() const { return TotalAcquiredCount; }

	UFUNCTION(BlueprintPure, Category = "IronField|Pooling")
	int32 GetTotalPoolHitCount() const { return TotalPoolHitCount; }

	UFUNCTION(BlueprintPure, Category = "IronField|Pooling")
	int32 GetActiveProjectileCount() const { return ActiveProjectileCount; }

	static constexpr int32 MaxPoolSizePerClass = 96;

private:
	struct FClassPool
	{
		TArray<TObjectPtr<AIFProjectile>> FreeList;
	};

	AIFProjectile* SpawnNewPooledProjectile(UClass* ProjectileClass, const FTransform& SpawnTransform);

	TMap<TObjectPtr<UClass>, FClassPool> PoolsByClass;
	int32 TotalAcquiredCount = 0;
	int32 TotalPoolHitCount = 0;
	int32 ActiveProjectileCount = 0;
};
