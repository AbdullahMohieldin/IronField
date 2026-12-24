#include "Castle/IFGuardTower.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFProjectile.h"
#include "Combat/IFProjectilePoolSubsystem.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Siege/IFSiegeEngine.h"
#include "TimerManager.h"

AIFGuardTower::AIFGuardTower()
{
	RangeRingComponent = CreateDefaultSubobject<UDecalComponent>(TEXT("RangeRing"));
	RangeRingComponent->SetupAttachment(StructureRoot);
	// Decals project along local +X; pitch -90 lays the projection vertical (220 cm depth centered on the origin reaches the ground).
	RangeRingComponent->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	RangeRingComponent->SetRelativeLocation(FVector(0.f, 0.f, 0.f));
	RangeRingComponent->DecalSize = FVector(220.f, 2000.f, 2000.f);
	RangeRingComponent->SetSortOrder(5);
	RangeRingComponent->SetCanEverAffectNavigation(false);
	RangeRingComponent->SetVisibility(false);

	MuzzlePoint = CreateDefaultSubobject<USceneComponent>(TEXT("MuzzlePoint"));
	MuzzlePoint->SetupAttachment(VisualRoot);
	// Muzzle height (664 cm, emitter cap on SM_Citadel_GuardTower) is authored on BP_Structure_GuardTower's MuzzlePoint.

	ProjectileClass = AIFProjectile::StaticClass();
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
		: AIFProjectile::StaticClass();
	if (const AIFProjectile* const DefaultProj = IsValid(SpawnClass) ? Cast<AIFProjectile>(SpawnClass->GetDefaultObject()) : nullptr)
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
	const FCollisionObjectQueryParams ObjectParams(ECC_Pawn);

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

	struct FTargetCandidate
	{
		float DistSq = 0.f;
		AActor* Actor = nullptr;
		float AimOffsetZ = 55.f;
	};

	TArray<FTargetCandidate> Candidates;
	Candidates.Reserve(Overlaps.Num());

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* const OverlapActor = Overlap.GetActor();
		if (!IsValid(OverlapActor) || !IFTeamUtils::AreHostile(this, OverlapActor))
		{
			continue;
		}

		float AimOffsetZ = 55.f;
		if (const AIFBaseCharacter* const CandidateChar = Cast<AIFBaseCharacter>(OverlapActor))
		{
			if (CandidateChar->IsDead())
			{
				continue;
			}
		}
		else if (const AIFSiegeEngine* const CandidateSiege = Cast<AIFSiegeEngine>(OverlapActor))
		{
			if (!CandidateSiege->IsAlive())
			{
				continue;
			}
			AimOffsetZ = 110.f;
		}
		else
		{
			continue;
		}

		const float DistSq = FVector::DistSquared2D(Origin, OverlapActor->GetActorLocation());
		Candidates.Add({ DistSq, OverlapActor, AimOffsetZ });
	}

	if (Candidates.IsEmpty())
	{
		return;
	}

	Candidates.Sort([](const FTargetCandidate& A, const FTargetCandidate& B)
	{
		return A.DistSq < B.DistSq;
	});

	// MuzzlePoint is a native subobject and always valid on spawned towers; actor origin is only a defensive fallback.
	const FVector MuzzleLocation = IsValid(MuzzlePoint)
		? MuzzlePoint->GetComponentLocation()
		: GetActorLocation();
	AActor* BestTarget = nullptr;
	float BestAimOffsetZ = 55.f;

	TArray<AIFStructure*> FriendlyStructures;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		IsValid(Registry))
	{
		Registry->GetStructuresForTeam(GetGenericTeamId(), FriendlyStructures);
	}

	FCollisionQueryParams BaseTraceParams(SCENE_QUERY_STAT(IFGuardTowerLOS), false);
	BaseTraceParams.AddIgnoredActor(this);
	for (const AIFStructure* const Struct : FriendlyStructures)
	{
		if (IsValid(Struct))
		{
			BaseTraceParams.AddIgnoredActor(Struct);
		}
	}

	for (const FTargetCandidate& Cand : Candidates)
	{
		const FVector CandidateAim = Cand.Actor->GetActorLocation() + FVector(0.f, 0.f, Cand.AimOffsetZ);

		FCollisionQueryParams TraceParams = BaseTraceParams;
		TraceParams.AddIgnoredActor(Cand.Actor);

		FHitResult Hit;
		if (!World->SweepSingleByChannel(
			Hit,
			MuzzleLocation,
			CandidateAim,
			FQuat::Identity,
			ECC_Visibility,
			FCollisionShape::MakeSphere(14.f),
			TraceParams))
		{
			BestTarget = Cand.Actor;
			BestAimOffsetZ = Cand.AimOffsetZ;
			break;
		}
	}

	if (!IsValid(BestTarget))
	{
		return;
	}

	TSubclassOf<AIFProjectile> SpawnClass = ProjectileClass.Get();
	if (!IsValid(SpawnClass))
	{
		SpawnClass = AIFProjectile::StaticClass();
	}

	const AIFProjectile* const DefaultProj = Cast<AIFProjectile>(SpawnClass->GetDefaultObject());
	const float BoltSpeed = IsValid(DefaultProj) ? FMath::Max(DefaultProj->GetProjectileSpeed(), 400.f) : 2200.f;

	const FVector TargetChest = BestTarget->GetActorLocation() + FVector(0.f, 0.f, BestAimOffsetZ);

	// Linear target-velocity lead prediction (clamped safely) so moving targets are hit reliably.
	const float DistToTarget = FVector::Dist(MuzzleLocation, TargetChest);
	const float LeadTime = FMath::Clamp(DistToTarget / BoltSpeed, 0.f, 0.75f);
	FVector TargetVelocity = BestTarget->GetVelocity();
	TargetVelocity.Z = FMath::Clamp(TargetVelocity.Z, -150.f, 150.f);
	const FVector AimPoint = TargetChest + TargetVelocity * LeadTime;

	const FVector LaunchDir = (AimPoint - MuzzleLocation).GetSafeNormal();
	const FTransform SpawnTransform(LaunchDir.Rotation(), MuzzleLocation);

	// Fire through the shared projectile pool (zero SpawnActor/Destroy churn).
	if (UIFProjectilePoolSubsystem* const Pool = World->GetSubsystem<UIFProjectilePoolSubsystem>(); IsValid(Pool))
	{
		FIFProjectileInitParams InitParams;
		InitParams.OwnerActor = this;
		InitParams.InstigatorController = GetInstigatorController();
		InitParams.TeamID = GetGenericTeamId();
		InitParams.BaseDamage = TowerDamage;
		InitParams.StructureDamageMultiplier = 1.f;
		InitParams.SplashRadiusCm = 0.f;
		InitParams.LaunchVelocity = LaunchDir * BoltSpeed;
		InitParams.GravityScale = 0.f;
		Pool->AcquireProjectile(SpawnClass, SpawnTransform, InitParams);
	}
}
