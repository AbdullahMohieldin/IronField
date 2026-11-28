#include "Castle/IFBuildingSnapInternal.h"

#include "Castle/IFGateDoor.h"
#include "Castle/IFPlacementGhost.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/World.h"

namespace IFBuildingSnapInternal
{
	namespace
	{
		bool IsEndpointOverlapAlongBoxX(
			const FIFWorldCollisionBox& TargetBox,
			const FIFWorldCollisionBox& OtherBox,
			float MaxEndOverlapCm)
		{
			const FVector2D HalfT = GetEffectiveHorizontalHalfExtent(TargetBox);
			const FVector2D HalfO = GetEffectiveHorizontalHalfExtent(OtherBox);
			const FVector2D AxisTX = Fwd2D(TargetBox.WorldRotation.Yaw);
			const FVector2D AxisOX = Fwd2D(OtherBox.WorldRotation.Yaw);
			const FVector2D AxisOY(-AxisOX.Y, AxisOX.X);

			const FVector2D Delta = FVector2D(OtherBox.WorldCenter) - FVector2D(TargetBox.WorldCenter);
			const float CenterO_LocalX = FVector2D::DotProduct(Delta, AxisTX);
			const float ExtentO_AlongTX = HalfO.X * FMath::Abs(FVector2D::DotProduct(AxisOX, AxisTX))
				+ HalfO.Y * FMath::Abs(FVector2D::DotProduct(AxisOY, AxisTX));

			const float MinX = FMath::Max(-HalfT.X, CenterO_LocalX - ExtentO_AlongTX);
			const float MaxX = FMath::Min(HalfT.X, CenterO_LocalX + ExtentO_AlongTX);
			if (MinX >= MaxX)
			{
				return false;
			}

			const float OverlapLenX = MaxX - MinX;
			const bool bTouchesEnd = (MinX <= -HalfT.X + 4.f) || (MaxX >= HalfT.X - 4.f);
			return bTouchesEnd && OverlapLenX <= MaxEndOverlapCm;
		}

		bool IsAllowedWallEndpointJunction(
			const UIFStructureDataAsset* CandDA,
			const FIFWorldCollisionBox& CandBox,
			const UIFStructureDataAsset* ExistDA,
			const FIFWorldCollisionBox& ExistBox)
		{
			if (!IsValid(CandDA) || !IsValid(ExistDA)
				|| !CandDA->bCanHostWallEndpointJunction
				|| !ExistDA->bCanHostWallEndpointJunction
				|| CandBox.Role != EIFCollisionRole::SolidUnwalkable
				|| ExistBox.Role != EIFCollisionRole::SolidUnwalkable)
			{
				return false;
			}

			// Allow perpendicular (90-degree corners, U-bays, T-junctions) and collinear opposite ('+' joint) seams
			// only when the overlap is strictly confined to both walls' +-X ends within one wall thickness.
			const float FwdDot = FMath::Abs(FVector2D::DotProduct(
				Fwd2D(CandBox.WorldRotation.Yaw),
				Fwd2D(ExistBox.WorldRotation.Yaw)));
			const bool bPerpendicular = (FwdDot < 0.25f);
			const bool bCollinear = (FwdDot > 0.95f);
			if (!bPerpendicular && !bCollinear)
			{
				return false;
			}

			const float MaxWallThickness = 2.f * FMath::Max(CandDA->AttachmentDepthHalfExtent, ExistDA->AttachmentDepthHalfExtent) + 6.f;
			return IsEndpointOverlapAlongBoxX(CandBox, ExistBox, MaxWallThickness)
				&& IsEndpointOverlapAlongBoxX(ExistBox, CandBox, MaxWallThickness);
		}

		bool IsAllowedWalkwayWallAbutment(
			const UIFStructureDataAsset* CandDA,
			const FIFWorldCollisionBox& CandBox,
			const UIFStructureDataAsset* ExistDA,
			const FIFWorldCollisionBox& ExistBox)
		{
			if (!IsValid(CandDA) || !IsValid(ExistDA))
			{
				return false;
			}

			const FIFWorldCollisionBox* DeckBox = nullptr;
			const FIFWorldCollisionBox* WallBox = nullptr;
			const UIFStructureDataAsset* WallDA = nullptr;

			if (CandDA->PlacementRule == EIFPlacementRule::WallWalkwayOnly
				&& CandBox.Role == EIFCollisionRole::WalkableDeck
				&& ExistDA->bCanHostWallEndpointJunction
				&& ExistBox.Role == EIFCollisionRole::SolidUnwalkable)
			{
				DeckBox = &CandBox;
				WallBox = &ExistBox;
				WallDA = ExistDA;
			}
			else if (ExistDA->PlacementRule == EIFPlacementRule::WallWalkwayOnly
				&& ExistBox.Role == EIFCollisionRole::WalkableDeck
				&& CandDA->bCanHostWallEndpointJunction
				&& CandBox.Role == EIFCollisionRole::SolidUnwalkable)
			{
				DeckBox = &ExistBox;
				WallBox = &CandBox;
				WallDA = CandDA;
			}
			else
			{
				return false;
			}

			const float FwdDot = FMath::Abs(FVector2D::DotProduct(
				Fwd2D(DeckBox->WorldRotation.Yaw),
				Fwd2D(WallBox->WorldRotation.Yaw)));
			if (FwdDot >= 0.25f)
			{
				return false;
			}

			const float MaxWallThickness = 2.f * WallDA->AttachmentDepthHalfExtent + 6.f;
			return IsEndpointOverlapAlongBoxX(*DeckBox, *WallBox, MaxWallThickness);
		}

