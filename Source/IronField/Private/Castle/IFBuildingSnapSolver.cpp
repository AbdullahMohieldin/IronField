#include "Castle/IFBuildingSnapSolver.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFBuildingSnapInternal.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Components/PrimitiveComponent.h"
#include "Core/IFGameState.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Engine/World.h"

namespace
{
	using namespace IFBuildingSnapInternal;

	float ApplyHostHysteresisDistSq(float RawDistSq, const AIFStructure* CandidateHost, const AIFStructure* PreviousHost)
	{
		if (!IsValid(PreviousHost) || CandidateHost != PreviousHost)
		{
			return RawDistSq;
		}

		const float AdjustedDist = FMath::Max(0.f, FMath::Sqrt(RawDistSq) - SnapHysteresisCm);
		return AdjustedDist * AdjustedDist;
	}

	bool TrySnapEndToEndChannel(
		const UWorld* World,
		const AIFStructure* IgnoredStructure,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		const UIFStructureDataAsset* Data,
		EIFConnectorChannel GhostChannel,
		EIFConnectorChannel TargetChannel,
		bool bAllowOnlyWallOrCornerTargets,
		const FVector& CursorGroundLocation,
		int32 ConnectorFlipIndex,
		float SnapRadiusCm,
		const AIFStructure* PreviousSnapHost,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutResult)
	{
		const FIFStructureBlueprintLayout& GhostLayout = IFStructureBounds::GetBlueprintLayout(Data);
		TArray<FIFModularConnector, TInlineAllocator<8>> GhostChannelConnectors;
		for (const FIFModularConnector& Conn : GhostLayout.LocalConnectors)
		{
			if (Conn.Channel == GhostChannel)
			{
				GhostChannelConnectors.Add(Conn);
			}
		}
		if (GhostChannelConnectors.IsEmpty())
		{
			return false;
		}

		const float ClampedSnapRadius = FMath::Max(50.f, SnapRadiusCm);
		const float ReleaseRadius = ClampedSnapRadius + SnapHysteresisCm;
		float BestScoreDistSq = FMath::Square(ReleaseRadius);
		const AIFStructure* BestTargetStruct = nullptr;
		FIFWorldConnector BestTargetConn;

		for (const AIFStructure* const TargetStruct : FriendlyStructures)
		{
			if (bAllowOnlyWallOrCornerTargets)
			{
				const EIFStructureType TargetType = TargetStruct->GetStructureType();
				if (TargetType != EIFStructureType::WallSegment && TargetType != EIFStructureType::WallCorner)
				{
					continue;
				}
			}

			const UIFStructureDataAsset* const TargetDA = TargetStruct->GetStructureData();
			if (!IsValid(TargetDA) || !IFStructureBounds::HasSnapConnectors(TargetDA))
			{
				continue;
			}

			const float CandidateMaxRadius = (TargetStruct == PreviousSnapHost) ? ReleaseRadius : ClampedSnapRadius;
			const float BroadphaseRadius = EstimateFootprintRadius2D(TargetDA) + CandidateMaxRadius + 60.f;
			if (FVector::DistSquared2D(CursorGroundLocation, TargetStruct->GetActorLocation()) > FMath::Square(BroadphaseRadius))
			{
				continue;
			}

			Scratch.TargetConnectors.Reset();
			TargetStruct->GetWorldConnectors(Scratch.TargetConnectors);

			for (const FIFWorldConnector& TargetConn : Scratch.TargetConnectors)
			{
				if (TargetConn.Channel != TargetChannel)
				{
					continue;
				}

				const float RawDistSq = FVector2D::DistSquared(FVector2D(CursorGroundLocation), TargetConn.WorldPosition);
				if (RawDistSq >= FMath::Square(CandidateMaxRadius))
				{
					continue;
				}

				const float ScoreDistSq = ApplyHostHysteresisDistSq(RawDistSq, TargetStruct, PreviousSnapHost);
				if (ScoreDistSq >= BestScoreDistSq)
				{
					continue;
				}

				const FVector2D TargetNormal = TargetConn.WorldOutwardNormal.GetSafeNormal();
				const FVector2D ProbePos = TargetConn.WorldPosition + TargetNormal * ConnectorOccupancyProbeCm;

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

					const float OtherRadius = EstimateFootprintRadius2D(OtherDA) + 60.f;
					if (FVector2D::DistSquared(ProbePos, FVector2D(OtherStruct->GetActorLocation())) > FMath::Square(OtherRadius))
					{
						continue;
					}

					if (GhostChannel != EIFConnectorChannel::StairDock)
					{
						const FIFStructureBlueprintLayout& OtherLayout = IFStructureBounds::GetBlueprintLayout(OtherDA);
						const bool bSharesChannel = OtherLayout.LocalConnectors.ContainsByPredicate(
							[TargetChannel](const FIFModularConnector& C) { return C.Channel == TargetChannel; });
						if (!bSharesChannel)
						{
							continue;
						}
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

		const FVector2D TargetNormal = BestTargetConn.WorldOutwardNormal.GetSafeNormal();
		const float TargetAngleRad = FMath::Atan2(-TargetNormal.Y, -TargetNormal.X);

		// Enforce outward-face polarity (+Y local outer face) on PerimeterWall snaps so straight walls,
		// gates, and corners cannot accidentally chain backwards relative to directional host segments.
		TArray<FIFModularConnector, TInlineAllocator<8>> EligibleGhostConnectors;
		if (GhostChannel == EIFConnectorChannel::PerimeterWall && TargetChannel == EIFConnectorChannel::PerimeterWall && GhostChannelConnectors.Num() > 1)
		{
			const EIFStructureType HostType = BestTargetStruct->GetStructureType();
			const bool bHostHasDirectionalOuterFace =
				(HostType == EIFStructureType::WallSegment || HostType == EIFStructureType::Gate);
			if (bHostHasDirectionalOuterFace)
			{
				const FVector2D HostOuterDir = Rotate2D(FVector2D(0.f, 1.f), BestTargetStruct->GetActorRotation().Yaw);
				for (const FIFModularConnector& CandConn : GhostChannelConnectors)
				{
					const float CandAngleRad = FMath::Atan2(CandConn.LocalOutwardNormal.Y, CandConn.LocalOutwardNormal.X);
					const float CandYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - CandAngleRad));
					const FVector2D CandOuterDir = Rotate2D(FVector2D(0.f, 1.f), CandYaw);
					if (FVector2D::DotProduct(HostOuterDir, CandOuterDir) >= -0.01f)
					{
						EligibleGhostConnectors.Add(CandConn);
					}
				}
			}
		}

		const TArray<FIFModularConnector, TInlineAllocator<8>>& ActiveGhostConnectors =
			EligibleGhostConnectors.IsEmpty() ? GhostChannelConnectors : EligibleGhostConnectors;
		const int32 ChosenIdx = ((ConnectorFlipIndex % ActiveGhostConnectors.Num()) + ActiveGhostConnectors.Num()) % ActiveGhostConnectors.Num();
		const FIFModularConnector& GhostConn = ActiveGhostConnectors[ChosenIdx];
		const float GhostAngleRad = FMath::Atan2(GhostConn.LocalOutwardNormal.Y, GhostConn.LocalOutwardNormal.X);
		const float RequiredYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - GhostAngleRad));

