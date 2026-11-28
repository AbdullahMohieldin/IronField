#include "Castle/IFBuildingSnapSolver.h"

#include "Castle/IFBuildingSnapInternal.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	using namespace IFBuildingSnapInternal;

	bool IsMountSurfaceCompatible(
		const UIFStructureDataAsset* PlacedData,
		const UIFStructureDataAsset* HostData,
		const FIFLateralMountSurface& Surf)
	{
		if (!IsValid(PlacedData) || !IsValid(HostData))
		{
			return false;
		}

		if (PlacedData->PlacementRule == EIFPlacementRule::CornerWalkwayOnly)
		{
			// CornerWalkway only mounts onto curved WallCorner arcs, never straight walls or walkway edges.
			return Surf.Kind == EIFMountSurfaceKind::CornerArc
				&& HostData->PlacementRule == EIFPlacementRule::FreeOrEndSnap
				&& !HostData->bSupportsGateDoor;
		}

		if (PlacedData->PlacementRule == EIFPlacementRule::WallWalkwayOnly)
		{
			if (PlacedData->bIsStairMount)
			{
				return Surf.Kind == EIFMountSurfaceKind::StraightWall
					|| Surf.Kind == EIFMountSurfaceKind::WalkwayOuterEdge;
			}
			return Surf.Kind == EIFMountSurfaceKind::StraightWall
				|| Surf.Kind == EIFMountSurfaceKind::CornerArc;
		}

		return false;
	}

	bool IsStraightWallSideOccupiedByWalkway(
		TArrayView<const AIFStructure* const> FriendlyStructures,
		const AIFStructure* WallHost,
		const FStraightWallBasis& Basis,
		float HostHalfThickness,
		int8 SideSign,
		const AIFStructure** OutOccupyingWalkway = nullptr)
	{
		if (OutOccupyingWalkway)
		{
			*OutOccupyingWalkway = nullptr;
		}

		for (const AIFStructure* const Struct : FriendlyStructures)
		{
			if (!IsValid(Struct) || Struct == WallHost)
			{
				continue;
			}

			const UIFStructureDataAsset* const StructDA = Struct->GetStructureData();
			if (!IsValid(StructDA) || StructDA->PlacementRule != EIFPlacementRule::WallWalkwayOnly)
			{
				continue;
			}

			const FVector2D Delta = FVector2D(Struct->GetActorLocation()) - Basis.Anchor;
			const float SignedPerp = FVector2D::DotProduct(Delta, Basis.Right);
			if ((SideSign > 0 && SignedPerp <= 0.f) || (SideSign < 0 && SignedPerp >= 0.f))
			{
				continue;
			}

			const float MaxMountDist = HostHalfThickness + StructDA->AttachmentDepthHalfExtent + 20.f;
			if (FMath::Abs(SignedPerp) > MaxMountDist)
			{
				continue;
			}

			if (FMath::Abs(FVector2D::DotProduct(Delta, Basis.Forward)) > WalkwayTangentialSlackCm)
			{
				continue;
			}

			if (FMath::Abs(FVector2D::DotProduct(Fwd2D(Struct->GetActorRotation().Yaw), Basis.Forward)) < 0.96f)
			{
				continue;
			}

			if (OutOccupyingWalkway)
			{
				*OutOccupyingWalkway = Struct;
			}
			return true;
		}

		return false;
	}

	float ApplyHostHysteresisDistSq(float RawDistSq, const AIFStructure* CandidateHost, const AIFStructure* PreviousHost)
	{
		if (!IsValid(PreviousHost) || CandidateHost != PreviousHost)
		{
			return RawDistSq;
		}

		const float AdjustedDist = FMath::Max(0.f, FMath::Sqrt(RawDistSq) - SnapHysteresisCm);
		return AdjustedDist * AdjustedDist;
	}

	int8 ResolveStickySideSign(float SignedValue, const AIFStructure* CandidateHost, const AIFStructure* PreviousHost, int8 PreviousSideSign)
	{
		if (IsValid(PreviousHost) && CandidateHost == PreviousHost && PreviousSideSign != 0)
		{
			if (PreviousSideSign > 0 && SignedValue > -SnapHysteresisCm)
			{
				return 1;
			}
			if (PreviousSideSign < 0 && SignedValue < SnapHysteresisCm)
			{
				return -1;
			}
		}
		return (SignedValue >= 0.f) ? 1 : -1;
	}

	int8 ResolveHoveredStraightWallSideSign(
		const FStraightWallBasis& Basis,
		const FVector& HoveredImpactNormal,
		const FVector& ViewRayOrigin,
		const AIFStructure* Host,
		const AIFStructure* PreviousHost,
		int8 PreviousSideSign)
	{
		// Prefer the aimed side face normal so cursor hits on a wall face never flip to the opposite side.
		const float NormalDot = FVector2D::DotProduct(FVector2D(HoveredImpactNormal), Basis.Right);
		if (FMath::Abs(NormalDot) > 0.25f)
		{
			return (NormalDot > 0.f) ? 1 : -1;
		}

		// When aiming at the horizontal top edge, fall back to which side of the wall plane the camera sits on.
		const float CameraSignedPerp = FVector2D::DotProduct(FVector2D(ViewRayOrigin) - Basis.Anchor, Basis.Right);
		return ResolveStickySideSign(CameraSignedPerp, Host, PreviousHost, PreviousSideSign);
	}

	int8 ResolveHoveredCornerArcSideSign(
		const FVector2D& WorldArcCenter,
		const FVector2D& MidRadial,
		const FVector2D& ArcMidPoint,
		const FVector& HoveredImpactPoint,
		const FVector& HoveredImpactNormal,
		const FVector& ViewRayOrigin,
		const AIFStructure* Host,
		const AIFStructure* PreviousHost,
		int8 PreviousSideSign)
	{
		const FVector2D LocalRadial = (FVector2D(HoveredImpactPoint) - WorldArcCenter).GetSafeNormal();
		if (!LocalRadial.IsNearlyZero())
		{
			const float RadialDot = FVector2D::DotProduct(FVector2D(HoveredImpactNormal), LocalRadial);
			if (RadialDot < -0.25f)
			{
				return 1;
			}
			if (RadialDot > 0.25f)
			{
				return -1;
			}
		}

		// Fall back to camera side of the corner arc's tangent plane when aiming at the top parapet.
		const float CameraInwardDist = -FVector2D::DotProduct(FVector2D(ViewRayOrigin) - ArcMidPoint, MidRadial);
		return ResolveStickySideSign(CameraInwardDist, Host, PreviousHost, PreviousSideSign);
	}

	void ComputePerpendicularWallJunction(
		const FIFModularConnector& TargetConn,
		const FVector2D& TargetNormal,
		float HostHalfThickness,
		float GhostHalfThickness,
		int32 SnapMode,
		FVector2D& OutJunctionAnchor,
		FVector2D& OutExtendDir)
	{
		OutJunctionAnchor = TargetConn.LocalPosition;
		OutExtendDir = TargetNormal;
		if (SnapMode == 0)
		{
			return;
		}

		OutExtendDir = (SnapMode == 1)
			? FVector2D(TargetNormal.Y, -TargetNormal.X)
			: FVector2D(-TargetNormal.Y, TargetNormal.X);
		// Shift half-thickness outward past the host end and inward from the outer corner edge so faces meet flush without overlap or gap.
		OutJunctionAnchor += TargetNormal * HostHalfThickness - OutExtendDir * GhostHalfThickness;
	}

	bool HasStoneWallBacking(
		TArrayView<const AIFStructure* const> FriendlyStructures,
		const FVector& WalkwayLocation,
		float WalkwayYaw,
		float WalkwayDepthHalfExtent,
		bool bAllowCornerArc,
		bool& OutIsCornerInnerWalkway,
		const AIFStructure** OutBackingHost = nullptr)
	{
		OutIsCornerInnerWalkway = false;
		if (OutBackingHost)
		{
			*OutBackingHost = nullptr;
		}

		const FVector2D WalkwayPos2D(WalkwayLocation);
		const FVector2D WalkwayFwd = Fwd2D(WalkwayYaw);
		const FVector2D WalkwayRight = Right2D(WalkwayYaw);

		for (const AIFStructure* const Host : FriendlyStructures)
		{
			const UIFStructureDataAsset* const HostDA = Host->GetStructureData();
			if (!IsValid(HostDA) || HostDA->MountSurfaces.IsEmpty())
			{
				continue;
			}

			const float BroadphaseRadius = EstimateFootprintRadius2D(HostDA) + WalkwayDepthHalfExtent + 180.f;
			if (FVector::DistSquared2D(WalkwayLocation, Host->GetActorLocation()) > FMath::Square(BroadphaseRadius))
			{
				continue;
			}

			const FVector2D HostLoc2D(Host->GetActorLocation());
			const float HostYaw = Host->GetActorRotation().Yaw;

			for (const FIFLateralMountSurface& Surf : HostDA->MountSurfaces)
			{
				if (Surf.Kind == EIFMountSurfaceKind::StraightWall)
				{
					const FStraightWallBasis Basis = ComputeStraightWallBasis(HostLoc2D, HostYaw, Surf);
					if (FMath::Abs(FVector2D::DotProduct(WalkwayFwd, Basis.Forward)) < 0.96f)
					{
						continue;
					}

					const FVector2D Delta = WalkwayPos2D - Basis.Anchor;
					if (FMath::Abs(FVector2D::DotProduct(Delta, Basis.Forward)) > Surf.HalfLength + 45.f)
					{
						continue;
					}

					const float SignedPerp = FVector2D::DotProduct(Delta, Basis.Right);
					const float ExpectedDist = WalkwayDepthHalfExtent + Surf.HalfThickness;
					if (FMath::Abs(FMath::Abs(SignedPerp) - ExpectedDist) > 16.f)
					{
						continue;
					}

					// Corbel (-Y = -WalkwayRight) must face toward the backing stone wall.
					const FVector2D ToWall = (Basis.Anchor - WalkwayPos2D).GetSafeNormal();
					if (FVector2D::DotProduct(-WalkwayRight, ToWall) > 0.85f)
					{
						if (OutBackingHost)
						{
							*OutBackingHost = Host;
						}
						return true;
					}
				}
				else if (bAllowCornerArc && Surf.Kind == EIFMountSurfaceKind::CornerArc)
				{
					const FVector2D WorldArcCenter = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
					const FVector2D MidRadial = ComputeCornerArcMidRadial(HostYaw);

					for (const bool bCheckInner : { true, false })
					{
						FVector ExpectedLoc;
						float ExpectedYaw = 0.f;
						ComputeCornerArcWalkwayPose(
							WorldArcCenter,
							MidRadial,
							HostYaw,
							Host->GetActorLocation().Z,
							Surf,
							WalkwayDepthHalfExtent,
							bCheckInner,
							ExpectedLoc,
							ExpectedYaw);

						if (FVector2D::DistSquared(WalkwayPos2D, FVector2D(ExpectedLoc)) <= FMath::Square(25.f)
							&& FMath::Abs(FRotator::NormalizeAxis(WalkwayYaw - ExpectedYaw)) < 10.f)
						{
							OutIsCornerInnerWalkway = bCheckInner;
							if (OutBackingHost)
							{
								*OutBackingHost = Host;
							}
							return true;
						}
					}
				}
			}
		}

		return false;
	}

	bool TrySnapEndToEndChannel(
		TArrayView<const AIFStructure* const> FriendlyStructures,
		const UIFStructureDataAsset* Data,
		EIFConnectorChannel Channel,
		const FVector& CursorGroundLocation,
		int32 ConnectorFlipIndex,
		float SnapRadiusCm,
		bool bPreserveHostOrientation,
		const AIFStructure* PreviousSnapHost,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutResult)
	{
		TArray<FIFModularConnector, TInlineAllocator<8>> GhostChannelConnectors;
		for (const FIFModularConnector& Conn : Data->Connectors)
		{
			if (Conn.Channel == Channel)
			{
				GhostChannelConnectors.Add(Conn);
			}
		}
		if (GhostChannelConnectors.IsEmpty())
		{
			return false;
		}

		const bool bPerpWallMode = !bPreserveHostOrientation
			&& (Data->SnappedRotationMode == EIFSnappedRotationMode::PerpendicularWallEnd);
		const int32 PerpSnapMode = bPerpWallMode ? (((ConnectorFlipIndex % 3) + 3) % 3) : 0;

		const float ClampedSnapRadius = FMath::Max(50.f, SnapRadiusCm);
		float BestScoreDistSq = FMath::Square(ClampedSnapRadius);
		const AIFStructure* BestTargetStruct = nullptr;
		FIFModularConnector BestTargetConn;

		for (const AIFStructure* const TargetStruct : FriendlyStructures)
		{
			const UIFStructureDataAsset* const TargetDA = TargetStruct->GetStructureData();
			if (!IsValid(TargetDA) || TargetDA->Connectors.IsEmpty())
			{
				continue;
			}

			const float BroadphaseRadius = EstimateFootprintRadius2D(TargetDA) + ClampedSnapRadius + WalkwayTangentialSlackCm;
			if (FVector::DistSquared2D(CursorGroundLocation, TargetStruct->GetActorLocation()) > FMath::Square(BroadphaseRadius))
			{
				continue;
			}

			Scratch.TargetConnectors.Reset();
			TargetStruct->GetWorldConnectors(Scratch.TargetConnectors);

			for (const FIFModularConnector& TargetConn : Scratch.TargetConnectors)
			{
				if (TargetConn.Channel != Channel)
				{
					continue;
				}

				const float RawDistSq = FVector2D::DistSquared(FVector2D(CursorGroundLocation), TargetConn.LocalPosition);
				if (RawDistSq >= FMath::Square(ClampedSnapRadius))
				{
					continue;
				}

				const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, TargetStruct, PreviousSnapHost);
				if (ScoreDistSq >= BestScoreDistSq)
				{
					continue;
				}

				// Skip connectors whose outward space along the active snap direction is already occupied on this channel.
				const FVector2D TargetNormal = TargetConn.LocalOutwardNormal.GetSafeNormal();
				FVector2D JunctionAnchor = TargetConn.LocalPosition;
				FVector2D ProbeDir = TargetNormal;
				if (bPerpWallMode && PerpSnapMode != 0)
				{
					ComputePerpendicularWallJunction(
						TargetConn,
						TargetNormal,
						TargetDA->AttachmentDepthHalfExtent,
						Data->AttachmentDepthHalfExtent,
						PerpSnapMode,
						JunctionAnchor,
						ProbeDir);
				}
				const FVector2D ProbePos = JunctionAnchor + ProbeDir * ConnectorOccupancyProbeCm;

				bool bOccupied = false;
				for (const AIFStructure* const OtherStruct : FriendlyStructures)
				{
					if (OtherStruct == TargetStruct)
					{
						continue;
					}
					const UIFStructureDataAsset* const OtherDA = OtherStruct->GetStructureData();
					if (!IsValid(OtherDA))
					{
						continue;
					}

					const float OtherRadius = EstimateFootprintRadius2D(OtherDA) + WalkwayTangentialSlackCm;
					if (FVector2D::DistSquared(ProbePos, FVector2D(OtherStruct->GetActorLocation())) > FMath::Square(OtherRadius))
					{
						continue;
					}

					const bool bSharesChannel = OtherDA->Connectors.ContainsByPredicate(
						[Channel](const FIFModularConnector& C) { return C.Channel == Channel; });
					if (!bSharesChannel)
					{
						continue;
					}

					Scratch.OtherBoxes.Reset();
					OtherStruct->GetWorldCollisionBoxes(Scratch.OtherBoxes);
					if (IsPointInsideAnyBox2D(ProbePos, Scratch.OtherBoxes))
					{
						bOccupied = true;
						break;
					}
				}

				if (bOccupied)
				{
					continue;
				}

				BestScoreDistSq = ScoreDistSq;
				BestTargetStruct = TargetStruct;
				BestTargetConn = TargetConn;
			}
		}

		if (!IsValid(BestTargetStruct))
		{
			return false;
		}

		const FVector2D TargetNormal = BestTargetConn.LocalOutwardNormal.GetSafeNormal();
		const float TargetAngleRad = FMath::Atan2(-TargetNormal.Y, -TargetNormal.X);

		if (bPerpWallMode)
		{
			const FIFModularConnector& GhostConn = GhostChannelConnectors[0];
			const float GhostAngleRad = FMath::Atan2(GhostConn.LocalOutwardNormal.Y, GhostConn.LocalOutwardNormal.X);
			const float YawOffsetDeg = (PerpSnapMode == 1) ? -90.f : ((PerpSnapMode == 2) ? 90.f : 0.f);
			const float RequiredYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - GhostAngleRad) + YawOffsetDeg);

			const UIFStructureDataAsset* const TargetDA = BestTargetStruct->GetStructureData();
			const float HostHalfThickness = IsValid(TargetDA) ? TargetDA->AttachmentDepthHalfExtent : Data->AttachmentDepthHalfExtent;
			FVector2D JunctionAnchor;
			FVector2D ExtendDir;
			ComputePerpendicularWallJunction(
				BestTargetConn,
				TargetNormal,
				HostHalfThickness,
				Data->AttachmentDepthHalfExtent,
				PerpSnapMode,
				JunctionAnchor,
				ExtendDir);

			const FVector2D RotatedLocal = Rotate2D(GhostConn.LocalPosition, RequiredYaw);
			OutResult.bSnapped = true;
			OutResult.Location = FVector(
				JunctionAnchor.X - RotatedLocal.X,
				JunctionAnchor.Y - RotatedLocal.Y,
				BestTargetStruct->GetActorLocation().Z);
			OutResult.YawDegrees = RequiredYaw;
			OutResult.HostStructure = BestTargetStruct;
			return true;
		}

		int32 ChosenIdx = ((ConnectorFlipIndex % GhostChannelConnectors.Num()) + GhostChannelConnectors.Num()) % GhostChannelConnectors.Num();
		if (bPreserveHostOrientation)
		{
			const float HostYaw = BestTargetStruct->GetActorRotation().Yaw;
			float BestYawDiff = MAX_flt;
			for (int32 Idx = 0; Idx < GhostChannelConnectors.Num(); ++Idx)
			{
				const FIFModularConnector& CandConn = GhostChannelConnectors[Idx];
				const float CandGhostAngleRad = FMath::Atan2(CandConn.LocalOutwardNormal.Y, CandConn.LocalOutwardNormal.X);
				const float CandYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - CandGhostAngleRad));
				const float YawDiff = FMath::Abs(FRotator::NormalizeAxis(CandYaw - HostYaw));
				if (YawDiff < BestYawDiff)
				{
					BestYawDiff = YawDiff;
					ChosenIdx = Idx;
				}
			}
		}

		const FIFModularConnector& GhostConn = GhostChannelConnectors[ChosenIdx];
		const float GhostAngleRad = FMath::Atan2(GhostConn.LocalOutwardNormal.Y, GhostConn.LocalOutwardNormal.X);
		const float RequiredYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - GhostAngleRad));

		const FVector2D RotatedLocal = Rotate2D(GhostConn.LocalPosition, RequiredYaw);
		OutResult.bSnapped = true;
		OutResult.Location = FVector(
			BestTargetConn.LocalPosition.X - RotatedLocal.X,
			BestTargetConn.LocalPosition.Y - RotatedLocal.Y,
			BestTargetStruct->GetActorLocation().Z);
		OutResult.YawDegrees = RequiredYaw;
		OutResult.HostStructure = BestTargetStruct;
		return true;
	}

	bool SolveEndSnap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutResult)
	{
		if (Query.Data->Connectors.IsEmpty())
		{
			return false;
		}

		FIFSnapResult SnapRes;
		if (!TrySnapEndToEndChannel(
			FriendlyStructures,
			Query.Data,
			Query.Data->Connectors[0].Channel,
			Query.CursorGroundLocation,
			Query.ConnectorFlipIndex,
			Query.SnapRadiusCm,
			/*bPreserveHostOrientation=*/false,
			Query.PreviousSnapHost,
			Scratch,
			SnapRes))
		{
			return false;
		}

		const UIFStructureDataAsset* const HostDA = SnapRes.HostStructure.IsValid() ? SnapRes.HostStructure->GetStructureData() : nullptr;
		const bool bHostIsCorner = IsValid(HostDA) && HostDA->MountSurfaces.ContainsByPredicate(
			[](const FIFLateralMountSurface& S) { return S.Kind == EIFMountSurfaceKind::CornerArc; });
		SnapRes.SnapState = bHostIsCorner ? EIFPlacementSnapState::SnappedToCorner : EIFPlacementSnapState::SnappedToWall;
		OutResult = SnapRes;
		return true;
	}

	FIFSnapResult BuildCornerWalkwaySnapResult(const AIFStructure* Host, const FVector2D& WorldArcCenter, float HostYaw, float HostZ)
	{
		FIFSnapResult Res;
		Res.bSnapped = true;
		Res.Location = FVector(WorldArcCenter.X, WorldArcCenter.Y, HostZ);
		Res.YawDegrees = FRotator::NormalizeAxis(HostYaw + CornerArcWalkwayYawOffsetDeg);
		Res.HostStructure = Host;
		Res.bIsCornerInnerWalkway = true;
		Res.bBackedByStoneWall = true;
		Res.SideSign = 1;
		Res.SnapState = EIFPlacementSnapState::SnappedToCorner;
		return Res;
	}

	bool SolveCornerWalkwaySnap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapResult& OutResult)
	{
		if (IsValid(Query.HoveredStructure) && FriendlyStructures.Contains(Query.HoveredStructure))
		{
			const UIFStructureDataAsset* const HoveredDA = Query.HoveredStructure->GetStructureData();
			if (IsValid(HoveredDA))
			{
				const FVector HostLoc = Query.HoveredStructure->GetActorLocation();
				const FVector2D HostLoc2D(HostLoc);
				const float HostYaw = Query.HoveredStructure->GetActorRotation().Yaw;

				for (const FIFLateralMountSurface& Surf : HoveredDA->MountSurfaces)
				{
					if (IsMountSurfaceCompatible(Query.Data, HoveredDA, Surf) && Surf.Kind == EIFMountSurfaceKind::CornerArc)
					{
						const FVector2D WorldArcCenter = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
						OutResult = BuildCornerWalkwaySnapResult(Query.HoveredStructure, WorldArcCenter, HostYaw, HostLoc.Z);
						return true;
					}
				}

				// Directly aiming at an incompatible structure (e.g. a straight Wall) must never snap CornerWalkway onto it.
				return false;
			}
		}

		const FVector2D Cursor2D(Query.CursorGroundLocation);
		const float ClampedRadius = FMath::Max(100.f, Query.MountSnapRadiusCm);
		float BestScoreDistSq = FMath::Square(ClampedRadius);
		FIFSnapResult BestCornerSnap;

		for (const AIFStructure* const Host : FriendlyStructures)
		{
			const UIFStructureDataAsset* const HostDA = Host->GetStructureData();
			if (!IsValid(HostDA) || HostDA->MountSurfaces.IsEmpty())
			{
				continue;
			}

			const FVector HostLoc = Host->GetActorLocation();
			const float BroadphaseRadius = EstimateFootprintRadius2D(HostDA) + ClampedRadius + 120.f;
			if (FVector::DistSquared2D(Query.CursorGroundLocation, HostLoc) > FMath::Square(BroadphaseRadius))
			{
				continue;
			}

			const FVector2D HostLoc2D(HostLoc);
			const float HostYaw = Host->GetActorRotation().Yaw;

			for (const FIFLateralMountSurface& Surf : HostDA->MountSurfaces)
			{
				if (!IsMountSurfaceCompatible(Query.Data, HostDA, Surf) || Surf.Kind != EIFMountSurfaceKind::CornerArc)
				{
					continue;
				}

				const FVector2D WorldArcCenter = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
				const FVector2D MidRadial = ComputeCornerArcMidRadial(HostYaw);
				const FVector2D ArcMidPoint = WorldArcCenter + MidRadial * Surf.ArcMidRadius;

				const float RawDistSq = FMath::Min(
					FVector2D::DistSquared(Cursor2D, ArcMidPoint),
					FVector2D::DistSquared(Cursor2D, WorldArcCenter + MidRadial * (Surf.ArcMidRadius * 0.55f)));
				if (RawDistSq >= FMath::Square(ClampedRadius))
				{
					continue;
				}

				const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, Host, Query.PreviousSnapHost);
				if (ScoreDistSq < BestScoreDistSq)
				{
					BestScoreDistSq = ScoreDistSq;
					BestCornerSnap = BuildCornerWalkwaySnapResult(Host, WorldArcCenter, HostYaw, HostLoc.Z);
				}
			}
		}

		if (BestCornerSnap.bSnapped)
		{
			OutResult = BestCornerSnap;
			return true;
		}
		return false;
	}

	FIFSnapResult BuildGateDoorSnapResult(const AIFStructure* HostGate)
	{
		FIFSnapResult Res;
		Res.bSnapped = true;
		Res.Location = HostGate->GetActorLocation();
		Res.YawDegrees = HostGate->GetActorRotation().Yaw;
		Res.HostStructure = HostGate;
		Res.bBackedByStoneWall = true;
		Res.SideSign = 0;
		Res.SnapState = EIFPlacementSnapState::SnappedToGate;
		return Res;
	}

	bool SolveGateDoorSnap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapResult& OutResult)
	{
		if (IsValid(Query.HoveredStructure) && FriendlyStructures.Contains(Query.HoveredStructure))
		{
			const AIFStructure* TargetGate = Query.HoveredStructure;
			if (const AIFGateDoor* const HoveredDoor = Cast<AIFGateDoor>(TargetGate))
			{
				TargetGate = HoveredDoor->GetHostGate();
			}

			if (IsValid(TargetGate) && FriendlyStructures.Contains(TargetGate))
			{
				const UIFStructureDataAsset* const HostDA = TargetGate->GetStructureData();
				if (IsValid(HostDA) && HostDA->bSupportsGateDoor)
				{
					OutResult = BuildGateDoorSnapResult(TargetGate);
					return true;
				}
			}
		}

		const FVector2D Cursor2D(Query.CursorGroundLocation);
		const float ClampedRadius = FMath::Max(120.f, Query.MountSnapRadiusCm);
		float BestScoreDistSq = FMath::Square(ClampedRadius);
		FIFSnapResult BestGateSnap;

		for (const AIFStructure* const Host : FriendlyStructures)
		{
			const UIFStructureDataAsset* const HostDA = Host->GetStructureData();
			if (!IsValid(HostDA) || !HostDA->bSupportsGateDoor)
			{
				continue;
			}

			const float RawDistSq = FVector2D::DistSquared(Cursor2D, FVector2D(Host->GetActorLocation()));
			if (RawDistSq >= FMath::Square(ClampedRadius))
			{
				continue;
			}

			const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, Host, Query.PreviousSnapHost);
			if (ScoreDistSq < BestScoreDistSq)
			{
				BestScoreDistSq = ScoreDistSq;
				BestGateSnap = BuildGateDoorSnapResult(Host);
			}
		}

		if (BestGateSnap.bSnapped)
		{
			OutResult = BestGateSnap;
			return true;
		}
		return false;
	}

	void ComputeStairOrWalkwayPlacement(
		const FIFSnapQuery& Query,
		const FStraightWallBasis& Basis,
		int8 SideSign,
		float HostHalfThickness,
		float HostZ,
		FVector& OutLocation,
		float& OutYaw)
	{
		const float BaseYaw = (SideSign > 0) ? Basis.SurfYaw : FRotator::NormalizeAxis(Basis.SurfYaw + 180.f);
		const FVector2D OutwardDir = Basis.Right * static_cast<float>(SideSign);
		const FVector2D TangentDir = (SideSign > 0) ? Basis.Forward : -Basis.Forward;

		if (!Query.Data->bIsStairMount)
		{
			const FVector2D Pos2D = Basis.Anchor + OutwardDir * (HostHalfThickness + Query.Data->AttachmentDepthHalfExtent);
			OutLocation = FVector(Pos2D.X, Pos2D.Y, HostZ);
			OutYaw = BaseYaw;
			return;
		}

		const int32 StairRotMode = (Query.Data->SnappedRotationMode == EIFSnappedRotationMode::StairParallel3Way)
			? (((Query.ConnectorFlipIndex % 3) + 3) % 3)
			: 0;
		if (StairRotMode == 0)
		{
			const FVector2D Pos2D = Basis.Anchor + OutwardDir * (HostHalfThickness + Query.Data->AttachmentDepthHalfExtent);
			OutLocation = FVector(Pos2D.X, Pos2D.Y, HostZ);
			OutYaw = BaseYaw;
		}
		else
		{
			const float TopDeckHalfLength = GetLargestWalkableDeckHalfExtentX(Query.Data);
			const float LateralOffset = HostHalfThickness + TopDeckHalfLength;
			const float TangentialSign = (StairRotMode == 1) ? 1.f : -1.f;
			const FVector2D Pos2D = Basis.Anchor
				+ OutwardDir * LateralOffset
				+ TangentDir * (TangentialSign * Query.Data->StairParallelLandingShift);
			OutLocation = FVector(Pos2D.X, Pos2D.Y, HostZ);
			OutYaw = FRotator::NormalizeAxis(BaseYaw + ((StairRotMode == 1) ? 90.f : -90.f));
		}
	}

	bool TryBuildWalkwayOuterEdgeSnap(
		const FIFSnapQuery& Query,
		const AIFStructure* WalkwayHost,
		const FIFLateralMountSurface& EdgeSurf,
		FIFSnapResult& OutEdgeSnap)
	{
		if (!IsValid(WalkwayHost) || EdgeSurf.Kind != EIFMountSurfaceKind::WalkwayOuterEdge || !EdgeSurf.bAllowPositiveSide)
		{
			return false;
		}

		const FVector HostLoc = WalkwayHost->GetActorLocation();
		const FStraightWallBasis Basis = ComputeStraightWallBasis(FVector2D(HostLoc), WalkwayHost->GetActorRotation().Yaw, EdgeSurf);
		FVector CandLoc = FVector::ZeroVector;
		float CandYaw = 0.f;
		ComputeStairOrWalkwayPlacement(Query, Basis, /*SideSign=*/1, EdgeSurf.HalfThickness, HostLoc.Z, CandLoc, CandYaw);

		OutEdgeSnap = FIFSnapResult();
		OutEdgeSnap.bSnapped = true;
		OutEdgeSnap.Location = CandLoc;
		OutEdgeSnap.YawDegrees = CandYaw;
		OutEdgeSnap.HostStructure = WalkwayHost;
		OutEdgeSnap.bIsCornerInnerWalkway = false;
		OutEdgeSnap.bBackedByStoneWall = true;
		OutEdgeSnap.SideSign = 1;
		OutEdgeSnap.SnapState = EIFPlacementSnapState::SnappedToWalkway;
		return true;
	}

	bool TryBuildWalkwayChainSnap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		const FVector& ChainAnchor,
		float ChainRadius,
		bool bAllowCornerArc,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutChainSnap)
	{
		if (!TrySnapEndToEndChannel(
			FriendlyStructures,
			Query.Data,
			EIFConnectorChannel::WoodWalkway,
			ChainAnchor,
			0,
			ChainRadius,
			/*bPreserveHostOrientation=*/true,
			Query.PreviousSnapHost,
			Scratch,
			OutChainSnap))
		{
			return false;
		}

		bool bChainCornerInner = false;
		const AIFStructure* BackingHost = nullptr;
		if (!HasStoneWallBacking(
			FriendlyStructures,
			OutChainSnap.Location,
			OutChainSnap.YawDegrees,
			Query.Data->AttachmentDepthHalfExtent,
			bAllowCornerArc,
			bChainCornerInner,
			&BackingHost))
		{
			return false;
		}

		OutChainSnap.bIsCornerInnerWalkway = bChainCornerInner;
		OutChainSnap.bBackedByStoneWall = true;
		OutChainSnap.HostStructure = IsValid(BackingHost) ? BackingHost : OutChainSnap.HostStructure.Get();
		if (OutChainSnap.HostStructure.IsValid())
		{
			OutChainSnap.Location.Z = OutChainSnap.HostStructure->GetActorLocation().Z;
		}
		OutChainSnap.SnapState = bChainCornerInner ? EIFPlacementSnapState::SnappedToCorner : EIFPlacementSnapState::SnappedToWalkway;
		return true;
	}

	bool SolveWallWalkwaySnap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutResult)
	{
		const bool bIsStairs = Query.Data->bIsStairMount;
		const bool bAllowCornerArc = !bIsStairs;

		if (IsValid(Query.HoveredStructure) && FriendlyStructures.Contains(Query.HoveredStructure))
		{
			const AIFStructure* const Hovered = Query.HoveredStructure;
			const UIFStructureDataAsset* const HoveredDA = Hovered->GetStructureData();
			if (IsValid(HoveredDA))
			{
				const FVector HostLoc = Hovered->GetActorLocation();
				const FVector2D HostLoc2D(HostLoc);
				const float HostYaw = Hovered->GetActorRotation().Yaw;
				const FVector2D Impact2D(Query.HoveredImpactPoint);

				FIFSnapResult HoveredWallSnap;
				float BestHoveredSurfDistSq = MAX_flt;

				for (const FIFLateralMountSurface& Surf : HoveredDA->MountSurfaces)
				{
					if (!IsMountSurfaceCompatible(Query.Data, HoveredDA, Surf))
					{
						continue;
					}

					if (Surf.Kind == EIFMountSurfaceKind::WalkwayOuterEdge)
					{
						FIFSnapResult EdgeSnap;
						if (TryBuildWalkwayOuterEdgeSnap(Query, Hovered, Surf, EdgeSnap))
						{
							const float SurfDistSq = FVector2D::DistSquared(Impact2D, FVector2D(EdgeSnap.Location));
							if (SurfDistSq < BestHoveredSurfDistSq)
							{
								BestHoveredSurfDistSq = SurfDistSq;
								HoveredWallSnap = EdgeSnap;
							}
						}
					}
					else if (Surf.Kind == EIFMountSurfaceKind::StraightWall)
					{
						const FStraightWallBasis Basis = ComputeStraightWallBasis(HostLoc2D, HostYaw, Surf);
						const int8 SideSign = ResolveHoveredStraightWallSideSign(
							Basis,
							Query.HoveredImpactNormal,
							Query.ViewRayOrigin,
							Hovered,
							Query.PreviousSnapHost,
							Query.PreviousSideSign);
						if ((SideSign > 0 && !Surf.bAllowPositiveSide) || (SideSign < 0 && !Surf.bAllowNegativeSide))
						{
							continue;
						}

						if (bIsStairs)
						{
							const AIFStructure* OccupyingWalkway = nullptr;
							if (IsStraightWallSideOccupiedByWalkway(FriendlyStructures, Hovered, Basis, Surf.HalfThickness, SideSign, &OccupyingWalkway))
							{
								// Redirect stairs aimed at a wall with an existing WoodenWalkway onto that walkway's outer edge.
								const UIFStructureDataAsset* const OccDA = IsValid(OccupyingWalkway) ? OccupyingWalkway->GetStructureData() : nullptr;
								if (IsValid(OccDA))
								{
									for (const FIFLateralMountSurface& OccSurf : OccDA->MountSurfaces)
									{
										if (IsMountSurfaceCompatible(Query.Data, OccDA, OccSurf) && OccSurf.Kind == EIFMountSurfaceKind::WalkwayOuterEdge)
										{
											FIFSnapResult EdgeSnap;
											if (TryBuildWalkwayOuterEdgeSnap(Query, OccupyingWalkway, OccSurf, EdgeSnap))
											{
												const float SurfDistSq = FVector2D::DistSquared(Impact2D, Basis.Anchor);
												if (SurfDistSq < BestHoveredSurfDistSq)
												{
													BestHoveredSurfDistSq = SurfDistSq;
													HoveredWallSnap = EdgeSnap;
												}
												break;
											}
										}
									}
								}
								continue;
							}
						}

						const float SurfDistSq = FVector2D::DistSquared(Impact2D, Basis.Anchor);
						if (SurfDistSq < BestHoveredSurfDistSq)
						{
							BestHoveredSurfDistSq = SurfDistSq;
							FVector CandLoc = FVector::ZeroVector;
							float CandYaw = 0.f;
							ComputeStairOrWalkwayPlacement(Query, Basis, SideSign, Surf.HalfThickness, HostLoc.Z, CandLoc, CandYaw);
							HoveredWallSnap = FIFSnapResult();
							HoveredWallSnap.bSnapped = true;
							HoveredWallSnap.Location = CandLoc;
							HoveredWallSnap.YawDegrees = CandYaw;
							HoveredWallSnap.HostStructure = Hovered;
							HoveredWallSnap.bIsCornerInnerWalkway = false;
							HoveredWallSnap.bBackedByStoneWall = true;
							HoveredWallSnap.SideSign = SideSign;
							HoveredWallSnap.SnapState = EIFPlacementSnapState::SnappedToWall;
						}
					}
					else if (bAllowCornerArc && Surf.Kind == EIFMountSurfaceKind::CornerArc)
					{
						const FVector2D WorldArcCenter = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
						const FVector2D MidRadial = ComputeCornerArcMidRadial(HostYaw);
						const FVector2D ArcMidPoint = WorldArcCenter + MidRadial * Surf.ArcMidRadius;
						const int8 SideSign = ResolveHoveredCornerArcSideSign(
							WorldArcCenter,
							MidRadial,
							ArcMidPoint,
							Query.HoveredImpactPoint,
							Query.HoveredImpactNormal,
							Query.ViewRayOrigin,
							Hovered,
							Query.PreviousSnapHost,
							Query.PreviousSideSign);
						const bool bInnerSide = (SideSign > 0);
						if ((bInnerSide && !Surf.bAllowPositiveSide) || (!bInnerSide && !Surf.bAllowNegativeSide))
						{
							continue;
						}

						const float SurfDistSq = FVector2D::DistSquared(Impact2D, ArcMidPoint);
						if (SurfDistSq < BestHoveredSurfDistSq)
						{
							BestHoveredSurfDistSq = SurfDistSq;
							HoveredWallSnap = FIFSnapResult();
							HoveredWallSnap.bSnapped = true;
							ComputeCornerArcWalkwayPose(
								WorldArcCenter,
								MidRadial,
								HostYaw,
								HostLoc.Z,
								Surf,
								Query.Data->AttachmentDepthHalfExtent,
								bInnerSide,
								HoveredWallSnap.Location,
								HoveredWallSnap.YawDegrees);
							HoveredWallSnap.bIsCornerInnerWalkway = bInnerSide;
							HoveredWallSnap.HostStructure = Hovered;
							HoveredWallSnap.bBackedByStoneWall = true;
							HoveredWallSnap.SideSign = SideSign;
							HoveredWallSnap.SnapState = EIFPlacementSnapState::SnappedToCorner;
						}
					}
				}

				if (HoveredWallSnap.bSnapped)
				{
					OutResult = HoveredWallSnap;
					return true;
				}

				if (HoveredDA->PlacementRule == EIFPlacementRule::WallWalkwayOnly)
				{
					FIFSnapResult ChainSnap;
					const FVector HoveredChainAnchor(Query.HoveredImpactPoint.X, Query.HoveredImpactPoint.Y, HostLoc.Z);
					if (TryBuildWalkwayChainSnap(
						Query,
						FriendlyStructures,
						HoveredChainAnchor,
						FMath::Max(Query.SnapRadiusCm, Query.MountSnapRadiusCm),
						bAllowCornerArc,
						Scratch,
						ChainSnap))
					{
						OutResult = ChainSnap;
						return true;
					}
				}
			}
		}

		const FVector2D Cursor2D(Query.CursorGroundLocation);
		const float ClampedRadius = FMath::Max(100.f, Query.MountSnapRadiusCm);
		float BestScoreDistSq = FMath::Square(ClampedRadius);
		FIFSnapResult BestWallSnap;

		for (const AIFStructure* const Host : FriendlyStructures)
		{
			const UIFStructureDataAsset* const HostDA = Host->GetStructureData();
			if (!IsValid(HostDA) || HostDA->MountSurfaces.IsEmpty())
			{
				continue;
			}

			const FVector HostLoc = Host->GetActorLocation();
			const float BroadphaseRadius = EstimateFootprintRadius2D(HostDA) + ClampedRadius + 140.f;
			if (FVector::DistSquared2D(Query.CursorGroundLocation, HostLoc) > FMath::Square(BroadphaseRadius))
			{
				continue;
			}

			const FVector2D HostLoc2D(HostLoc);
			const float HostYaw = Host->GetActorRotation().Yaw;

			for (const FIFLateralMountSurface& Surf : HostDA->MountSurfaces)
			{
				if (!IsMountSurfaceCompatible(Query.Data, HostDA, Surf))
				{
					continue;
				}

				if (Surf.Kind == EIFMountSurfaceKind::WalkwayOuterEdge)
				{
					const FStraightWallBasis Basis = ComputeStraightWallBasis(HostLoc2D, HostYaw, Surf);
					const FVector2D Delta = Cursor2D - Basis.Anchor;
					if (FMath::Abs(FVector2D::DotProduct(Delta, Basis.Forward)) > Surf.HalfLength + 90.f)
					{
						continue;
					}

					FIFSnapResult EdgeSnap;
					if (!TryBuildWalkwayOuterEdgeSnap(Query, Host, Surf, EdgeSnap))
					{
						continue;
					}

					const float RawDistSq = FVector2D::DistSquared(Cursor2D, FVector2D(EdgeSnap.Location));
					if (RawDistSq >= FMath::Square(ClampedRadius))
					{
						continue;
					}

					const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, Host, Query.PreviousSnapHost);
					if (ScoreDistSq < BestScoreDistSq)
					{
						BestScoreDistSq = ScoreDistSq;
						BestWallSnap = EdgeSnap;
					}
				}
				else if (Surf.Kind == EIFMountSurfaceKind::StraightWall)
				{
					const FStraightWallBasis Basis = ComputeStraightWallBasis(HostLoc2D, HostYaw, Surf);
					const FVector2D Delta = Cursor2D - Basis.Anchor;
					if (FMath::Abs(FVector2D::DotProduct(Delta, Basis.Forward)) > Surf.HalfLength + 90.f)
					{
						continue;
					}

					const float SignedPerp = FVector2D::DotProduct(Delta, Basis.Right);
					const int8 SideSign = ResolveStickySideSign(SignedPerp, Host, Query.PreviousSnapHost, Query.PreviousSideSign);
					if ((SideSign > 0 && !Surf.bAllowPositiveSide) || (SideSign < 0 && !Surf.bAllowNegativeSide))
					{
						continue;
					}

					if (bIsStairs && IsStraightWallSideOccupiedByWalkway(FriendlyStructures, Host, Basis, Surf.HalfThickness, SideSign))
					{
						continue;
					}

					const FVector2D CandPos2D = Basis.Anchor + Basis.Right * (static_cast<float>(SideSign) * (Surf.HalfThickness + Query.Data->AttachmentDepthHalfExtent));
					const float RawDistSq = FVector2D::DistSquared(Cursor2D, CandPos2D);
					if (RawDistSq >= FMath::Square(ClampedRadius))
					{
						continue;
					}

					const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, Host, Query.PreviousSnapHost);
					if (ScoreDistSq < BestScoreDistSq)
					{
						BestScoreDistSq = ScoreDistSq;
						FVector CandLoc = FVector::ZeroVector;
						float CandYaw = 0.f;
						ComputeStairOrWalkwayPlacement(Query, Basis, SideSign, Surf.HalfThickness, HostLoc.Z, CandLoc, CandYaw);
						BestWallSnap.bSnapped = true;
						BestWallSnap.Location = CandLoc;
						BestWallSnap.YawDegrees = CandYaw;
						BestWallSnap.HostStructure = Host;
						BestWallSnap.bIsCornerInnerWalkway = false;
						BestWallSnap.bBackedByStoneWall = true;
						BestWallSnap.SideSign = SideSign;
						BestWallSnap.SnapState = EIFPlacementSnapState::SnappedToWall;
					}
				}
				else if (bAllowCornerArc && Surf.Kind == EIFMountSurfaceKind::CornerArc)
				{
					const FVector2D WorldArcCenter = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
					const FVector2D MidRadial = ComputeCornerArcMidRadial(HostYaw);
					const FVector2D ArcMidPoint = WorldArcCenter + MidRadial * Surf.ArcMidRadius;

					const float RawDistToCornerSq = FVector2D::DistSquared(Cursor2D, ArcMidPoint);
					if (RawDistToCornerSq >= FMath::Square(ClampedRadius))
					{
						continue;
					}

					const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistToCornerSq, Host, Query.PreviousSnapHost);
					if (ScoreDistSq >= BestScoreDistSq)
					{
						continue;
					}

					const float CursorRadius = FVector2D::Distance(Cursor2D, WorldArcCenter);
					const int8 SideSign = ResolveStickySideSign(Surf.ArcMidRadius - CursorRadius, Host, Query.PreviousSnapHost, Query.PreviousSideSign);
					const bool bInnerSide = (SideSign > 0);
					if ((bInnerSide && !Surf.bAllowPositiveSide) || (!bInnerSide && !Surf.bAllowNegativeSide))
					{
						continue;
					}

					BestScoreDistSq = ScoreDistSq;
					BestWallSnap.bSnapped = true;
					ComputeCornerArcWalkwayPose(
						WorldArcCenter,
						MidRadial,
						HostYaw,
						HostLoc.Z,
						Surf,
						Query.Data->AttachmentDepthHalfExtent,
						bInnerSide,
						BestWallSnap.Location,
						BestWallSnap.YawDegrees);
					BestWallSnap.bIsCornerInnerWalkway = bInnerSide;
					BestWallSnap.HostStructure = Host;
					BestWallSnap.bBackedByStoneWall = true;
					BestWallSnap.SideSign = SideSign;
					BestWallSnap.SnapState = EIFPlacementSnapState::SnappedToCorner;
				}
			}
		}

		// Also try end-to-end WoodWalkway chaining, preserving corbel orientation on both +X and -X ends.
		FIFSnapResult ChainSnap;
		if (TryBuildWalkwayChainSnap(
			Query,
			FriendlyStructures,
			Query.CursorGroundLocation,
			Query.SnapRadiusCm,
			bAllowCornerArc,
			Scratch,
			ChainSnap))
		{
			const float ChainDistSq = FVector2D::DistSquared(Cursor2D, FVector2D(ChainSnap.Location));
			if (!BestWallSnap.bSnapped || ChainDistSq < BestScoreDistSq)
			{
				OutResult = ChainSnap;
				return true;
			}
		}

		if (BestWallSnap.bSnapped)
		{
			OutResult = BestWallSnap;
			return true;
		}
		return false;
	}
}