		bool ValidateAttachmentRule(
			const FIFPlacementValidationContext& Context,
			TArrayView<const AIFStructure* const> AllAliveStructures,
			EIFPlacementInvalidReason& OutReason)
		{
			const UIFStructureDataAsset* const Data = Context.Data;
			const FIFSnapResult& Candidate = *Context.Candidate;

			if (Data->PlacementRule == EIFPlacementRule::WallWalkwayOnly && (!Candidate.bSnapped || !Candidate.bBackedByStoneWall))
			{
				OutReason = EIFPlacementInvalidReason::RequiresWallAttachment;
				return false;
			}
			if (Data->PlacementRule == EIFPlacementRule::CornerWalkwayOnly && !Candidate.bSnapped)
			{
				OutReason = EIFPlacementInvalidReason::RequiresCornerAttachment;
				return false;
			}
			if (Data->PlacementRule == EIFPlacementRule::GateOpeningOnly)
			{
				if (!Candidate.bSnapped || !Candidate.HostStructure.IsValid())
				{
					OutReason = EIFPlacementInvalidReason::RequiresGateArchway;
					return false;
				}

				const AIFStructure* const HostGate = Candidate.HostStructure.Get();
				for (const AIFStructure* const Struct : AllAliveStructures)
				{
					const AIFGateDoor* const ExistingDoor = Cast<AIFGateDoor>(Struct);
					if (!IsValid(ExistingDoor) || ExistingDoor == Context.RelocatingStructure)
					{
						continue;
					}

					if (ExistingDoor->GetHostGate() == HostGate
						|| FVector::DistSquared2D(ExistingDoor->GetActorLocation(), HostGate->GetActorLocation()) < FMath::Square(WalkwayTangentialSlackCm))
					{
						OutReason = EIFPlacementInvalidReason::GateAlreadyHasDoor;
						return false;
					}
				}
			}

			return true;
		}

