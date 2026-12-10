#include "AI/IFUnitCrowdSubsystem.h"

#include "AI/IFUnitAIController.h"
#include "Algo/Sort.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"

namespace IFCrowdInternal
{
	constexpr float GridCellSizeCm = 150.f;
	constexpr float HeroPartingRadiusCm = 115.f;
	constexpr float HeroMaxVerticalDeltaCm = 120.f;
	constexpr float UnitMaxVerticalDeltaCm = 110.f;

	constexpr float SettledOverlapDistCm = 72.f;
	constexpr float SettledMaxPushSpeed = 240.f;

	constexpr float AttackingOverlapDistCm = 78.f;
	constexpr float AttackingMaxPushSpeed = 210.f;

	constexpr float MeleeIdleSepDistCm = 86.f;
	constexpr float MeleeIdleMaxPushSpeed = 240.f;

	constexpr float MarchingSepDistCm = 84.f;
	constexpr float MarchingMaxPushSpeed = 220.f;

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

		// Distribute melee attackers cleanly across spaced ranks without collapsing overflow onto the same anchor.
		constexpr float StepSpacingCm = 88.f;
		constexpr float RankDepthCm = 84.f;
		constexpr int32 FrontRowCap = 5;
		const int32 RankIndex = MyIndex / FrontRowCap;
		const int32 SlotInRank = MyIndex % FrontRowCap;
		const int32 SignedStep = (SlotInRank == 0)
			? 0
			: (((SlotInRank % 2) == 1) ? ((SlotInRank + 1) / 2) : -(SlotInRank / 2));
		const float HalfStepStagger = ((RankIndex & 1) != 0) ? 0.5f : 0.f;
		const float Standoff = SelfRadius + 26.f + (static_cast<float>(RankIndex) * RankDepthCm);
		const FVector RawCandidate = SurfacePt + Outward2D * Standoff + Tangent2D * ((static_cast<float>(SignedStep) + HalfStepStagger) * StepSpacingCm);
		FVector FinalPt = StructTarget->GetClosestSurfacePoint(RawCandidate) + Outward2D * Standoff;
		FinalPt.Z = UnitLoc.Z;

