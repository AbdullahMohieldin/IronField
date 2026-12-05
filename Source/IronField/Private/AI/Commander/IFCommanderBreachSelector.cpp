#include "AI/Commander/IFCommanderBreachSelector.h"

#include "AIController.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "NavigationData.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"

namespace IFCommanderBreach
{
	AIFStructure* ResolveValidEnemyStructure(
		const APawn& QueryPawn,
		const FVector& ReferenceLoc,
		AIFStructure* Candidate,
		const AIFStructure* ExcludedStructure)
	{
		if (!IsValid(Candidate) || Candidate == ExcludedStructure || !Candidate->IsStructureAlive()
			|| !IFTeamUtils::AreHostile(&QueryPawn, Candidate))
		{
			return nullptr;
		}

		// Open GateDoors are passable and must never be targeted as blockers.
		if (const AIFGateDoor* const GateDoor = Cast<AIFGateDoor>(Candidate); IsValid(GateDoor) && GateDoor->IsGateOpen())
		{
			return nullptr;
		}

		// Redirect unreachable elevated walkways/battlements to their supporting HostStructure.
		const FVector SurfacePt = Candidate->GetClosestSurfacePoint(ReferenceLoc);
		if (FMath::Abs(SurfacePt.Z - ReferenceLoc.Z) > ElevatedStructureRedirectZCm)
		{
			AIFStructure* const Host = Candidate->GetHostStructure();
			if (IsValid(Host) && Host != ExcludedStructure && Host->IsStructureAlive()
				&& IFTeamUtils::AreHostile(&QueryPawn, Host))
			{
				if (const AIFGateDoor* const HostDoor = Cast<AIFGateDoor>(Host); IsValid(HostDoor) && HostDoor->IsGateOpen())
				{
					return nullptr;
				}
				return Host;
			}
			return nullptr;
		}

		return Candidate;
	}

