#include "AI/IFUnitCrowdSubsystem.h"

#include "AI/IFUnitAIController.h"
#include "Algo/Sort.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"

namespace IFCrowdInternal
{
	constexpr float GridCellSizeCm = 120.f;
	constexpr float HeroPartingRadiusCm = 115.f;
	constexpr float HeroMaxVerticalDeltaCm = 120.f;
	constexpr float UnitMaxVerticalDeltaCm = 110.f;

	constexpr float SettledOverlapDistCm = 48.f;
	constexpr float SettledMaxPushSpeed = 120.f;

	constexpr float AttackingOverlapDistCm = 38.f;
	constexpr float AttackingMaxPushSpeed = 90.f;

	constexpr float MeleeIdleSepDistCm = 60.f;
	constexpr float MeleeIdleMaxPushSpeed = 140.f;

	constexpr float MarchingSepDistCm = 66.f;
	constexpr float MarchingMaxPushSpeed = 180.f;

	constexpr float MaxTotalPushSpeed = 420.f;

	FORCEINLINE FIntPoint ToGridCell(const FVector& Loc)
	{
		return FIntPoint(
			FMath::FloorToInt(Loc.X / GridCellSizeCm),
			FMath::FloorToInt(Loc.Y / GridCellSizeCm));
	}
}

bool UIFUnitCrowdSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

TStatId UIFUnitCrowdSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UIFUnitCrowdSubsystem, STATGROUP_Tickables);
}

void UIFUnitCrowdSubsystem::RegisterCharacter(AIFBaseCharacter* Character)
{
	if (!IsValid(Character) || Character->IsDead())
	{
		return;
	}

	if (Character->IsCommanderHero())
	{
		RegisteredHeroes.AddUnique(Character);
	}
	else if (AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Character))
	{
		RegisteredUnits.AddUnique(Unit);
	}
}

void UIFUnitCrowdSubsystem::UnregisterCharacter(AIFBaseCharacter* Character)
{
	if (Character == nullptr)
	{
		RegisteredUnits.RemoveAllSwap([](const TWeakObjectPtr<AIFUnitCharacter>& Ptr) { return !Ptr.IsValid(); }, EAllowShrinking::No);
		RegisteredHeroes.RemoveAllSwap([](const TWeakObjectPtr<AIFBaseCharacter>& Ptr) { return !Ptr.IsValid(); }, EAllowShrinking::No);
		return;
	}

	if (Character->IsCommanderHero())
	{
		RegisteredHeroes.RemoveAllSwap([Character](const TWeakObjectPtr<AIFBaseCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Character;
		}, EAllowShrinking::No);
	}
	else
	{
		RegisteredUnits.RemoveAllSwap([Character](const TWeakObjectPtr<AIFUnitCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Character;
		}, EAllowShrinking::No);
	}
}

bool UIFUnitCrowdSubsystem::IsNearFriendlyHero(const AIFUnitCharacter* Unit, float RadiusCm) const
{
	if (!IsValid(Unit) || RadiusCm <= 0.f)
	{
		return false;
	}

	const FVector UnitLoc = Unit->GetActorLocation();
	const uint8 UnitTeam = Unit->GetGenericTeamId().GetId();
	const float RadiusSq = FMath::Square(RadiusCm);

	for (const TWeakObjectPtr<AIFBaseCharacter>& HeroPtr : RegisteredHeroes)
	{
		const AIFBaseCharacter* const Hero = HeroPtr.Get();
		if (!IsValid(Hero) || !Hero->IsAlive() || Hero->GetGenericTeamId().GetId() != UnitTeam)
		{
			continue;
		}

		const FVector HeroLoc = Hero->GetActorLocation();
		if (FMath::Abs(HeroLoc.Z - UnitLoc.Z) <= IFCrowdInternal::HeroMaxVerticalDeltaCm
			&& FVector::DistSquared2D(HeroLoc, UnitLoc) <= RadiusSq)
		{
			return true;
		}
	}

	return false;
}

