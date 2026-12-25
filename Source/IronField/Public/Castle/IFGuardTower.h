#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "IFGuardTower.generated.h"

class AIFProjectile;
class USceneComponent;

/**
 * Defensive structure providing automated ranged fire at hostile characters within AttackRange.
 * Zero tick: driven solely by an FTimerHandle active only while the tower is Active.
 */
UCLASS()
class IRONFIELD_API AIFGuardTower : public AIFStructure
{
	GENERATED_BODY()

public:
	AIFGuardTower();

	UFUNCTION(BlueprintPure, Category = "IronField|Guard Tower|Combat")
	float GetAttackRange() const { return AttackRange; }

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::GuardTower; }
	virtual float GetRangeRingRadiusCm() const override { return AttackRange; }
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const override;
	virtual void OnStructureActivated() override;
	virtual void OnStructureDeactivated() override;
	virtual void OnTeamChanged(FGenericTeamId PreviousTeam, FGenericTeamId NewTeam) override;

	/** Visual projectile launch point positioned directly in the Blueprint Viewport. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Guard Tower|Components")
	TObjectPtr<USceneComponent> MuzzlePoint;

	/** Maximum horizontal targeting radius for automatic ranged fire (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Guard Tower|Combat", meta = (ClampMin = "100.0", DisplayName = "Attack Range (cm)"))
	float AttackRange = 1150.f;

	/** Delay between successive shots while a valid hostile target is in range (seconds). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Guard Tower|Combat", meta = (ClampMin = "0.1", DisplayName = "Fire Interval (s)"))
	float FireIntervalSeconds = 1.15f;

	/** Direct damage inflicted by each tower bolt on impact (HP). */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Guard Tower|Combat", meta = (ClampMin = "1.0", DisplayName = "Bolt Damage"))
	float TowerDamage = 24.f;

	/** Projectile Blueprint or C++ class spawned from MuzzlePoint when firing. */
	UPROPERTY(EditDefaultsOnly, Category = "IronField|Guard Tower|Combat")
	TSubclassOf<AIFProjectile> ProjectileClass;

private:
	void StartFireTimer();
	void StopFireTimer();
	void TryFireAtNearestHostile();

	FTimerHandle FireTimerHandle;
};
