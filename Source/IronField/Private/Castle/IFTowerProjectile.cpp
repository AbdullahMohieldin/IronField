#include "Castle/IFTowerProjectile.h"

#include "Castle/IFStructure.h"

AIFTowerProjectile::AIFTowerProjectile()
{
	ProjectileSpeed = 2200.f;
	DefaultGravityScale = 0.f;
	MaxLifeSpanSeconds = 2.5f;
}

void AIFTowerProjectile::InitializeProjectile(
	AIFStructure* InOwningTower,
	FGenericTeamId InTeamID,
	float InDamage,
	const FVector& InLaunchDirection)
{
	FIFProjectileInitParams Params;
	Params.OwnerActor = InOwningTower;
	Params.InstigatorController = IsValid(InOwningTower) ? InOwningTower->GetInstigatorController() : nullptr;
	Params.TeamID = InTeamID;
	Params.BaseDamage = InDamage;
	Params.StructureDamageMultiplier = 1.f;
	Params.SplashRadiusCm = 0.f;
	Params.LaunchVelocity = InLaunchDirection.GetSafeNormal() * ProjectileSpeed;
	Params.GravityScale = 0.f;
	Params.MaxLifeSpanSeconds = MaxLifeSpanSeconds;
	ActivateFromPool(GetActorTransform(), Params);
}