FVector UIFUnitCrowdSubsystem::ComputeMeleeApproachPoint(const AIFUnitCharacter* Unit, const AActor* Target) const
{
	if (!IsValid(Unit))
	{
		return FVector::ZeroVector;
	}
	if (!IsValid(Target))
	{
		return Unit->GetActorLocation();
	}

	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const uint8 UnitTeam = Unit->GetGenericTeamId().GetId();
	const float SelfRadius = Unit->GetSimpleCollisionRadius();

	// Gather all alive friendly units targeting the same Target for stable slot assignment.
	struct FAttackerEntry
	{
		const AIFUnitCharacter* Attacker = nullptr;
		float SortKey = 0.f;
		uint32 UniqueId = 0;
	};
	TArray<FAttackerEntry, TInlineAllocator<16>> Group;

	if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Target))
	{
		const FVector UnitLoc = Unit->GetActorLocation();
		const FVector SurfacePt = StructTarget->GetClosestSurfacePoint(UnitLoc);
		FVector Outward2D = (UnitLoc - SurfacePt).GetSafeNormal2D();
		if (Outward2D.IsNearlyZero())
		{
			Outward2D = (UnitLoc - StructTarget->GetActorLocation()).GetSafeNormal2D();
		}
		if (Outward2D.IsNearlyZero())
		{
			Outward2D = FVector::ForwardVector;
		}
		const FVector Tangent2D(-Outward2D.Y, Outward2D.X, 0.f);

		for (const TWeakObjectPtr<AIFUnitCharacter>& Ptr : RegisteredUnits)
		{
			const AIFUnitCharacter* const Other = Ptr.Get();
			if (!IsValid(Other) || !Other->IsAlive() || Other->GetGenericTeamId().GetId() != UnitTeam)
			{
				continue;
			}
			const AIFUnitAIController* const OtherAI = Other->GetUnitController();
			if (IsValid(OtherAI) && OtherAI->GetCurrentCombatTarget() == Target)
			{
				const FVector OtherPt = StructTarget->GetClosestSurfacePoint(Other->GetActorLocation());
				const float TangentialCoord = FVector::DotProduct(OtherPt - SurfacePt, Tangent2D);
				Group.Add(FAttackerEntry{ Other, TangentialCoord, Other->GetUniqueID() });
			}
		}

		Algo::Sort(Group, [](const FAttackerEntry& A, const FAttackerEntry& B)
		{
			if (!FMath::IsNearlyEqual(A.SortKey, B.SortKey, 5.f))
			{
				return A.SortKey < B.SortKey;
			}
			return A.UniqueId < B.UniqueId;
		});

		int32 MyIndex = 0;
		for (int32 i = 0; i < Group.Num(); ++i)
		{
			if (Group[i].Attacker == Unit)
			{
				MyIndex = i;
				break;
			}
		}

		// Alternating tangential offsets (0, +1, -1, +2, -2, ...) centered on closest surface point.
		const int32 SignedStep = (MyIndex == 0)
			? 0
			: (((MyIndex % 2) == 1) ? ((MyIndex + 1) / 2) : -(MyIndex / 2));
		const float Standoff = SelfRadius + 24.f;
		const FVector RawCandidate = SurfacePt + Outward2D * Standoff + Tangent2D * (static_cast<float>(SignedStep) * 75.f);
		FVector FinalPt = StructTarget->GetClosestSurfacePoint(RawCandidate) + Outward2D * Standoff;
		FinalPt.Z = UnitLoc.Z;

		if (IsValid(NavSys))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(FinalPt, Projected, FVector(120.f, 120.f, 220.f)))
			{
				return Projected.Location;
			}
		}
		return FinalPt;
	}

	const FVector TargetLoc = Target->GetActorLocation();
	const float TargetRadius = Target->GetSimpleCollisionRadius();
	const float RingRadius = SelfRadius + TargetRadius + 28.f;

	for (const TWeakObjectPtr<AIFUnitCharacter>& Ptr : RegisteredUnits)
	{
		const AIFUnitCharacter* const Other = Ptr.Get();
		if (!IsValid(Other) || !Other->IsAlive() || Other->GetGenericTeamId().GetId() != UnitTeam)
		{
			continue;
		}
		const AIFUnitAIController* const OtherAI = Other->GetUnitController();
		if (IsValid(OtherAI) && OtherAI->GetCurrentCombatTarget() == Target)
		{
			const FVector Delta = Other->GetActorLocation() - TargetLoc;
			Group.Add(FAttackerEntry{ Other, static_cast<float>(FMath::Atan2(Delta.Y, Delta.X)), Other->GetUniqueID() });
		}
	}

	if (Group.Num() <= 1)
	{
		FVector Dir = (Unit->GetActorLocation() - TargetLoc).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector::ForwardVector;
		}
		FVector Candidate = TargetLoc + Dir * RingRadius;
		if (IsValid(NavSys))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(100.f, 100.f, 200.f)))
			{
				return Projected.Location;
			}
		}
		return Candidate;
	}

	Algo::Sort(Group, [](const FAttackerEntry& A, const FAttackerEntry& B)
	{
		if (!FMath::IsNearlyEqual(A.SortKey, B.SortKey, 0.02f))
		{
			return A.SortKey < B.SortKey;
		}
		return A.UniqueId < B.UniqueId;
	});

	int32 MyIndex = 0;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		if (Group[i].Attacker == Unit)
		{
			MyIndex = i;
			break;
		}
	}

	const float BaseAngle = Group[0].SortKey;
	const float StepAngle = (2.f * PI) / static_cast<float>(Group.Num());
	const float AssignedAngle = BaseAngle + static_cast<float>(MyIndex) * StepAngle;
	const FVector Candidate = TargetLoc + FVector(FMath::Cos(AssignedAngle) * RingRadius, FMath::Sin(AssignedAngle) * RingRadius, 0.f);

	if (IsValid(NavSys))
	{
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(100.f, 100.f, 200.f)))
		{
			return Projected.Location;
		}
	}
	return Candidate;
}

