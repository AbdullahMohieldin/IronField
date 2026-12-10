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
	for (TPair<TObjectPtr<UClass>, FClassPool>& Pair : PoolsByClass)
	{
		for (TObjectPtr<AIFProjectile>& Proj : Pair.Value.FreeList)
		{
			if (IsValid(Proj))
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

void UIFProjectilePoolSubsystem::PrewarmPool(TSubclassOf<AIFProjectile> ProjectileClass, int32 Count)
{
	UClass* const ClassPtr = ProjectileClass.Get();
	if (!IsValid(ClassPtr) || Count <= 0)
	{
		return;
	}

	FClassPool& Pool = PoolsByClass.FindOrAdd(ClassPtr);
	const int32 TargetCount = FMath::Min(Count, MaxPoolSizePerClass);
	const FTransform ParkTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50000.f));

	while (Pool.FreeList.Num() < TargetCount)
	{
		AIFProjectile* const NewProj = SpawnNewPooledProjectile(ClassPtr, ParkTransform);
		if (!IsValid(NewProj))
		{
			break;
		}
		// Place cleanly into pooled inactive state without counting as an active shot.
		NewProj->SetPoolManaged(false);
		NewProj->ReleaseToPool();
		NewProj->SetPoolManaged(true);
		Pool.FreeList.Add(NewProj);
	}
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
		AIFProjectile* const Candidate = Pool.FreeList.Pop(EAllowShrinking::No);
		if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed())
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
	return Projectile;
}

void UIFProjectilePoolSubsystem::ReturnProjectile(AIFProjectile* Projectile)
{
	if (!IsValid(Projectile) || Projectile->IsActorBeingDestroyed())
	{
		return;
	}

	ActiveProjectileCount = FMath::Max(0, ActiveProjectileCount - 1);

	UClass* const ClassPtr = Projectile->GetClass();
	FClassPool& Pool = PoolsByClass.FindOrAdd(ClassPtr);
	if (Pool.FreeList.Num() >= MaxPoolSizePerClass)
	{
		Projectile->SetPoolManaged(false);
		Projectile->Destroy();
		return;
	}

	Pool.FreeList.Add(Projectile);
}
