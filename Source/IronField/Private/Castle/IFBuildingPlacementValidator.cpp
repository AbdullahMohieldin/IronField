#include "Castle/IFBuildingSnapInternal.h"

#include "Castle/IFPlacementGhost.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/World.h"

namespace IFBuildingSnapInternal
{
	namespace
	{
		bool ValidateGroundAndSlope(
			const FIFPlacementValidationContext& Context,
			EIFPlacementInvalidReason& OutReason)
		{
			const FIFSnapResult& Candidate = *Context.Candidate;
			const float MinGroundNormalZ = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Context.MaxPlacementSlopeDegrees, 0.f, 89.f)));

			if (!Candidate.bSnapped)
			{
				if (!IsValid(Context.GroundActor))
				{
					OutReason = EIFPlacementInvalidReason::InvalidLocation;
					return false;
				}
				if (IsValid(Context.GroundComponent)
					&& (Context.GroundComponent->ComponentHasTag(TEXT("IF_NoBuildSurface"))
						|| Context.GroundComponent->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
				{
					OutReason = EIFPlacementInvalidReason::InvalidLocation;
					return false;
				}
				if (Context.GroundNormal.Z < MinGroundNormalZ)
				{
					OutReason = EIFPlacementInvalidReason::SlopeTooSteep;
					return false;
				}
				return true;
			}

			// Verify ground exists directly beneath host-Z-locked ground pieces so wall runs cannot cantilever off cliffs.
			FCollisionObjectQueryParams GroundParams;
			GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);

			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFBuildSnapGroundCheck), false);
			if (IsValid(Context.PlacementGhost))
			{
				QueryParams.AddIgnoredActor(Context.PlacementGhost);
			}
			if (IsValid(Context.RelocatingStructure))
			{
				QueryParams.AddIgnoredActor(Context.RelocatingStructure);
			}

			const FVector TraceStart(Candidate.Location.X, Candidate.Location.Y, Candidate.Location.Z + 120.f);
			const FVector TraceEnd(Candidate.Location.X, Candidate.Location.Y, Candidate.Location.Z - 200.f);
			TArray<FHitResult> GroundHits;
			if (!Context.World->LineTraceMultiByObjectType(GroundHits, TraceStart, TraceEnd, GroundParams, QueryParams))
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}

			const FHitResult* ResolvedHit = nullptr;
			for (const FHitResult& Hit : GroundHits)
			{
				const AActor* const HitActor = Hit.GetActor();
				const UPrimitiveComponent* const HitComp = Hit.GetComponent();
				if (!Hit.bBlockingHit
					|| (IsValid(HitActor) && HitActor->IsA<AIFStructure>())
					|| (IsValid(HitComp) && HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
				{
					continue;
				}
				ResolvedHit = &Hit;
				break;
			}
			if (!ResolvedHit)
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}
			if (const UPrimitiveComponent* const HitComp = ResolvedHit->GetComponent();
				IsValid(HitComp) && HitComp->ComponentHasTag(TEXT("IF_NoBuildSurface")))
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}

			const bool bConnectedWalkable = Candidate.HostStructure.IsValid()
				&& (HasWalkableSurfaceBox(Context.Data)
					|| HasWalkableSurfaceBox(Candidate.HostStructure->GetStructureData()));
			if (bConnectedWalkable)
			{
				const float DeckDeltaZ = FMath::Abs(Candidate.Location.Z - Candidate.HostStructure->GetActorLocation().Z);
				if (DeckDeltaZ > MaxWalkableDeckDeltaCm)
				{
					OutReason = EIFPlacementInvalidReason::SlopeTooSteep;
					return false;
				}
			}

			if (FMath::Abs(ResolvedHit->ImpactPoint.Z - Candidate.Location.Z) > MaxSnappedGroundDeltaCm)
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}
			if (ResolvedHit->ImpactNormal.Z < MinGroundNormalZ)
			{
				OutReason = EIFPlacementInvalidReason::SlopeTooSteep;
				return false;
			}

			return true;
		}

		bool ValidateTerritoryAndFlag(
			const FIFPlacementValidationContext& Context,
			const AIFGameState* GS,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			AIFTerritory*& OutTerritory,
			EIFPlacementInvalidReason& OutReason)
		{
			const UIFStructureDataAsset* const Data = Context.Data;
			const uint8 BuilderTeamRaw = Context.BuilderTeamId.GetId();

			AIFTerritory* Territory = nullptr;
			for (const FIFWorldCollisionBox& Box : CandBoxes)
			{
				const FVector2D HorizHalf(Box.HalfExtent.X, Box.HalfExtent.Y);
				AIFTerritory* const BoxTerr = GS->FindTerritoryContainingBox(Box.WorldCenter, HorizHalf, Box.WorldRotation.Yaw);
				if (!IsValid(BoxTerr) || BoxTerr->GetGenericTeamId().GetId() != BuilderTeamRaw)
				{
					OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
					return false;
				}
				if (!IsValid(Territory))
				{
					Territory = BoxTerr;
				}
				else if (Territory != BoxTerr)
				{
					OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
					return false;
				}
			}

			const bool bRequirePresence = Context.bRequireHeroInTerritory || Territory->IsInitiallyNeutralTerritory();
			if (bRequirePresence && !Territory->HasFriendlyBuildPresence(Context.BuilderTeamId, Context.PlayerPawn))
			{
				OutReason = EIFPlacementInvalidReason::HeroNotInTerritory;
				return false;
			}

			if (Data->StructureType == EIFStructureType::Keep && Territory->HasActiveKeep())
			{
				if (!IsValid(Context.RelocatingStructure)
					|| !Context.RelocatingStructure->IsKeep()
					|| Territory->GetActiveKeep() != Context.RelocatingStructure)
				{
					OutReason = EIFPlacementInvalidReason::KeepAlreadyExists;
					return false;
				}
			}

			if (const USphereComponent* const FlagZone = Territory->GetFlagCaptureZone())
			{
				const float FlagZ = FlagZone->GetComponentLocation().Z;
				for (const FIFWorldCollisionBox& Box : CandBoxes)
				{
					const FVector TestCenter(Box.WorldCenter.X, Box.WorldCenter.Y, FlagZ);
					const FQuat TestRot = FRotator(0.f, Box.WorldRotation.Yaw, 0.f).Quaternion();
					if (FlagZone->OverlapComponent(TestCenter, TestRot, FCollisionShape::MakeBox(FVector(Box.HalfExtent.X, Box.HalfExtent.Y, 120.f))))
					{
						OutReason = EIFPlacementInvalidReason::TooCloseToFlag;
						return false;
					}
				}
			}

			OutTerritory = Territory;
			return true;
		}

		bool ValidateTowerSpacing(
			const FIFPlacementValidationContext& Context,
			TArrayView<const AIFStructure* const> AllAliveStructures,
			EIFPlacementInvalidReason& OutReason)
		{
			if (!IsValid(Context.Data) || Context.Data->StructureType != EIFStructureType::GuardTower || Context.Candidate == nullptr)
			{
				return true;
			}

			const float MinSpacingCm = FMath::Max(0.f, Context.MinimumTowerSpacingCm - 5.f);
			if (MinSpacingCm <= 0.f)
			{
				return true;
			}

			const float MinSpacingSq = FMath::Square(MinSpacingCm);
			const uint8 BuilderTeamRaw = Context.BuilderTeamId.GetId();
			for (const AIFStructure* const Existing : AllAliveStructures)
			{
				if (!IsValid(Existing) || Existing == Context.RelocatingStructure || !Existing->IsStructureAlive())
				{
					continue;
				}
				if (Existing->GetStructureType() != EIFStructureType::GuardTower)
				{
					continue;
				}
				if (BuilderTeamRaw != FGenericTeamId::NoTeam.GetId() && Existing->GetGenericTeamId().GetId() != BuilderTeamRaw)
				{
					continue;
				}
				if (FVector::DistSquared2D(Context.Candidate->Location, Existing->GetActorLocation()) < MinSpacingSq)
				{
					OutReason = EIFPlacementInvalidReason::TooCloseToTower;
					return false;
				}
			}

			return true;
		}

		bool ValidateStructureOverlap(
			const FIFPlacementValidationContext& Context,
			TArrayView<const AIFStructure* const> AllAliveStructures,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			FIFSnapSolverScratch& Scratch,
			EIFPlacementInvalidReason& OutReason)
		{
			const UIFStructureDataAsset* const Data = Context.Data;
			const FIFSnapResult& Candidate = *Context.Candidate;
			const float CandRadius = EstimateFootprintRadius2D(Data);

			for (const AIFStructure* const Existing : AllAliveStructures)
			{
				if (!IsValid(Existing) || Existing == Context.RelocatingStructure)
				{
					continue;
				}
				if (Candidate.bWallToGateSwap && Existing == Candidate.SwappedWallStructure.Get())
				{
					continue;
				}

				const UIFStructureDataAsset* const ExistDA = Existing->GetStructureData();
				const float BroadphaseRadius = CandRadius + EstimateFootprintRadius2D(ExistDA) + 80.f;
				if (FVector::DistSquared2D(Candidate.Location, Existing->GetActorLocation()) > FMath::Square(BroadphaseRadius))
				{
					continue;
				}

				Scratch.ExistingBoxes.Reset();
				Existing->GetWorldCollisionBoxes(Scratch.ExistingBoxes);

				for (const FIFWorldCollisionBox& CB : CandBoxes)
				{
					for (const FIFWorldCollisionBox& EB : Scratch.ExistingBoxes)
					{
						if (DoesWorldBoxOverlap(CB, EB))
						{
							OutReason = EIFPlacementInvalidReason::BlockedByObstacle;
							return false;
						}
					}
				}
			}

			return true;
		}

		bool ValidateWorldAndPawnClearance(
			const FIFPlacementValidationContext& Context,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			FIFSnapSolverScratch& Scratch,
			EIFPlacementInvalidReason& OutReason)
		{
			const FIFSnapResult& Candidate = *Context.Candidate;

			FCollisionQueryParams ObstacleQueryParams(SCENE_QUERY_STAT(IFBuildWorldObstacleOverlap), false);
			if (IsValid(Context.PlacementGhost))
			{
				ObstacleQueryParams.AddIgnoredActor(Context.PlacementGhost);
			}
			if (IsValid(Context.RelocatingStructure))
			{
				ObstacleQueryParams.AddIgnoredActor(Context.RelocatingStructure);
			}
			if (IsValid(Context.GroundActor))
			{
				ObstacleQueryParams.AddIgnoredActor(Context.GroundActor);
			}

			FCollisionObjectQueryParams WorldObstacleParams;
			WorldObstacleParams.AddObjectTypesToQuery(ECC_WorldStatic);
			WorldObstacleParams.AddObjectTypesToQuery(ECC_WorldDynamic);

			for (const FIFWorldCollisionBox& Box : CandBoxes)
			{
				FVector TestCenter = Box.WorldCenter;
				FVector TestHalf(
					FMath::Max(4.f, Box.HalfExtent.X - DefaultBoxXYInsetCm),
					FMath::Max(4.f, Box.HalfExtent.Y - DefaultBoxXYInsetCm),
					FMath::Max(4.f, Box.HalfExtent.Z));

				const float LocalMinZ = Box.WorldMinZ - Candidate.Location.Z;
				if (LocalMinZ < ObstacleGroundLiftCm)
				{
					const float LiftNeeded = ObstacleGroundLiftCm - FMath::Max(0.f, LocalMinZ);
					const float NewMinZ = Box.WorldMinZ + LiftNeeded;
					if (Box.WorldMaxZ > NewMinZ + 4.f)
					{
						TestCenter.Z = 0.5f * (NewMinZ + Box.WorldMaxZ);
						TestHalf.Z = 0.5f * (Box.WorldMaxZ - NewMinZ);
					}
				}

				Scratch.OverlapResults.Reset();
				if (Context.World->OverlapMultiByObjectType(
					Scratch.OverlapResults,
					TestCenter,
					Box.WorldRotation.Quaternion(),
					WorldObstacleParams,
					FCollisionShape::MakeBox(TestHalf),
					ObstacleQueryParams))
				{
					for (const FOverlapResult& Overlap : Scratch.OverlapResults)
					{
						const AActor* const HitActor = Overlap.GetActor();
						const UPrimitiveComponent* const HitComp = Overlap.GetComponent();
						if (!IsValid(HitActor) || !IsValid(HitComp))
						{
							continue;
						}
						if (HitActor->IsA<AIFStructure>() || HitActor->IsA<AIFTerritory>() || HitActor->IsA<AIFPlacementGhost>())
						{
							continue;
						}
						if (!HitComp->IsCollisionEnabled() || HitComp->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
						{
							continue;
						}

						OutReason = EIFPlacementInvalidReason::BlockedByObstacle;
						return false;
					}
				}
			}

			const FCollisionObjectQueryParams PawnObjects(ECC_Pawn);
			FCollisionQueryParams PawnQueryParams(SCENE_QUERY_STAT(IFBuildPawnOverlap), false);
			if (IsValid(Context.PlacementGhost))
			{
				PawnQueryParams.AddIgnoredActor(Context.PlacementGhost);
			}
			if (IsValid(Context.RelocatingStructure))
			{
				PawnQueryParams.AddIgnoredActor(Context.RelocatingStructure);
			}

			for (const FIFWorldCollisionBox& Box : CandBoxes)
			{
				const FVector TestExtent(Box.HalfExtent.X + 20.f, Box.HalfExtent.Y + 20.f, FMath::Max(Box.HalfExtent.Z, 80.f));

				Scratch.OverlapResults.Reset();
				if (Context.World->OverlapMultiByObjectType(
					Scratch.OverlapResults,
					Box.WorldCenter,
					Box.WorldRotation.Quaternion(),
					PawnObjects,
					FCollisionShape::MakeBox(TestExtent),
					PawnQueryParams))
				{
					for (const FOverlapResult& Overlap : Scratch.OverlapResults)
					{
						const AActor* const HitActor = Overlap.GetActor();
						if (!IsValid(HitActor))
						{
							continue;
						}
						if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(HitActor); IsValid(BaseChar) && BaseChar->IsDead())
						{
							continue;
						}
						if (IFTeamUtils::SolveAttitude(Context.BuilderTeamId, IFTeamUtils::GetActorTeamId(HitActor)) != ETeamAttitude::Hostile)
						{
							continue;
						}

						OutReason = EIFPlacementInvalidReason::BlockedByUnit;
						return false;
					}
				}
			}

			return true;
		}
	}

	bool ValidatePlacementInternal(
		const FIFPlacementValidationContext& Context,
		TArrayView<const AIFStructure* const> AllAliveStructures,
		FIFSnapSolverScratch& Scratch,
		AIFTerritory*& OutTerritory,
		EIFPlacementInvalidReason& OutReason)
	{
		OutTerritory = nullptr;
		OutReason = EIFPlacementInvalidReason::None;

		const AIFGameState* const GS = IsValid(Context.World) ? Context.World->GetGameState<AIFGameState>() : nullptr;
		if (!IsValid(Context.Data) || !IsValid(Context.World) || !IsValid(GS) || Context.Candidate == nullptr)
		{
			OutReason = EIFPlacementInvalidReason::InvalidLocation;
			return false;
		}

		if (!ValidateGroundAndSlope(Context, OutReason))
		{
			return false;
		}

		Scratch.CandidateBoxes.Reset();
		AIFStructure::ComputeWorldCollisionBoxes(
			Context.Data,
			Context.Candidate->Location,
			Context.Candidate->YawDegrees,
			Scratch.CandidateBoxes);
		if (Scratch.CandidateBoxes.IsEmpty())
		{
			OutReason = EIFPlacementInvalidReason::InvalidLocation;
			return false;
		}

		AIFTerritory* Territory = nullptr;
		if (!ValidateTerritoryAndFlag(Context, GS, Scratch.CandidateBoxes, Territory, OutReason))
		{
			return false;
		}

		if (Context.Data->StructureType != EIFStructureType::Keep)
		{
			const uint8 BuilderTeamRaw = Context.BuilderTeamId.GetId();
			const AIFStructure* const TerrKeep = Territory->GetActiveKeep();
			const bool bTerritoryHasTeamKeep = IsValid(TerrKeep)
				&& TerrKeep->IsStructureAlive()
				&& TerrKeep->GetGenericTeamId().GetId() == BuilderTeamRaw;
			if (!bTerritoryHasTeamKeep)
			{
				OutReason = EIFPlacementInvalidReason::NoStandingKeep;
				return false;
			}
		}

		if (!ValidateTowerSpacing(Context, AllAliveStructures, OutReason))
		{
			return false;
		}

		if (!ValidateStructureOverlap(Context, AllAliveStructures, Scratch.CandidateBoxes, Scratch, OutReason))
		{
			return false;
		}

		if (!ValidateWorldAndPawnClearance(Context, Scratch.CandidateBoxes, Scratch, OutReason))
		{
			return false;
		}

		OutTerritory = Territory;
		OutReason = EIFPlacementInvalidReason::None;
		return true;
	}
}
