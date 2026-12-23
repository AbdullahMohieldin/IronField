#include "Combat/IFProjectilePoolSubsystem.h"

#include "Engine/World.h"

bool UIFProjectilePoolSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

void UIFProjectilePoolSubsystem::Deinitialize()
{
	for (TPair<TWeakObjectPtr<UClass>, FClassPool>& Pair : PoolsByClass)
	{
		for (const TWeakObjectPtr<AIFProjectile>& Entry : Pair.Value.FreeList)
		{
			if (AIFProjectile* const Proj = Entry.Get())
			{
				Proj->SetPoolManaged(false);
				Proj->Destroy();
			}
		}
		Pair.Value.FreeList.Empty();
	}
	PoolsByClass.Empty();
	ActiveProjectileCount = 0;
	Super::Deinitialize();
}

AIFProjectile* UIFProjectilePoolSubsystem::SpawnNewPooledProjectile(UClass* ProjectileClass, const FTransform& SpawnTransform)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsValid(ProjectileClass))
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AIFProjectile* const NewProj = World->SpawnActor<AIFProjectile>(ProjectileClass, SpawnTransform, SpawnParams);
	if (IsValid(NewProj))
	{
		NewProj->SetPoolManaged(true);
	}
	return NewProj;
}

AIFProjectile* UIFProjectilePoolSubsystem::AcquireProjectile(
	TSubclassOf<AIFProjectile> ProjectileClass,
	const FTransform& SpawnTransform,
	const FIFProjectileInitParams& Params)
{
	UClass* const ClassPtr = IsValid(ProjectileClass) ? ProjectileClass.Get() : AIFProjectile::StaticClass();
	FClassPool& Pool = PoolsByClass.FindOrAdd(ClassPtr);

	AIFProjectile* Projectile = nullptr;
	while (!Pool.FreeList.IsEmpty())
	{
		AIFProjectile* const Candidate = Pool.FreeList.Pop(EAllowShrinking::No).Get();
		if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed() && Candidate->IsInPool())
		{
			Projectile = Candidate;
			++TotalPoolHitCount;
			break;
		}
	}

	if (!IsValid(Projectile))
	{
		Projectile = SpawnNewPooledProjectile(ClassPtr, SpawnTransform);
	}

	if (!IsValid(Projectile))
	{
		return nullptr;
	}

	++TotalAcquiredCount;
	++ActiveProjectileCount;
	Projectile->SetPoolManaged(true);
	Projectile->ActivateFromPool(SpawnTransform, Params);
	if (Projectile->IsInPool() || Projectile->IsActorBeingDestroyed())
	{
		return nullptr;
	}
	return Projectile;
}

void UIFProjectilePoolSubsystem::ReturnProjectile(AIFProjectile* Projectile)
{
	if (!IsValid(Projectile) || Projectile->IsActorBeingDestroyed() || !Projectile->IsPoolManaged())
	{
		return;
	}

	UClass* const ClassPtr = Projectile->GetClass();
	FClassPool& Pool = PoolsByClass.FindOrAdd(ClassPtr);
	if (Pool.FreeList.Contains(Projectile))
	{
		return;
	}

	ActiveProjectileCount = FMath::Max(0, ActiveProjectileCount - 1);

	if (Pool.FreeList.Num() >= MaxPoolSizePerClass)
	{
		Projectile->SetPoolManaged(false);
		Projectile->Destroy();
		return;
	}

	Pool.FreeList.Add(Projectile);
}
