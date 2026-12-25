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
		constexpr float EnemyTerritoryBufferCm = 1500.f;
		constexpr float EnemyStructureBufferCm = 1200.f;

		bool IsBoxNearHostileTerritory(
			const AIFGameState* GS,
			FGenericTeamId BuilderTeamId,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			float BufferCm)
		{
			if (!IsValid(GS))
			{
				return false;
			}
			for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
			{
				const AIFTerritory* const Terr = TerrWeak.Get();
				if (!IsValid(Terr) || IFTeamUtils::SolveAttitude(BuilderTeamId, Terr->GetGenericTeamId()) != ETeamAttitude::Hostile)
				{
					continue;
				}
				const FVector2D TerrHalf = Terr->GetTerritoryHalfExtent();
				const FTransform TerrTransform = Terr->GetActorTransform();
				for (const FIFWorldCollisionBox& Box : CandBoxes)
				{
					const FVector LocalCenter = TerrTransform.InverseTransformPosition(Box.WorldCenter);
					const float BoxRadius = FVector2D(Box.HalfExtent.X, Box.HalfExtent.Y).Size();
					if (FMath::Abs(LocalCenter.X) <= TerrHalf.X + BufferCm + BoxRadius
						&& FMath::Abs(LocalCenter.Y) <= TerrHalf.Y + BufferCm + BoxRadius)
					{
						return true;
					}
				}
			}
			return false;
		}

		bool IsBoxNearHostileStructure(
			TArrayView<const AIFStructure* const> AllAliveStructures,
			FGenericTeamId BuilderTeamId,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			float BufferCm)
		{
			for (const AIFStructure* const Existing : AllAliveStructures)
			{
				if (!IsValid(Existing) || !Existing->IsStructureAlive())
				{
					continue;
				}
				if (IFTeamUtils::SolveAttitude(BuilderTeamId, Existing->GetGenericTeamId()) != ETeamAttitude::Hostile)
				{
					continue;
				}
				for (const FIFWorldCollisionBox& Box : CandBoxes)
				{
					const float BoxRadius = FVector2D(Box.HalfExtent.X, Box.HalfExtent.Y).Size();
					if (Existing->GetHorizontalSurfaceDistance(Box.WorldCenter) <= BufferCm + BoxRadius)
					{
						return true;
					}
				}
			}
			return false;
		}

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
				if (Context.GroundActor->IsA<AIFStructure>())
				{
					OutReason = EIFPlacementInvalidReason::BlockedByObstacle;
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
			const FVector TraceStart(Candidate.Location.X, Candidate.Location.Y, Candidate.Location.Z + 120.f);
			const FVector TraceEnd(Candidate.Location.X, Candidate.Location.Y, Candidate.Location.Z - 200.f);
			FHitResult ResolvedHit;
			if (!TraceBuildGround(
				Context.World,
				TraceStart,
				TraceEnd,
				FName(TEXT("IFBuildSnapGroundCheck")),
				Context.PlacementGhost,
				Context.RelocatingStructure,
				ResolvedHit))
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}
			if (const UPrimitiveComponent* const HitComp = ResolvedHit.GetComponent();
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

			if (FMath::Abs(ResolvedHit.ImpactPoint.Z - Candidate.Location.Z) > MaxSnappedGroundDeltaCm)
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}
			if (ResolvedHit.ImpactNormal.Z < MinGroundNormalZ)
			{
				OutReason = EIFPlacementInvalidReason::SlopeTooSteep;
				return false;
			}

			return true;
		}

		bool ValidateTerritoryAndFlag(
			const FIFPlacementValidationContext& Context,
			const AIFGameState* GS,
			TArrayView<const AIFStructure* const> AllAliveStructures,
			const TArray<FIFWorldCollisionBox>& CandBoxes,
			AIFTerritory*& OutTerritory,
			EIFPlacementInvalidReason& OutReason)
		{
			const UIFStructureDataAsset* const Data = Context.Data;
			const uint8 BuilderTeamRaw = Context.BuilderTeamId.GetId();
			const bool bIsKeep = (Data->StructureType == EIFStructureType::Keep);

			AIFTerritory* Territory = nullptr;
			bool bAllBoxesInOwnedTerritory = true;
			for (const FIFWorldCollisionBox& Box : CandBoxes)
			{
				const FVector2D HorizHalf(Box.HalfExtent.X, Box.HalfExtent.Y);
				AIFTerritory* const BoxTerr = GS->FindTerritoryContainingBox(Box.WorldCenter, HorizHalf, Box.WorldRotation.Yaw);
				if (IsValid(BoxTerr) && IFTeamUtils::SolveAttitude(Context.BuilderTeamId, BoxTerr->GetGenericTeamId()) == ETeamAttitude::Hostile)
				{
					OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
					return false;
				}

				if (!IsValid(BoxTerr) || BoxTerr->GetGenericTeamId().GetId() != BuilderTeamRaw)
				{
					if (bIsKeep)
					{
						OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
						return false;
					}
					bAllBoxesInOwnedTerritory = false;
					continue;
				}

				if (!IsValid(Territory))
				{
					Territory = BoxTerr;
				}
				else if (Territory != BoxTerr)
				{
					if (bIsKeep)
					{
						OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
						return false;
					}
					bAllBoxesInOwnedTerritory = false;
				}
			}

			// Non-Keep structures may be placed on open ground outside owned territories,
			// but never inside hostile territory or within hostile proximity buffers.
			if (!bIsKeep && !bAllBoxesInOwnedTerritory)
			{
				if (IsBoxNearHostileTerritory(GS, Context.BuilderTeamId, CandBoxes, EnemyTerritoryBufferCm)
					|| IsBoxNearHostileStructure(AllAliveStructures, Context.BuilderTeamId, CandBoxes, EnemyStructureBufferCm))
				{
					OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
					return false;
				}
				OutTerritory = nullptr;
				return true;
			}

			if (!IsValid(Territory))
			{
				OutReason = EIFPlacementInvalidReason::OutsideOwnedTerritory;
				return false;
			}

			const bool bRequirePresence = Territory->IsInitiallyNeutralTerritory();
			if (bRequirePresence && !Territory->HasFriendlyBuildPresence(Context.BuilderTeamId, Context.PlayerPawn))
			{
				OutReason = EIFPlacementInvalidReason::HeroNotInTerritory;
				return false;
			}

			if (bIsKeep && Territory->HasActiveKeep())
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
						if (DoesWorldBoxOverlap2D(CB, EB))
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
		IFStructureBounds::ComputeWorldCollisionBoxes(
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
		if (!ValidateTerritoryAndFlag(Context, GS, AllAliveStructures, Scratch.CandidateBoxes, Territory, OutReason))
		{
			return false;
		}

		if (Context.Data->StructureType != EIFStructureType::Keep && IsValid(Territory))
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