	FVector ComputeStructureApproachLocation(
		UWorld& World,
		const FVector& FromLocation,
		const AIFStructure& Structure,
		float StandOffCm)
	{
		FVector Approach = Structure.GetSpreadCombatApproachPoint(FromLocation, StandOffCm, 0.f);
		if (UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(Approach, Projected, FVector(120.f, 120.f, 180.f)))
			{
				Approach = Projected.Location;
			}
		}
		return Approach;
	}

	AIFStructure* SelectBestBlockingStructure(
		UWorld& World,
		const APawn& QueryPawn,
		const AAIController& AIController,
		const FVector& OriginLocation,
		const FVector& GoalLocation,
		AIFStructure* CurrentBreachTarget,
		bool bForceSearchWhenStalled,
		const AIFStructure* ExcludedStructure)
	{
		UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
		if (!IsValid(NavSys))
		{
			return nullptr;
		}

		const FNavAgentProperties& AgentProps = QueryPawn.GetNavAgentPropertiesRef();
		const ANavigationData* const NavData = NavSys->GetNavDataForProps(AgentProps, OriginLocation);
		if (!IsValid(NavData))
		{
			return nullptr;
		}

		FPathFindingQuery Query(&AIController, *NavData, OriginLocation, GoalLocation);
		Query.SetAllowPartialPaths(true);
		const FPathFindingResult PathResult = NavSys->FindPathSync(AgentProps, Query);

		bool bPathBlockedOrPartial = !PathResult.IsSuccessful() || !PathResult.Path.IsValid() || PathResult.IsPartial();
		FVector ProbeOrigin = OriginLocation;
		if (PathResult.Path.IsValid())
		{
			const TArray<FNavPathPoint>& Points = PathResult.Path->GetPathPoints();
			if (!Points.IsEmpty())
			{
				ProbeOrigin = Points.Last().Location;
				if (!bPathBlockedOrPartial
					&& FVector::DistSquared2D(ProbeOrigin, GoalLocation) > FMath::Square(PathEndGapBlockedThresholdCm))
				{
					bPathBlockedOrPartial = true;
				}
			}
		}

		if (!bPathBlockedOrPartial && !bForceSearchWhenStalled)
		{
			return nullptr;
		}

		FCollisionObjectQueryParams StructObjectParams;
		StructObjectParams.AddObjectTypesToQuery(IFCollision::Damageable);
		StructObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFCommanderBreachSelector), false, &QueryPawn);

		TArray<AIFStructure*> Candidates;
		TSet<AIFStructure*> DirectSweepHits;

		auto TryAddCandidate = [&](AIFStructure* RawCandidate, const FVector& RefLoc, bool bFromDirectSweep)
		{
			AIFStructure* const Resolved = ResolveValidEnemyStructure(QueryPawn, RefLoc, RawCandidate, ExcludedStructure);
			if (!IsValid(Resolved))
			{
				return;
			}
			Candidates.AddUnique(Resolved);
			if (bFromDirectSweep)
			{
				DirectSweepHits.Add(Resolved);
			}
		};

		// 1. Ground-level sweeps toward GoalLocation (keeping Z near ground avoids shooting over walls when Goal is elevated).
		if (bPathBlockedOrPartial)
		{
			const FVector FlatGoal(GoalLocation.X, GoalLocation.Y, ProbeOrigin.Z + 65.f);
			TArray<FHitResult> SweepHits;
			if (World.SweepMultiByObjectType(
				SweepHits,
				ProbeOrigin + FVector(0.f, 0.f, 65.f),
				FlatGoal,
				FQuat::Identity,
				StructObjectParams,
				FCollisionShape::MakeSphere(60.f),
				QueryParams))
			{
				for (const FHitResult& Hit : SweepHits)
				{
					TryAddCandidate(Cast<AIFStructure>(Hit.GetActor()), ProbeOrigin, true);
				}
			}

			if (FVector::DistSquared2D(OriginLocation, ProbeOrigin) > FMath::Square(100.f))
			{
				SweepHits.Reset();
				const FVector FlatGoalFromOrigin(GoalLocation.X, GoalLocation.Y, OriginLocation.Z + 65.f);
				if (World.SweepMultiByObjectType(
					SweepHits,
					OriginLocation + FVector(0.f, 0.f, 65.f),
					FlatGoalFromOrigin,
					FQuat::Identity,
					StructObjectParams,
					FCollisionShape::MakeSphere(60.f),
					QueryParams))
				{
					for (const FHitResult& Hit : SweepHits)
					{
						TryAddCandidate(Cast<AIFStructure>(Hit.GetActor()), OriginLocation, true);
					}
				}
			}
		}

		// 2. Bounded local overlap around the blocked point (and OriginLocation when stalled) to find nearby gates/walls.
		const FVector SearchCenter = bPathBlockedOrPartial ? ProbeOrigin : OriginLocation;
		const float OverlapRadius = bPathBlockedOrPartial ? MaxSearchRadiusCm : 350.f;
		{
			TArray<FOverlapResult> Overlaps;
			if (World.OverlapMultiByObjectType(
				Overlaps,
				SearchCenter + FVector(0.f, 0.f, 60.f),
				FQuat::Identity,
				StructObjectParams,
				FCollisionShape::MakeSphere(OverlapRadius),
				QueryParams))
			{
				for (const FOverlapResult& Overlap : Overlaps)
				{
					TryAddCandidate(Cast<AIFStructure>(Overlap.GetActor()), SearchCenter, false);
				}
			}
		}

		// 3. Always include the current breach target if it is still valid and within the continuity radius.
		if (IsValid(CurrentBreachTarget))
		{
			if (AIFStructure* const ResolvedCurrent = ResolveValidEnemyStructure(QueryPawn, OriginLocation, CurrentBreachTarget, ExcludedStructure))
			{
				const float DistFromOrigin = ResolvedCurrent->GetHorizontalSurfaceDistance(OriginLocation);
				const float DistFromProbe = ResolvedCurrent->GetHorizontalSurfaceDistance(ProbeOrigin);
				if (FMath::Min(DistFromOrigin, DistFromProbe) <= CurrentTargetKeepRadiusCm)
				{
					Candidates.AddUnique(ResolvedCurrent);
				}
			}
		}

		if (Candidates.IsEmpty())
		{
			return nullptr;
		}

		const float DirectDist = FMath::Max(FVector::Dist2D(OriginLocation, GoalLocation), 1.f);

		AIFStructure* BestReachable = nullptr;
		float BestReachableScore = -TNumericLimits<float>::Max();
		AIFStructure* BestFallback = nullptr;
		float BestFallbackScore = -TNumericLimits<float>::Max();

		for (AIFStructure* const Candidate : Candidates)
		{
			if (!IsValid(Candidate))
			{
				continue;
			}

			const bool bIsCurrentTarget = (Candidate == CurrentBreachTarget);
			const float DistFromOrigin = Candidate->GetHorizontalSurfaceDistance(OriginLocation);
			const float DistFromProbe = Candidate->GetHorizontalSurfaceDistance(ProbeOrigin);
			const float AllowedRadius = bIsCurrentTarget ? CurrentTargetKeepRadiusCm : MaxSearchRadiusCm;

			if (FMath::Min(DistFromOrigin, DistFromProbe) > AllowedRadius)
			{
				continue;
			}

			const float DistToGoal = Candidate->GetHorizontalSurfaceDistance(GoalLocation);
			const float DetourCm = FMath::Max(0.f, (DistFromOrigin + DistToGoal) - DirectDist);

			const UIFHealthComponent* const Health = Candidate->GetHealthComponent();
			const float CurrentHP = IsValid(Health) ? Health->GetCurrentHealth() : 1000.f;
			const float MaxHP = IsValid(Health) ? FMath::Max(Health->GetMaxHealth(), 1.f) : 1000.f;
			const float DamageProgress = FMath::Clamp(1.f - (CurrentHP / MaxHP), 0.f, 1.f);

			const float HpScore = MaxHpEfficiencyScore * FMath::Clamp(1.f - (CurrentHP / HpNormalizationReference), 0.f, 1.f);
			const float DamageBonus = DamageProgressWeight * DamageProgress;
			const float GateBonus = (Cast<AIFGateDoor>(Candidate) != nullptr) ? ClosedGateBonus : 0.f;
			const float ContinuityBonus = bIsCurrentTarget
				? (ContinuityBaseBonus + ContinuityDamageBonus * DamageProgress)
				: 0.f;
			const float DirectLineBonus = DirectSweepHits.Contains(Candidate) ? DirectSweepBonus : 0.f;

			const float ProximityPenalty = ProximityPenaltyPerCm * DistFromOrigin;
			const float DetourPenalty = DetourPenaltyPerCm * DetourCm;

			const float Score = HpScore + DamageBonus + GateBonus + ContinuityBonus + DirectLineBonus
				- ProximityPenalty - DetourPenalty;

			if (Score > BestFallbackScore)
			{
				BestFallbackScore = Score;
				BestFallback = Candidate;
			}

			// Prefer candidates whose combat approach point has a complete NavMesh path from OriginLocation.
			const FVector ApproachPt = ComputeStructureApproachLocation(World, OriginLocation, *Candidate, 36.f);
			FPathFindingQuery ReachQuery(&AIController, *NavData, OriginLocation, ApproachPt);
			ReachQuery.SetAllowPartialPaths(false);
			if (NavSys->TestPathSync(ReachQuery, EPathFindingMode::Regular))
			{
				if (Score > BestReachableScore)
				{
					BestReachableScore = Score;
					BestReachable = Candidate;
				}
			}
		}

		return IsValid(BestReachable) ? BestReachable : BestFallback;
	}
}