		const FVector2D RotatedLocal = Rotate2D(GhostConn.LocalPosition, RequiredYaw);
		const float SnappedX = BestTargetConn.WorldPosition.X - RotatedLocal.X;
		const float SnappedY = BestTargetConn.WorldPosition.Y - RotatedLocal.Y;
		float SnappedZ = BestTargetStruct->GetActorLocation().Z;

		// Sample ground beneath snapped walkable pieces so gentle slopes step naturally within the
		// 35 cm deck-to-deck Z delta budget instead of floating or sinking relative to terrain.
		if (IsValid(World) && (HasWalkableSurfaceBox(Data) || HasWalkableSurfaceBox(BestTargetStruct->GetStructureData())))
		{
			FCollisionObjectQueryParams GroundObjParams;
			GroundObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
			FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFSnapDeckGroundCheck), false);
			TraceParams.AddIgnoredActor(BestTargetStruct);
			if (IsValid(IgnoredStructure))
			{
				TraceParams.AddIgnoredActor(IgnoredStructure);
			}
			TArray<FHitResult> GroundHits;
			if (World->LineTraceMultiByObjectType(
				GroundHits,
				FVector(SnappedX, SnappedY, SnappedZ + 180.f),
				FVector(SnappedX, SnappedY, SnappedZ - 240.f),
				GroundObjParams,
				TraceParams))
			{
				for (const FHitResult& GroundHit : GroundHits)
				{
					const AActor* const HitActor = GroundHit.GetActor();
					const UPrimitiveComponent* const HitComp = GroundHit.GetComponent();
					if (GroundHit.bBlockingHit
						&& (!IsValid(HitActor) || !HitActor->IsA<AIFStructure>())
						&& (!IsValid(HitComp) || !HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
					{
						SnappedZ = GroundHit.ImpactPoint.Z;
						break;
					}
				}
			}
		}

		OutResult.bSnapped = true;
		OutResult.Location = FVector(SnappedX, SnappedY, SnappedZ);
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
		const FIFStructureBlueprintLayout& Layout = IFStructureBounds::GetBlueprintLayout(Query.Data);
		if (Layout.LocalConnectors.IsEmpty())
		{
			return false;
		}

		// Structures with PerimeterWall connectors snap along PerimeterWall; pure StairDock structures
		// (e.g. Wall Stairs) snap exclusively to StairDock sockets on walls and bastions.
		bool bHasPerimeterWall = false;
		bool bHasStairDock = false;
		for (const FIFModularConnector& Conn : Layout.LocalConnectors)
		{
			if (Conn.Channel == EIFConnectorChannel::PerimeterWall)
			{
				bHasPerimeterWall = true;
			}
			else if (Conn.Channel == EIFConnectorChannel::StairDock)
			{
				bHasStairDock = true;
			}
		}

		FIFSnapResult SnapRes;
		if (bHasPerimeterWall)
		{
			if (!TrySnapEndToEndChannel(
				Query.World,
				Query.IgnoredStructure,
				FriendlyStructures,
				Query.Data,
				EIFConnectorChannel::PerimeterWall,
				EIFConnectorChannel::PerimeterWall,
				false,
				Query.CursorGroundLocation,
				Query.ConnectorFlipIndex,
				Query.SnapRadiusCm,
				Query.PreviousSnapHost,
				Scratch,
				SnapRes))
			{
				return false;
			}
		}
		else if (bHasStairDock)
		{
			// Mode A: Inner/back-face StairDock sockets on WallSegment, WallCorner, and Gate.
			const bool bSnappedToDock = TrySnapEndToEndChannel(
				Query.World,
				Query.IgnoredStructure,
				FriendlyStructures,
				Query.Data,
				EIFConnectorChannel::StairDock,
				EIFConnectorChannel::StairDock,
				false,
				Query.CursorGroundLocation,
				Query.ConnectorFlipIndex,
				Query.SnapRadiusCm,
				Query.PreviousSnapHost,
				Scratch,
				SnapRes);

			// Mode B: Open PerimeterWall end sockets on WallSegment / WallCorner.
			if (!bSnappedToDock && !TrySnapEndToEndChannel(
				Query.World,
				Query.IgnoredStructure,
				FriendlyStructures,
				Query.Data,
				EIFConnectorChannel::StairDock,
				EIFConnectorChannel::PerimeterWall,
				true,
				Query.CursorGroundLocation,
				Query.ConnectorFlipIndex,
				Query.SnapRadiusCm,
				Query.PreviousSnapHost,
				Scratch,
				SnapRes))
			{
				return false;
			}
		}
		else
		{
			const EIFConnectorChannel FallbackChannel = Layout.LocalConnectors[0].Channel;
			if (!TrySnapEndToEndChannel(
				Query.World,
				Query.IgnoredStructure,
				FriendlyStructures,
				Query.Data,
				FallbackChannel,
				FallbackChannel,
				false,
				Query.CursorGroundLocation,
				Query.ConnectorFlipIndex,
				Query.SnapRadiusCm,
				Query.PreviousSnapHost,
				Scratch,
				SnapRes))
			{
				return false;
			}
		}

		const bool bHostIsCorner = SnapRes.HostStructure.IsValid()
			&& SnapRes.HostStructure->GetStructureType() == EIFStructureType::WallCorner;
		SnapRes.SnapState = bHostIsCorner ? EIFPlacementSnapState::SnappedToCorner : EIFPlacementSnapState::SnappedToWall;
		OutResult = SnapRes;
		return true;
	}

	bool TryResolveEconomyStructureResource(EIFStructureType StructureType, EIFResourceType& OutResourceType)
	{
		if (StructureType == EIFStructureType::Farm)
		{
			OutResourceType = EIFResourceType::Supplies;
			return true;
		}
		if (StructureType == EIFStructureType::GoldMine)
		{
			OutResourceType = EIFResourceType::Power;
			return true;
		}
		return false;
	}

	bool TrySnapToBonusPad(
		const FIFSnapQuery& Query,
		float FreeYawDegrees,
		FIFSnapResult& OutResult)
	{
		if (!IsValid(Query.World) || !IsValid(Query.Data) || Query.BonusPadSnapRadiusCm <= 0.f)
		{
			return false;
		}

		EIFResourceType TargetResource = EIFResourceType::Supplies;
		if (!TryResolveEconomyStructureResource(Query.Data->StructureType, TargetResource))
		{
			return false;
		}

		const AIFGameState* const GS = Query.World->GetGameState<AIFGameState>();
		const float MaxDistSq = Query.BonusPadSnapRadiusCm * Query.BonusPadSnapRadiusCm;

		const AIFEconomyBonusZone* BestPad = nullptr;
		float BestDistSq = MaxDistSq;

		TArray<AIFEconomyBonusZone*> BonusZones;
		if (const UIFCombatantRegistrySubsystem* const Registry = Query.World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			Registry->GetBonusZones(BonusZones);
		}

		for (const AIFEconomyBonusZone* const Pad : BonusZones)
		{
			if (!IsValid(Pad) || Pad->GetResourceType() != TargetResource)
			{
				continue;
			}

			const FVector PadLoc = Pad->GetActorLocation();
			const float DistSq = FVector::DistSquared2D(PadLoc, Query.CursorGroundLocation);
			if (DistSq > BestDistSq)
			{
				continue;
			}

			if (Query.BuilderTeamId != FGenericTeamId::NoTeam && IsValid(GS))
			{
				const AIFTerritory* const PadTerritory = GS->FindTerritoryAtLocation(PadLoc);
				if (!IsValid(PadTerritory) || PadTerritory->GetGenericTeamId() != Query.BuilderTeamId)
				{
					continue;
				}
			}

			if (Pad->IsOccupiedByEconomyStructure(Query.World, Query.IgnoredStructure))
			{
				continue;
			}

			BestDistSq = DistSq;
			BestPad = Pad;
		}

		if (!IsValid(BestPad))
		{
			return false;
		}

		FVector SnappedLoc = BestPad->GetActorLocation();
		FCollisionObjectQueryParams GroundObjParams;
		GroundObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(IFBonusPadSnapGround), false);
		TraceParams.AddIgnoredActor(BestPad);
		if (IsValid(Query.IgnoredStructure))
		{
			TraceParams.AddIgnoredActor(Query.IgnoredStructure);
		}
		TArray<FHitResult> GroundHits;
		if (Query.World->LineTraceMultiByObjectType(
			GroundHits,
			FVector(SnappedLoc.X, SnappedLoc.Y, SnappedLoc.Z + 250.f),
			FVector(SnappedLoc.X, SnappedLoc.Y, SnappedLoc.Z - 250.f),
			GroundObjParams,
			TraceParams))
		{
			for (const FHitResult& GroundHit : GroundHits)
			{
				const UPrimitiveComponent* const HitComp = GroundHit.GetComponent();
				if (GroundHit.bBlockingHit && (!IsValid(HitComp) || !HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
				{
					SnappedLoc.Z = GroundHit.ImpactPoint.Z;
					break;
				}
			}
		}

		OutResult = FIFSnapResult();
		OutResult.bSnapped = true;
		OutResult.Location = SnappedLoc;
		OutResult.YawDegrees = FreeYawDegrees;
		OutResult.SnapState = EIFPlacementSnapState::SnappedToBonusPad;
		OutResult.bSnappedToBonusPad = true;
		OutResult.BonusPadMultiplier = BestPad->GetBonusMultiplier();
		OutResult.BonusPadResourceType = BestPad->GetResourceType();
		return true;
	}

	bool TrySolveWallToGateSwap(
		const FIFSnapQuery& Query,
		TArrayView<const AIFStructure* const> FriendlyStructures,
		FIFSnapSolverScratch& Scratch,
		FIFSnapResult& OutResult)
	{
		if (!IsValid(Query.Data) || Query.Data->StructureType != EIFStructureType::Gate || Query.bIsRelocating)
		{
			return false;
		}

		const AIFStructure* BestWall = nullptr;
		float BestDistSq = TNumericLimits<float>::Max();
		for (const AIFStructure* const CandidateWall : FriendlyStructures)
		{
			if (!IsValid(CandidateWall) || CandidateWall == Query.IgnoredStructure
				|| !CandidateWall->IsStructureAlive()
				|| CandidateWall->GetStructureType() != EIFStructureType::WallSegment)
			{
				continue;
			}

			Scratch.ExistingBoxes.Reset();
			CandidateWall->GetWorldCollisionBoxes(Scratch.ExistingBoxes);
			for (FIFWorldCollisionBox& Box : Scratch.ExistingBoxes)
			{
				Box.HalfExtent.X += 25.f;
				Box.HalfExtent.Y += 25.f;
			}
			if (!IsPointInsideAnyBox2D(FVector2D(Query.CursorGroundLocation), Scratch.ExistingBoxes))
			{
				continue;
			}

			const float DistSq = FVector::DistSquared2D(Query.CursorGroundLocation, CandidateWall->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestWall = CandidateWall;
			}
		}

		if (!IsValid(BestWall))
		{
			return false;
		}

		OutResult = FIFSnapResult();
		OutResult.bSnapped = true;
		OutResult.Location = BestWall->GetActorLocation();
		OutResult.YawDegrees = BestWall->GetActorRotation().Yaw;
		OutResult.HostStructure = BestWall;
		OutResult.SnapState = EIFPlacementSnapState::SnappedToWall;
		OutResult.bWallToGateSwap = true;
		OutResult.SwappedWallStructure = BestWall;
		return true;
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

	TArray<AIFStructure*> AllStructures;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->GetAllStructures(AllStructures);
	}

	const uint8 BuilderTeamRaw = BuilderTeamId.GetId();
	const bool bHasBuilderTeam = BuilderTeamId != FGenericTeamId::NoTeam;
	for (const AIFStructure* const Struct : AllStructures)
	{
		if (!IsValid(Struct) || Struct == IgnoredStructure || !Struct->IsStructureAlive())
		{
			continue;
		}

		OutAllAlive.Add(Struct);
		if (bHasBuilderTeam && Struct->GetGenericTeamId().GetId() == BuilderTeamRaw)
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

	FIFSnapResult SwapResult;
	if (TrySolveWallToGateSwap(Query, FriendlyStructures, Scratch, SwapResult))
	{
		return SwapResult;
	}

	if (IFStructureBounds::HasSnapConnectors(Query.Data))
	{
		FIFSnapResult SnappedResult;
		if (SolveEndSnap(Query, FriendlyStructures, Scratch, SnappedResult))
		{
			return SnappedResult;
		}
	}

	FIFSnapResult PadSnapResult;
	if (TrySnapToBonusPad(Query, FreeYaw, PadSnapResult))
	{
		return PadSnapResult;
	}

	return Result;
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

bool FIFBuildingSnapSolver::DoFootprintsOverlap2D(
	const UIFStructureDataAsset* DataA,
	const FVector& LocA,
	float YawA,
	const UIFStructureDataAsset* DataB,
	const FVector& LocB,
	float YawB,
	float MarginCm)
{
	if (!IsValid(DataA) || !IsValid(DataB))
	{
		return false;
	}

	TArray<FIFWorldCollisionBox> BoxesA;
	TArray<FIFWorldCollisionBox> BoxesB;
	AIFStructure::ComputeWorldCollisionBoxes(DataA, LocA, YawA, BoxesA);
	AIFStructure::ComputeWorldCollisionBoxes(DataB, LocB, YawB, BoxesB);

	for (const FIFWorldCollisionBox& A : BoxesA)
	{
		const FVector2D HalfA(FMath::Max(4.f, A.HalfExtent.X + MarginCm), FMath::Max(4.f, A.HalfExtent.Y + MarginCm));
		for (const FIFWorldCollisionBox& B : BoxesB)
		{
			const FVector2D HalfB(FMath::Max(4.f, B.HalfExtent.X), FMath::Max(4.f, B.HalfExtent.Y));
			if (IFBuildingSnapInternal::DoesOrientedBox2DOverlap(
				FVector2D(A.WorldCenter), HalfA, A.WorldRotation.Yaw,
				FVector2D(B.WorldCenter), HalfB, B.WorldRotation.Yaw))
			{
				return true;
			}
		}
	}
	return false;
}
