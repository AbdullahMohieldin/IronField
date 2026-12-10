#include "Castle/IFGuardTower.h"

#include "Castle/IFTowerProjectile.h"
#include "Character/IFBaseCharacter.h"
#include "Components/SceneComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

AIFGuardTower::AIFGuardTower()
{
	MuzzlePoint = CreateDefaultSubobject<USceneComponent>(TEXT("MuzzlePoint"));
	MuzzlePoint->SetupAttachment(VisualRoot);
	MuzzlePoint->SetRelativeLocation(FVector(0.f, 0.f, 520.f));

	ProjectileClass = AIFTowerProjectile::StaticClass();
}

void AIFGuardTower::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopFireTimer();
	Super::EndPlay(EndPlayReason);
}

void AIFGuardTower::GatherStructureAssetPaths(TArray<FSoftObjectPath>& OutAssetPaths) const
{
	Super::GatherStructureAssetPaths(OutAssetPaths);

	const UClass* const SpawnClass = IsValid(ProjectileClass)
		? ProjectileClass.Get()
		: AIFTowerProjectile::StaticClass();
	if (const AIFTowerProjectile* const DefaultProj = IsValid(SpawnClass) ? Cast<AIFTowerProjectile>(SpawnClass->GetDefaultObject()) : nullptr)
	{
		DefaultProj->GatherProjectileAssetPaths(OutAssetPaths);
	}
}

void AIFGuardTower::OnStructureActivated()
{
	Super::OnStructureActivated();
	StartFireTimer();
}

void AIFGuardTower::OnStructureDeactivated()
{
	StopFireTimer();
	Super::OnStructureDeactivated();
}

void AIFGuardTower::OnTeamChanged(FGenericTeamId, FGenericTeamId)
{
	if (IsStructureActive())
	{
		StartFireTimer();
	}
}

void AIFGuardTower::StartFireTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsStructureActive())
	{
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(FireTimerHandle))
	{
		const float InitialDelay = FMath::FRandRange(0.05f, 0.35f);
		World->GetTimerManager().SetTimer(
			FireTimerHandle,
			this,
			&AIFGuardTower::TryFireAtNearestHostile,
			FMath::Max(0.1f, FireIntervalSeconds),
			true,
			InitialDelay);
	}
}

void AIFGuardTower::StopFireTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FireTimerHandle);
	}
}

void AIFGuardTower::TryFireAtNearestHostile()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsStructureActive() || GetGenericTeamId() == FGenericTeamId::NoTeam)
	{
		return;
	}

	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>();
		IsValid(GS) && GS->GetMatchResult() != EIFGameResult::None)
	{
		StopFireTimer();
		return;
	}

	const FVector Origin = GetActorLocation();
	TArray<FOverlapResult> Overlaps;
	const FCollisionObjectQueryParams ObjectParams = IFCollision::MakePawnObjectQueryParams();

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFGuardTowerScan), false);
	QueryParams.AddIgnoredActor(this);

	if (!World->OverlapMultiByObjectType(
		Overlaps,
		Origin,
		FQuat::Identity,
		ObjectParams,
		FCollisionShape::MakeSphere(AttackRange),
		QueryParams))
	{
		return;
	}

	TArray<TPair<float, AIFBaseCharacter*>> Candidates;
	Candidates.Reserve(Overlaps.Num());

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AIFBaseCharacter* const Candidate = Cast<AIFBaseCharacter>(Overlap.GetActor());
		if (!IsValid(Candidate) || Candidate->IsDead() || !IFTeamUtils::AreHostile(this, Candidate))
		{
			continue;
		}

		const float DistSq = FVector::DistSquared2D(Origin, Candidate->GetActorLocation());
		Candidates.Emplace(DistSq, Candidate);
	}

	if (Candidates.IsEmpty())
	{
		return;
	}

	Candidates.Sort([](const TPair<float, AIFBaseCharacter*>& A, const TPair<float, AIFBaseCharacter*>& B)
	{
		return A.Key < B.Key;
	});

	const FVector MuzzleLocation = IsValid(MuzzlePoint)
		? MuzzlePoint->GetComponentLocation()
		: (GetActorLocation() + FVector(0.f, 0.f, 520.f));
	AIFBaseCharacter* BestTarget = nullptr;

	for (const TPair<float, AIFBaseCharacter*>& Pair : Candidates)
	{
		AIFBaseCharacter* const Candidate = Pair.Value;
		const FVector CandidateChest = Candidate->GetActorLocation() + FVector(0.f, 0.f, 55.f);

		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFGuardTowerLOS), false);
		TraceParams.AddIgnoredActor(this);
		TraceParams.AddIgnoredActor(Candidate);
		for (TActorIterator<AIFStructure> StructIt(World); StructIt; ++StructIt)
		{
			if (const AIFStructure* const Struct = *StructIt; IsValid(Struct) && IFTeamUtils::AreFriendly(this, Struct))
			{
				TraceParams.AddIgnoredActor(Struct);
			}
		}

		FHitResult Hit;
		if (!World->SweepSingleByChannel(
			Hit,
			MuzzleLocation,
			CandidateChest,
			FQuat::Identity,
			ECC_Visibility,
			FCollisionShape::MakeSphere(14.f),
			TraceParams))
		{
			BestTarget = Candidate;
			break;
		}
	}

	if (!IsValid(BestTarget))
	{
		return;
	}

	UClass* SpawnClass = ProjectileClass.Get();
	if (!IsValid(SpawnClass))
	{
		SpawnClass = AIFTowerProjectile::StaticClass();
	}

	const AIFTowerProjectile* const DefaultProj = Cast<AIFTowerProjectile>(SpawnClass->GetDefaultObject());
	const float BoltSpeed = IsValid(DefaultProj) ? FMath::Max(DefaultProj->GetProjectileSpeed(), 400.f) : 2200.f;

	const FVector TargetChest = BestTarget->GetActorLocation() + FVector(0.f, 0.f, 55.f);

	// Linear target-velocity lead prediction (clamped safely) so moving targets are hit reliably.
	const float DistToTarget = FVector::Dist(MuzzleLocation, TargetChest);
	const float LeadTime = FMath::Clamp(DistToTarget / BoltSpeed, 0.f, 0.75f);
	FVector TargetVelocity = BestTarget->GetVelocity();
	TargetVelocity.Z = FMath::Clamp(TargetVelocity.Z, -150.f, 150.f);
	const FVector AimPoint = TargetChest + TargetVelocity * LeadTime;

	const FVector LaunchDir = (AimPoint - MuzzleLocation).GetSafeNormal();
	const FTransform SpawnTransform(LaunchDir.Rotation(), MuzzleLocation);

	// Owner = this supplies tower identity for unit retaliation aggro while the projectile stays DamageCauser
	// so Shield Block and directional hit-reacts resolve from the incoming bolt direction.
	if (AIFTowerProjectile* const Projectile = World->SpawnActorDeferred<AIFTowerProjectile>(
		SpawnClass, SpawnTransform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		Projectile->InitializeProjectile(this, GetGenericTeamId(), TowerDamage, LaunchDir);
		Projectile->FinishSpawning(SpawnTransform);
	}
}