void FIFBuildingSnapSolver::GatherAliveStructures(
	const UWorld* World,
	FGenericTeamId BuilderTeamId,
	const AIFStructure* IgnoredStructure,
	TArray<const AIFStructure*>& OutAllAlive,
	TArray<const AIFStructure*>& OutFriendly)
{
	OutAllAlive.Reset();
	OutFriendly.Reset();

	if (!IsValid(World))
	{
		return;
	}

	const uint8 BuilderTeamRaw = BuilderTeamId.GetId();
	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		const AIFStructure* const Struct = *It;
		if (!IsValid(Struct) || Struct == IgnoredStructure || !Struct->IsStructureAlive())
		{
			continue;
		}

		OutAllAlive.Add(Struct);
		if (Struct->GetGenericTeamId().GetId() == BuilderTeamRaw)
		{
			OutFriendly.Add(Struct);
		}
	}
}

FIFSnapResult FIFBuildingSnapSolver::SolvePlacementTransform(
	const FIFSnapQuery& Query,
	TArrayView<const AIFStructure* const> FriendlyStructures,
	FIFSnapSolverScratch& Scratch)
{
	FIFSnapResult Result;
	const float FreeYaw = FRotator::NormalizeAxis(static_cast<float>((Query.FreeYawIndex % 4 + 4) % 4) * 90.f);
	Result.Location = Query.CursorGroundLocation;
	Result.YawDegrees = FreeYaw;

	if (!IsValid(Query.World) || !IsValid(Query.Data))
	{
		return Result;
	}

	FIFSnapResult SnappedResult;
	switch (Query.Data->PlacementRule)
	{
	case EIFPlacementRule::FreeOrEndSnap:
		if (SolveEndSnap(Query, FriendlyStructures, Scratch, SnappedResult))
		{
			return SnappedResult;
		}
		return Result;

	case EIFPlacementRule::CornerWalkwayOnly:
		if (SolveCornerWalkwaySnap(Query, FriendlyStructures, SnappedResult))
		{
			return SnappedResult;
		}
		return Result;

	case EIFPlacementRule::GateOpeningOnly:
		if (SolveGateDoorSnap(Query, FriendlyStructures, SnappedResult))
		{
			return SnappedResult;
		}
		return Result;

	case EIFPlacementRule::WallWalkwayOnly:
		if (SolveWallWalkwaySnap(Query, FriendlyStructures, Scratch, SnappedResult))
		{
			return SnappedResult;
		}
		return Result;

	default:
		return Result;
	}
}

bool FIFBuildingSnapSolver::ValidatePlacement(
	const FIFPlacementValidationContext& Context,
	TArrayView<const AIFStructure* const> AllAliveStructures,
	FIFSnapSolverScratch& Scratch,
	AIFTerritory*& OutTerritory,
	EIFPlacementInvalidReason& OutReason)
{
	return IFBuildingSnapInternal::ValidatePlacementInternal(
		Context,
		AllAliveStructures,
		Scratch,
		OutTerritory,
		OutReason);
}