void UIFUnitCrowdSubsystem::Tick(float DeltaTime)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const float ClampedDt = FMath::Min(DeltaTime, 0.05f);

	// Prune dead/invalid heroes and units.
	RegisteredHeroes.RemoveAllSwap([](const TWeakObjectPtr<AIFBaseCharacter>& Ptr)
	{
		const AIFBaseCharacter* const H = Ptr.Get();
		return !IsValid(H) || H->IsDead();
	}, EAllowShrinking::No);

	RegisteredUnits.RemoveAllSwap([](const TWeakObjectPtr<AIFUnitCharacter>& Ptr)
	{
		const AIFUnitCharacter* const U = Ptr.Get();
		return !IsValid(U) || U->IsDead();
	}, EAllowShrinking::No);

	if (RegisteredUnits.IsEmpty())
	{
		return;
	}

	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	FrameSnapshots.Reset();
	FrameSnapshots.Reserve(RegisteredUnits.Num());

	for (const TWeakObjectPtr<AIFUnitCharacter>& Ptr : RegisteredUnits)
	{
		AIFUnitCharacter* const Unit = Ptr.Get();
		if (!IsValid(Unit) || !Unit->IsAlive())
		{
			continue;
		}

		FUnitSnapshot Snap;
		Snap.Unit = Unit;
		Snap.Location = Unit->GetActorLocation();
		Snap.TeamId = Unit->GetGenericTeamId().GetId();

		if (const AIFUnitAIController* const AI = Unit->GetUnitController(); IsValid(AI))
		{
			Snap.bSettled = AI->IsSettledAtPost();
			Snap.bInMelee = AI->IsInMeleeRange();
			if (Snap.bInMelee)
			{
				if (const AActor* const Target = AI->GetCurrentCombatTarget(); IsValid(Target))
				{
					Snap.TargetDir2D = FVector2D(Target->GetActorLocation() - Snap.Location).GetSafeNormal();
				}
			}
		}

		if (const UIFCombatComponent* const Combat = Unit->GetCombatComponent(); IsValid(Combat))
		{
			Snap.bAttacking = Combat->IsAttacking();
		}

		FrameSnapshots.Add(Snap);
	}

	// Build 2D spatial hash grid reusing bucket arrays.
	SpatialGrid.Reset();
	UsedBuckets = 0;

	for (int32 i = 0; i < FrameSnapshots.Num(); ++i)
	{
		const FIntPoint Cell = IFCrowdInternal::ToGridCell(FrameSnapshots[i].Location);
		TArray<int32>* Bucket = nullptr;
		if (TArray<int32>* const Existing = SpatialGrid.Find(Cell))
		{
			Bucket = Existing;
		}
		else
		{
			if (UsedBuckets >= BucketPool.Num())
			{
				BucketPool.AddDefaulted();
			}
			TArray<int32>& Pooled = BucketPool[UsedBuckets++];
			Pooled.Reset();
			Bucket = &SpatialGrid.Add(Cell, MoveTemp(Pooled));
		}
		Bucket->Add(i);
	}

	// Reclaim buckets back to pool on next frame? MoveTemp emptied BucketPool[idx]; we can copy back after loop or simply let TMap hold them.
	// Actually simpler: store bucket index in SpatialGrid! Let's keep TMap<FIntPoint, int32> or just keep BucketPool in sync.
	// Note: MoveTemp moved allocation into SpatialGrid; at end of tick we move them back to BucketPool so zero allocations occur on steady-state frames.

	for (int32 i = 0; i < FrameSnapshots.Num(); ++i)
	{
		const FUnitSnapshot& Self = FrameSnapshots[i];
		AIFUnitCharacter* const Unit = Self.Unit;
		UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement();
		USceneComponent* const UpdatedComp = IsValid(Movement) ? Movement->UpdatedComponent.Get() : nullptr;
		if (!IsValid(Movement) || !IsValid(UpdatedComp) || Movement->MovementMode == MOVE_None)
		{
			continue;
		}

		FVector2D TotalPushVel = FVector2D::ZeroVector;
		bool bNearHero = false;

		// 1. Fluid Bannerlord Hero Parting (lateral left/right blend when Hero is moving).
		for (const TWeakObjectPtr<AIFBaseCharacter>& HeroPtr : RegisteredHeroes)
		{
			const AIFBaseCharacter* const Hero = HeroPtr.Get();
			if (!IsValid(Hero) || Hero->GetGenericTeamId().GetId() != Self.TeamId)
			{
				continue;
			}

			const FVector HeroLoc = Hero->GetActorLocation();
			if (FMath::Abs(HeroLoc.Z - Self.Location.Z) > IFCrowdInternal::HeroMaxVerticalDeltaCm)
			{
				continue;
			}

			const FVector2D ToUnit2D(Self.Location.X - HeroLoc.X, Self.Location.Y - HeroLoc.Y);
			const float DistSq = ToUnit2D.SizeSquared();
			if (DistSq >= FMath::Square(IFCrowdInternal::HeroPartingRadiusCm))
			{
				continue;
			}

			bNearHero = true;
			const float Dist = FMath::Sqrt(DistSq);
			const float Alpha = 1.f - (Dist / IFCrowdInternal::HeroPartingRadiusCm);
			const FVector2D RadialDir = (Dist > 1.f)
				? (ToUnit2D / Dist)
				: FVector2D(1.f, 0.f);

			const FVector HeroVel3D = Hero->GetVelocity();
			const FVector2D HeroVel2D(HeroVel3D.X, HeroVel3D.Y);
			if (HeroVel2D.SizeSquared() > 2500.f)
			{
				const FVector2D HeroDir = HeroVel2D.GetSafeNormal();
				const FVector2D HeroRight(-HeroDir.Y, HeroDir.X);
				const float SideDot = FVector2D::DotProduct(ToUnit2D, HeroRight);
				float SideSign = 1.f;
				if (FMath::Abs(SideDot) > 2.f)
				{
					SideSign = (SideDot >= 0.f) ? 1.f : -1.f;
				}
				else
				{
					SideSign = ((Unit->GetUniqueID() & 1U) == 0U) ? 1.f : -1.f;
				}

				const FVector2D LateralDir = HeroRight * SideSign;
				const FVector2D BlendedDir = (LateralDir * 0.70f + RadialDir * 0.30f).GetSafeNormal();
				TotalPushVel += BlendedDir * (Alpha * 420.f);
			}
			else
			{
				TotalPushVel += RadialDir * (Alpha * 280.f);
			}
		}

		// 2. Friendly Soft Separation (state-aware so settled formations hold rock-solid).
		float DesiredSepRadius = IFCrowdInternal::MarchingSepDistCm;
		float MaxUnitPushSpeed = IFCrowdInternal::MarchingMaxPushSpeed;
		bool bProjectTangentialToTarget = false;

		if (Self.bSettled && !bNearHero)
		{
			DesiredSepRadius = IFCrowdInternal::SettledOverlapDistCm;
			MaxUnitPushSpeed = IFCrowdInternal::SettledMaxPushSpeed;
		}
		else if (Self.bInMelee)
		{
			bProjectTangentialToTarget = !Self.TargetDir2D.IsNearlyZero();
			if (Self.bAttacking)
			{
				DesiredSepRadius = IFCrowdInternal::AttackingOverlapDistCm;
				MaxUnitPushSpeed = IFCrowdInternal::AttackingMaxPushSpeed;
			}
			else
			{
				DesiredSepRadius = IFCrowdInternal::MeleeIdleSepDistCm;
				MaxUnitPushSpeed = IFCrowdInternal::MeleeIdleMaxPushSpeed;
			}
		}

		const float DesiredSepSq = FMath::Square(DesiredSepRadius);
		const FIntPoint CenterCell = IFCrowdInternal::ToGridCell(Self.Location);
		FVector2D UnitSepVel = FVector2D::ZeroVector;

		for (int32 dx = -1; dx <= 1; ++dx)
		{
			for (int32 dy = -1; dy <= 1; ++dy)
			{
				const TArray<int32>* const Bucket = SpatialGrid.Find(FIntPoint(CenterCell.X + dx, CenterCell.Y + dy));
				if (!Bucket)
				{
					continue;
				}

				for (const int32 OtherIdx : *Bucket)
				{
					if (OtherIdx == i)
					{
						continue;
					}

					const FUnitSnapshot& Other = FrameSnapshots[OtherIdx];
					if (Other.TeamId != Self.TeamId)
					{
						continue;
					}
					if (FMath::Abs(Other.Location.Z - Self.Location.Z) > IFCrowdInternal::UnitMaxVerticalDeltaCm)
					{
						continue;
					}

					const FVector2D Diff(Self.Location.X - Other.Location.X, Self.Location.Y - Other.Location.Y);
					const float DistSq = Diff.SizeSquared();
					if (DistSq >= DesiredSepSq)
					{
						continue;
					}

					const float Dist = FMath::Sqrt(DistSq);
					const float Alpha = 1.f - (Dist / DesiredSepRadius);
					FVector2D PushDir;
					if (Dist > 1.f)
					{
						PushDir = Diff / Dist;
					}
					else
					{
						const float Angle = static_cast<float>((Unit->GetUniqueID() % 12U)) * (2.f * PI / 12.f);
						PushDir = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
					}

					UnitSepVel += PushDir * (Alpha * MaxUnitPushSpeed);
				}
			}
		}

		if (bProjectTangentialToTarget && !UnitSepVel.IsNearlyZero())
		{
			// Never push melee fighters backward out of swing reach.
			const float ForwardComp = FVector2D::DotProduct(UnitSepVel, Self.TargetDir2D);
			UnitSepVel -= Self.TargetDir2D * ForwardComp;
		}

		TotalPushVel += UnitSepVel.GetClampedToMaxSize(MaxUnitPushSpeed);
		const FVector2D Delta2D = TotalPushVel.GetClampedToMaxSize(IFCrowdInternal::MaxTotalPushSpeed) * ClampedDt;
		if (Delta2D.SizeSquared() < 0.04f)
		{
			continue;
		}

		const FVector CurrentFeet = Movement->GetActorFeetLocation();
		const FVector DesiredFeet(CurrentFeet.X + Delta2D.X, CurrentFeet.Y + Delta2D.Y, CurrentFeet.Z);

		FVector MoveDelta(Delta2D.X, Delta2D.Y, 0.f);
		if (IsValid(NavSys))
		{
			FNavLocation Projected;
			if (!NavSys->ProjectPointToNavigation(DesiredFeet, Projected, FVector(32.f, 32.f, 90.f)))
			{
				// Reject push off NavMesh (walls, closed gates, cliff edges, elevated walkways).
				continue;
			}
			MoveDelta.X = Projected.Location.X - CurrentFeet.X;
			MoveDelta.Y = Projected.Location.Y - CurrentFeet.Y;
			MoveDelta.Z = FMath::Clamp(Projected.Location.Z - CurrentFeet.Z, -18.f, 18.f);
		}

		FHitResult Hit(1.f);
		Movement->SafeMoveUpdatedComponent(MoveDelta, UpdatedComp->GetComponentQuat(), true, Hit);
		if (Hit.IsValidBlockingHit())
		{
			static_cast<UMovementComponent*>(Movement)->SlideAlongSurface(MoveDelta, 1.f - Hit.Time, Hit.Normal, Hit, true);
		}
	}

	// Return bucket arrays to pool so steady-state ticks allocate nothing.
	int32 PoolIdx = 0;
	for (TPair<FIntPoint, TArray<int32>>& Pair : SpatialGrid)
	{
		if (PoolIdx < BucketPool.Num())
		{
			BucketPool[PoolIdx++] = MoveTemp(Pair.Value);
		}
	}
}