		if (IsValid(NavSys))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(FinalPt, Projected, FVector(120.f, 120.f, 220.f)))
			{
				const FVector DirectAnchor = SurfacePt + Outward2D * Standoff;
				FNavLocation ProjectedAnchor;
				if (IsValid(World) && NavSys->ProjectPointToNavigation(DirectAnchor, ProjectedAnchor, FVector(100.f, 100.f, 200.f)))
				{
					FVector NavHitLoc = FVector::ZeroVector;
					if (UNavigationSystemV1::NavigationRaycast(World, ProjectedAnchor.Location, Projected.Location, NavHitLoc))
					{
						return (NavHitLoc - ProjectedAnchor.Location).SizeSquared2D() > FMath::Square(SelfRadius * 2.f)
							? NavHitLoc
							: ProjectedAnchor.Location;
					}
				}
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
	const int32 FirstRingCapacity = FMath::Max(5, FMath::FloorToInt((2.f * PI * RingRadius) / 84.f));
	const int32 RingTier = MyIndex / FirstRingCapacity;
	const int32 RingSlot = MyIndex % FirstRingCapacity;
	const int32 RingCount = FMath::Clamp(Group.Num() - (RingTier * FirstRingCapacity), 1, FirstRingCapacity);
	const float StepAngle = (2.f * PI) / static_cast<float>(RingCount);
	const float TierAngleOffset = (RingTier & 1) ? (0.5f * StepAngle) : 0.f;
	const float TierRadius = RingRadius + (static_cast<float>(RingTier) * 84.f);
	const float AssignedAngle = BaseAngle + (static_cast<float>(RingSlot) * StepAngle) + TierAngleOffset;
	const FVector Candidate = TargetLoc + FVector(FMath::Cos(AssignedAngle) * TierRadius, FMath::Sin(AssignedAngle) * TierRadius, 0.f);

	if (IsValid(NavSys))
	{
		FNavLocation Projected;
		if (NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(100.f, 100.f, 200.f)))
		{
			FVector NavHitLoc = FVector::ZeroVector;
			if (IsValid(World) && UNavigationSystemV1::NavigationRaycast(World, TargetLoc, Projected.Location, NavHitLoc))
			{
				const FVector FallbackDir = (Unit->GetActorLocation() - TargetLoc).GetSafeNormal2D();
				if (!FallbackDir.IsNearlyZero())
				{
					FNavLocation FallbackProj;
					if (NavSys->ProjectPointToNavigation(TargetLoc + FallbackDir * RingRadius, FallbackProj, FVector(100.f, 100.f, 200.f)))
					{
						return FallbackProj.Location;
					}
				}
			}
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

	FrameGateLocations.Reset();
	for (TActorIterator<AIFGateDoor> GateIt(World); GateIt; ++GateIt)
	{
		const AIFGateDoor* const Gate = *GateIt;
		if (IsValid(Gate) && Gate->IsStructureAlive())
		{
			FrameGateLocations.Add(Gate->GetActorLocation());
		}
	}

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
		Snap.CapsuleRadius = FMath::Max(Unit->GetSimpleCollisionRadius(), 24.f);

		if (const AIFUnitAIController* const AI = Unit->GetUnitController(); IsValid(AI))
		{
			Snap.bSettled = AI->IsSettledAtPost() || AI->IsInCombatStandoff();
			Snap.bInMelee = AI->IsInMeleeRange() && !AI->IsInCombatStandoff();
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
		// Suppress lateral crowd separation while traversing slopes (FloorNormal.Z < 0.985) or passing within 260 cm of a GateDoor.
		const bool bOnSlope = Movement->CurrentFloor.bBlockingHit
			&& Movement->CurrentFloor.HitResult.ImpactNormal.Z < 0.985f;
		bool bNearGate = false;
		if (!bOnSlope && !FrameGateLocations.IsEmpty())
		{
			constexpr float GateSuppressionRadiusSq = 260.f * 260.f;
			for (const FVector& GateLoc : FrameGateLocations)
			{
				if (FVector::DistSquared2D(Self.Location, GateLoc) <= GateSuppressionRadiusSq)
				{
					bNearGate = true;
					break;
				}
			}
		}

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

		const float PairMargin = Self.bSettled ? 18.f : 24.f;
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

					const float MinBodyDist = Self.CapsuleRadius + Other.CapsuleRadius;
					const float PairSepRadius = (bOnSlope || bNearGate)
						? MinBodyDist
						: FMath::Max(DesiredSepRadius, MinBodyDist + PairMargin);

					const FVector2D Diff(Self.Location.X - Other.Location.X, Self.Location.Y - Other.Location.Y);
					const float DistSq = Diff.SizeSquared();
					if (DistSq >= FMath::Square(PairSepRadius))
					{
						continue;
					}

					const float Dist = FMath::Sqrt(DistSq);
					const float Alpha = 1.f - (Dist / PairSepRadius);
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

					// Strong separation when capsules physically overlap so heavy units (Brute/Siege) never stack.
					const float OverlapBoost = (Dist < MinBodyDist) ? 1.55f : 1.0f;
					UnitSepVel += PushDir * (Alpha * MaxUnitPushSpeed * OverlapBoost);
				}
			}
		}

		if (bProjectTangentialToTarget && !UnitSepVel.IsNearlyZero())
		{
			// Keep tangential spread full-strength and dampen (not erase) radial push so stacked ranks still separate cleanly.
			const float ForwardComp = FVector2D::DotProduct(UnitSepVel, Self.TargetDir2D);
			const float RadialDampen = Self.bAttacking ? 0.72f : 0.45f;
			UnitSepVel -= Self.TargetDir2D * (ForwardComp * RadialDampen);
		}
		else if (!Self.bSettled && !Self.bInMelee && !bNearHero && !UnitSepVel.IsNearlyZero())
		{
			// While marching, damp opposing separation so crowd push never stalls forward MoveTo paths.
			const FVector UnitVel3D = Unit->GetVelocity();
			const FVector2D MoveDir2D = FVector2D(UnitVel3D.X, UnitVel3D.Y).GetSafeNormal();
			if (!MoveDir2D.IsNearlyZero())
			{
				const float AlongMove = FVector2D::DotProduct(UnitSepVel, MoveDir2D);
				if (AlongMove < 0.f)
				{
					UnitSepVel -= MoveDir2D * (AlongMove * 0.75f);
				}
			}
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
			if (!NavSys->ProjectPointToNavigation(DesiredFeet, Projected, FVector(28.f, 28.f, 110.f)))
			{
				// Reject push off NavMesh (walls, closed gates, cliff edges, unwalkable slopes).
				continue;
			}
			// Reject if NavMesh projection snaps sideways/backward away from the intended step (prevents edge jitter).
			if (FVector::DistSquared2D(Projected.Location, DesiredFeet) > FMath::Square(14.f))
			{
				continue;
			}
			const float NavZDelta = Projected.Location.Z - CurrentFeet.Z;
			if (FMath::Abs(NavZDelta) > 36.f)
			{
				continue;
			}
			MoveDelta.X = Projected.Location.X - CurrentFeet.X;
			MoveDelta.Y = Projected.Location.Y - CurrentFeet.Y;
			// Only lift gently uphill; never shove the capsule downward into Landscape slopes (MOVE_NavWalking handles floor snapping).
			MoveDelta.Z = FMath::Clamp(NavZDelta, 0.f, 8.f);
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