		bool ValidateGroundAndSlope(
			const FIFPlacementValidationContext& Context,
			EIFPlacementInvalidReason& OutReason)
		{
			const UIFStructureDataAsset* const Data = Context.Data;
			const FIFSnapResult& Candidate = *Context.Candidate;

			const bool bIsGroundBearing = (Data->PlacementRule == EIFPlacementRule::FreeOrEndSnap);
			if (!bIsGroundBearing)
			{
				return true;
			}

			const float MinGroundNormalZ = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Context.MaxPlacementSlopeDegrees, 0.f, 89.f)));

			if (!Candidate.bSnapped)
			{
				if (!IsValid(Context.GroundActor))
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
			FHitResult GroundHit;
			if (!Context.World->LineTraceSingleByObjectType(GroundHit, TraceStart, TraceEnd, GroundParams, QueryParams))
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}

			if (FMath::Abs(GroundHit.ImpactPoint.Z - Candidate.Location.Z) > MaxSnappedGroundDeltaCm)
			{
				OutReason = EIFPlacementInvalidReason::InvalidLocation;
				return false;
			}
			if (GroundHit.ImpactNormal.Z < MinGroundNormalZ)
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
			const FIFSnapResult& Candidate = *Context.Candidate;
			const uint8 BuilderTeamRaw = Context.BuilderTeamId.GetId();

			AIFTerritory* Territory = nullptr;
			for (const FIFWorldCollisionBox& Box : CandBoxes)
			{
				const FVector2D HorizHalf = GetEffectiveHorizontalHalfExtent(Box);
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

			if (Context.bRequireHeroInTerritory)
			{
				if (!IsValid(Context.PlayerPawn) || !Territory->ContainsPoint2D(Context.PlayerPawn->GetActorLocation()))
				{
					OutReason = EIFPlacementInvalidReason::HeroNotInTerritory;
					return false;
				}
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
					// Elevated walkways clear standing soldiers and the capture flag underneath.
					if ((Box.WorldMinZ - Candidate.Location.Z) >= ElevatedFlagClearanceZCm)
					{
						continue;
					}
					const FVector TestCenter(Box.WorldCenter.X, Box.WorldCenter.Y, FlagZ);
					const FQuat TestRot = FRotator(0.f, Box.WorldRotation.Yaw, 0.f).Quaternion();
					const FVector2D HorizHalf = GetEffectiveHorizontalHalfExtent(Box);
					if (FlagZone->OverlapComponent(TestCenter, TestRot, FCollisionShape::MakeBox(FVector(HorizHalf.X, HorizHalf.Y, 120.f))))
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

			const bool bCandIsWalkway = (Data->PlacementRule == EIFPlacementRule::WallWalkwayOnly);
			const bool bCandIsCornerWalkway = (Data->PlacementRule == EIFPlacementRule::CornerWalkwayOnly);
			const bool bCandIsGateDoor = (Data->PlacementRule == EIFPlacementRule::GateOpeningOnly);
			const float CandRadius = EstimateFootprintRadius2D(Data);

			for (const AIFStructure* const Existing : AllAliveStructures)
			{
				if (!IsValid(Existing) || Existing == Context.RelocatingStructure)
				{
					continue;
				}

				if ((bCandIsCornerWalkway || bCandIsGateDoor) && Existing == Candidate.HostStructure.Get())
				{
					continue;
				}

				const UIFStructureDataAsset* const ExistDA = Existing->GetStructureData();
				const float BroadphaseRadius = CandRadius + EstimateFootprintRadius2D(ExistDA) + 80.f;
				if (FVector::DistSquared2D(Candidate.Location, Existing->GetActorLocation()) > FMath::Square(BroadphaseRadius))
				{
					continue;
				}

				const bool bExistIsWalkway = IsValid(ExistDA) && (ExistDA->PlacementRule == EIFPlacementRule::WallWalkwayOnly);
				const bool bExistIsCornerWalkway = IsValid(ExistDA) && (ExistDA->PlacementRule == EIFPlacementRule::CornerWalkwayOnly);
				const bool bAllowWalkwayCornerMiter = (bCandIsCornerWalkway && bExistIsWalkway) || (bCandIsWalkway && bExistIsCornerWalkway);

				bool bAllowWalkwayMiterByAngle = false;
				if (bCandIsWalkway && bExistIsWalkway)
				{
					const float YawDiff = FMath::Abs(FRotator::NormalizeAxis(Candidate.YawDegrees - Existing->GetActorRotation().Yaw));
					const bool bIsMiterAngle = FMath::IsNearlyEqual(YawDiff, 45.f, 6.f) || FMath::IsNearlyEqual(YawDiff, 135.f, 6.f);
					bAllowWalkwayMiterByAngle = bIsMiterAngle
						&& FVector::DistSquared2D(Candidate.Location, Existing->GetActorLocation()) > FMath::Square(WallMiterDistCm);
				}

				Scratch.ExistingBoxes.Reset();
				Existing->GetWorldCollisionBoxes(Scratch.ExistingBoxes);

				for (const FIFWorldCollisionBox& CB : CandBoxes)
				{
					for (const FIFWorldCollisionBox& EB : Scratch.ExistingBoxes)
					{
						// Allow walkway platform miter seams at corners while still blocking stair ramps from clipping decks or other ramps.
						if ((bAllowWalkwayCornerMiter || bAllowWalkwayMiterByAngle)
							&& CB.Role != EIFCollisionRole::WalkableRamp
							&& EB.Role != EIFCollisionRole::WalkableRamp)
						{
							continue;
						}
						if (!DoesWorldBoxOverlap(CB, EB))
						{
							continue;
						}
						if (IsAllowedWallEndpointJunction(Data, CB, ExistDA, EB)
							|| IsAllowedWalkwayWallAbutment(Data, CB, ExistDA, EB))
						{
							continue;
						}

						OutReason = EIFPlacementInvalidReason::BlockedByObstacle;
						return false;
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
					if (FMath::IsNearlyZero(Box.WorldRotation.Pitch, 0.5f) && FMath::IsNearlyZero(Box.WorldRotation.Roll, 0.5f))
					{
						const float NewMinZ = Box.WorldMinZ + LiftNeeded;
						if (Box.WorldMaxZ > NewMinZ + 4.f)
						{
							TestCenter.Z = 0.5f * (NewMinZ + Box.WorldMaxZ);
							TestHalf.Z = 0.5f * (Box.WorldMaxZ - NewMinZ);
						}
					}
					else
					{
						TestCenter.Z += LiftNeeded;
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

			const FCollisionObjectQueryParams PawnObjects = IFCollision::MakePawnObjectQueryParams();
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
				const bool bIsElevatedBox = (Box.WorldMinZ - Candidate.Location.Z) >= ElevatedDeckMinZCm;
				FVector TestCenter = Box.WorldCenter;
				FVector TestExtent = Box.HalfExtent;

				if (!bIsElevatedBox)
				{
					TestExtent = FVector(Box.HalfExtent.X + 20.f, Box.HalfExtent.Y + 20.f, FMath::Max(Box.HalfExtent.Z, 80.f));
				}
				else
				{
					// Test elevated decks at their actual Z and upward so ground units underneath do not block while units on adjacent decks do.
					const float DeckMaxZ = FMath::Max(Box.WorldMaxZ, Box.WorldMinZ + 90.f);
					TestCenter.Z = 0.5f * (Box.WorldMinZ + DeckMaxZ);
					TestExtent = FVector(Box.HalfExtent.X, Box.HalfExtent.Y, 0.5f * (DeckMaxZ - Box.WorldMinZ));
				}

				Scratch.OverlapResults.Reset();
				if (Context.World->OverlapMultiByObjectType(
					Scratch.OverlapResults,
					TestCenter,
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

		if (!ValidateAttachmentRule(Context, AllAliveStructures, OutReason))
		{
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
