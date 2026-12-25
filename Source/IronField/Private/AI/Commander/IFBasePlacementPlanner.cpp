#include "AI/Commander/IFBasePlacementPlanner.h"

#include "AI/Commander/IFCommanderBuildCatalog.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFStructurePlacementService.h"
#include "Castle/IFTerritory.h"
#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Core/IFGameMode.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"

namespace
{
	constexpr float FrontArcExtentRatio = 0.78f;
	constexpr float GroundTraceHalfHeightCm = 900.f;
	constexpr float ConnectorSnapRadiusCm = 130.f;
	constexpr float BonusPadSnapRadiusCm = 110.f;
	constexpr float ConnectorOccupancyProbeCm = 35.f;

	FVector2D Rotate2DLocal(const FVector2D& Vec, float YawDegrees)
	{
		const float Rad = FMath::DegreesToRadians(YawDegrees);
		const float C = FMath::Cos(Rad);
		const float S = FMath::Sin(Rad);
		return FVector2D(Vec.X * C - Vec.Y * S, Vec.X * S + Vec.Y * C);
	}

	bool IsPointInsideAnyBox2DLocal(const FVector2D& Point, TConstArrayView<FIFWorldCollisionBox> Boxes)
	{
		for (const FIFWorldCollisionBox& Box : Boxes)
		{
			const FVector2D Local = Rotate2DLocal(Point - FVector2D(Box.WorldCenter), -Box.WorldRotation.Yaw);
			if (FMath::Abs(Local.X) <= Box.HalfExtent.X && FMath::Abs(Local.Y) <= Box.HalfExtent.Y)
			{
				return true;
			}
		}
		return false;
	}

	int32 YawToFreeYawIndex(float YawDegrees)
	{
		const float Normalized = FMath::Fmod(FMath::Fmod(YawDegrees, 360.f) + 360.f, 360.f);
		return FMath::RoundToInt(Normalized / 90.f) % 4;
	}

	bool IsEconomyStructureType(EIFStructureType Type)
	{
		return Type == EIFStructureType::GoldMine
			|| Type == EIFStructureType::PowerExtractor
			|| Type == EIFStructureType::Farm;
	}

	bool IsPerimeterStructureType(EIFStructureType Type)
	{
		return Type == EIFStructureType::Gate
			|| Type == EIFStructureType::GuardTower
			|| Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::WallCorner
			|| Type == EIFStructureType::WallStairs;
	}

	bool DoesBonusZoneMatchStructure(EIFResourceType ZoneResource, EIFStructureType StructureType)
	{
		switch (StructureType)
		{
		case EIFStructureType::GoldMine:       return ZoneResource == EIFResourceType::Supplies;
		case EIFStructureType::PowerExtractor: return ZoneResource == EIFResourceType::Power;
		case EIFStructureType::Farm:           return ZoneResource == EIFResourceType::Food;
		default:                               return false;
		}
	}
}

void FIFBasePlacementPlanner::GatherPreloadAssetPaths(const UWorld* World, TArray<FSoftObjectPath>& OutAssetPaths)
{
	OutAssetPaths.Reset();
	const AIFGameMode* const GM = IsValid(World) ? World->GetAuthGameMode<AIFGameMode>() : nullptr;
	const UIFCommanderBuildCatalog* const Catalog = IsValid(GM) ? GM->GetCommanderBuildCatalog() : nullptr;
	if (!IsValid(Catalog))
	{
		return;
	}

	for (const TPair<EIFStructureType, TSoftObjectPtr<UIFStructureDataAsset>>& Pair : Catalog->Structures)
	{
		if (!Pair.Value.IsNull())
		{
			OutAssetPaths.AddUnique(Pair.Value.ToSoftObjectPath());
		}
	}
}

UIFStructureDataAsset* FIFBasePlacementPlanner::ResolveStructureData(const UWorld* World, EIFStructureType StructureType)
{
	const AIFGameMode* const GM = IsValid(World) ? World->GetAuthGameMode<AIFGameMode>() : nullptr;
	const UIFCommanderBuildCatalog* const Catalog = IsValid(GM) ? GM->GetCommanderBuildCatalog() : nullptr;
	if (!IsValid(Catalog))
	{
		return nullptr;
	}
	const TSoftObjectPtr<UIFStructureDataAsset>* const Found = Catalog->Structures.Find(StructureType);
	return (Found && Found->IsValid()) ? Found->Get() : nullptr;
}

const TCHAR* FIFBasePlacementPlanner::StructureTypeToLabel(EIFStructureType StructureType)
{
	switch (StructureType)
	{
	case EIFStructureType::Keep:           return TEXT("Keep");
	case EIFStructureType::GuardTower:     return TEXT("GuardTower");
	case EIFStructureType::WallSegment:    return TEXT("WallSegment");
	case EIFStructureType::WallCorner:     return TEXT("WallCorner");
	case EIFStructureType::Gate:           return TEXT("Gate");
	case EIFStructureType::GoldMine:       return TEXT("SupplyBay");
	case EIFStructureType::PowerExtractor: return TEXT("PowerExtractor");
	case EIFStructureType::Barracks:       return TEXT("Barracks");
	case EIFStructureType::WallStairs:     return TEXT("WallStairs");
	case EIFStructureType::Farm:           return TEXT("Farm");
	case EIFStructureType::BatteringRam:   return TEXT("BatteringRam");
	case EIFStructureType::SiegeTower:     return TEXT("SiegeTower");
	default:                               return TEXT("None");
	}
}

void FIFBasePlacementPlanner::Reset()
{
	StructureBackoffUntilSeconds.Reset();
}

bool FIFBasePlacementPlanner::IsOnBackoff(EIFStructureType StructureType, double NowSeconds) const
{
	const double* const Until = StructureBackoffUntilSeconds.Find(StructureType);
	return Until != nullptr && NowSeconds < *Until;
}

void FIFBasePlacementPlanner::SetBackoff(EIFStructureType StructureType, double NowSeconds, double DurationSeconds)
{
	StructureBackoffUntilSeconds.Add(StructureType, NowSeconds + DurationSeconds);
}

FVector FIFBasePlacementPlanner::ResolveEnemyFacingDir(const AIFTerritory* Territory, const FIFCommanderSnapshot& Snapshot)
{
	const FVector Origin = IsValid(Territory) ? Territory->GetActorLocation() : Snapshot.HomeBaseLocation;
	const FVector Target = Snapshot.bHasEnemyBase ? Snapshot.NearestEnemyBaseLocation : FVector::ZeroVector;
	FVector Dir = (Target - Origin).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = FVector(-1.f, 0.f, 0.f);
	}
	return Dir;
}

bool FIFBasePlacementPlanner::TraceGroundSurface(
	const UWorld* World,
	const FVector& QueryXY,
	FVector& OutGroundLoc,
	FVector& OutGroundNormal,
	const AActor*& OutGroundActor,
	const UPrimitiveComponent*& OutGroundComponent)
{
	if (!IsValid(World))
	{
		return false;
	}

	const FVector Start(QueryXY.X, QueryXY.Y, QueryXY.Z + GroundTraceHalfHeightCm);
	const FVector End(QueryXY.X, QueryXY.Y, QueryXY.Z - GroundTraceHalfHeightCm);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IFBasePlacementGround), false);

	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
	{
		return false;
	}

	OutGroundLoc = Hit.ImpactPoint;
	OutGroundNormal = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : Hit.ImpactNormal.GetSafeNormal();
	OutGroundActor = Hit.GetActor();
	OutGroundComponent = Hit.GetComponent();
	return true;
}

AIFStructure* FIFBasePlacementPlanner::TryPlaceStructure(
	UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	EIFStructureType StructureType,
	EIFPlacementInvalidReason& OutInvalidReason,
	AIFTerritory* PreferredTerritory)
{
	OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
	if (!IsValid(World))
	{
		return nullptr;
	}

	if (IsOnBackoff(StructureType, Snapshot.WorldTimeSeconds))
	{
		return nullptr;
	}

	UIFStructureDataAsset* const StructureData = ResolveStructureData(World, StructureType);
	if (!IsValid(StructureData))
	{
		SetBackoff(StructureType, Snapshot.WorldTimeSeconds);
		return nullptr;
	}

	TArray<FCandidatePose> Candidates;
	Candidates.Reserve(48);

	// 1. BonusZones first for economy structures
	if (IsEconomyStructureType(StructureType))
	{
		BuildBonusZoneCandidates(World, Snapshot, StructureType, Candidates);
	}

	// 2. Gather target territories (preferred first, then Home, then other owned territories)
	TArray<AIFTerritory*, TInlineAllocator<8>> Territories;
	if (IsValid(PreferredTerritory))
	{
		Territories.Add(PreferredTerritory);
	}
	if (AIFTerritory* const Home = Snapshot.HomeTerritory.Get(); IsValid(Home) && !Territories.Contains(Home))
	{
		Territories.Add(Home);
	}
	for (const FIFCommanderTerritoryInfo& Info : Snapshot.OwnedTerritories)
	{
		if (AIFTerritory* const Terr = Info.Territory.Get(); IsValid(Terr) && !Territories.Contains(Terr))
		{
			Territories.Add(Terr);
		}
	}

	for (AIFTerritory* const Terr : Territories)
	{
		if (StructureType == EIFStructureType::Keep && Terr->HasActiveKeep())
		{
			continue;
		}
		if (StructureType != EIFStructureType::Keep && !Terr->HasActiveKeep())
		{
			continue;
		}

		const FVector ForwardDir = ResolveEnemyFacingDir(Terr, Snapshot);
		if (IsPerimeterStructureType(StructureType))
		{
			BuildPerimeterArcCandidates(World, Snapshot, Terr, ForwardDir, StructureType, Candidates);
		}
		else
		{
			BuildPolarRingCandidates(Terr, ForwardDir, StructureType, Candidates);
		}
	}

	AIFStructure* const Placed = TryValidateAndPlaceCandidates(World, Snapshot.TeamId, StructureData, Candidates, OutInvalidReason);
	if (!IsValid(Placed) && OutInvalidReason != EIFPlacementInvalidReason::InsufficientResources)
	{
		UE_LOG(LogIFCommander, Log, TEXT("[%.1fs] Team %u failed to place %s (%d candidates, reason=%d)."),
			Snapshot.WorldTimeSeconds,
			Snapshot.TeamId.GetId(),
			StructureTypeToLabel(StructureType),
			Candidates.Num(),
			static_cast<int32>(OutInvalidReason));
		SetBackoff(StructureType, Snapshot.WorldTimeSeconds);
	}
	return Placed;
}

AIFStructure* FIFBasePlacementPlanner::TryValidateAndPlaceCandidates(
	UWorld* World,
	FGenericTeamId TeamId,
	UIFStructureDataAsset* StructureData,
	TConstArrayView<FCandidatePose> Candidates,
	EIFPlacementInvalidReason& OutInvalidReason)
{
	OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
	if (Candidates.IsEmpty())
	{
		return nullptr;
	}

	FIFBuildingSnapSolver::GatherAliveStructures(World, TeamId, nullptr, SnapScratch);

	TArray<AIFEconomyBonusZone*> BonusZones;
	const bool bAvoidBonusZones = !IsEconomyStructureType(StructureData->StructureType);
	if (bAvoidBonusZones)
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->GetBonusZones(BonusZones);
		}
	}
	const float BonusZoneAvoidRadiusSq = FMath::Square(
		StructureData->StructureType == EIFStructureType::Keep ? 450.f : 360.f);

	for (const FCandidatePose& Candidate : Candidates)
	{
		FVector GroundLoc = Candidate.Location;
		FVector GroundNormal = FVector::UpVector;
		const AActor* GroundActor = nullptr;
		const UPrimitiveComponent* GroundComp = nullptr;
		if (!TraceGroundSurface(World, Candidate.Location, GroundLoc, GroundNormal, GroundActor, GroundComp))
		{
			continue;
		}

		FIFSnapQuery SnapQuery;
		SnapQuery.World = World;
		SnapQuery.Data = StructureData;
		SnapQuery.CursorGroundLocation = GroundLoc;
		SnapQuery.FreeYawIndex = YawToFreeYawIndex(Candidate.YawDegrees);
		SnapQuery.SnapRadiusCm = ConnectorSnapRadiusCm;
		SnapQuery.BonusPadSnapRadiusCm = BonusPadSnapRadiusCm;
		SnapQuery.BuilderTeamId = TeamId;

		FIFSnapResult SnapResult = FIFBuildingSnapSolver::SolvePlacementTransform(SnapQuery, SnapScratch.FriendlyStructures, SnapScratch);
		if (!SnapResult.bSnapped)
		{
			SnapResult.Location = GroundLoc;
			SnapResult.YawDegrees = Candidate.YawDegrees;
		}

		if (bAvoidBonusZones && !BonusZones.IsEmpty())
		{
			bool bTooCloseToBonusZone = false;
			for (const AIFEconomyBonusZone* const Zone : BonusZones)
			{
				if (IsValid(Zone) && FVector::DistSquared2D(SnapResult.Location, Zone->GetActorLocation()) < BonusZoneAvoidRadiusSq)
				{
					bTooCloseToBonusZone = true;
					break;
				}
			}
			if (bTooCloseToBonusZone)
			{
				OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
				continue;
			}
		}

		FIFPlacementValidationContext ValidCtx;
		ValidCtx.World = World;
		ValidCtx.Data = StructureData;
		ValidCtx.Candidate = &SnapResult;
		ValidCtx.GroundActor = GroundActor;
		ValidCtx.GroundComponent = GroundComp;
		ValidCtx.GroundNormal = GroundNormal;
		ValidCtx.BuilderTeamId = TeamId;

		AIFTerritory* ValidTerritory = nullptr;
		EIFPlacementInvalidReason CandidateReason = EIFPlacementInvalidReason::None;
		if (!FIFBuildingSnapSolver::ValidatePlacement(ValidCtx, SnapScratch.AllAliveStructures, SnapScratch, ValidTerritory, CandidateReason))
		{
			OutInvalidReason = CandidateReason;
			continue;
		}

		FIFStructurePlacementRequest PlaceReq;
		PlaceReq.World = World;
		PlaceReq.TeamId = TeamId;
		PlaceReq.StructureData = StructureData;
		PlaceReq.Location = SnapResult.Location;
		PlaceReq.YawDegrees = SnapResult.YawDegrees;
		PlaceReq.HostStructure = SnapResult.HostStructure.Get();
		PlaceReq.PreSolvedSnap = &SnapResult;
		PlaceReq.GroundActor = GroundActor;
		PlaceReq.GroundComponent = GroundComp;
		PlaceReq.GroundNormal = GroundNormal;
		PlaceReq.bSkipValidation = true;
		PlaceReq.PreValidatedTerritory = ValidTerritory;

		EIFPlacementInvalidReason PlaceReason = EIFPlacementInvalidReason::None;
		if (AIFStructure* const Spawned = FIFStructurePlacementService::TryPlaceStructureForTeam(PlaceReq, PlaceReason))
		{
			OutInvalidReason = EIFPlacementInvalidReason::None;
			return Spawned;
		}

		OutInvalidReason = PlaceReason;
		if (PlaceReason == EIFPlacementInvalidReason::InsufficientResources)
		{
			return nullptr;
		}
	}

	return nullptr;
}

void FIFBasePlacementPlanner::BuildBonusZoneCandidates(
	const UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	EIFStructureType StructureType,
	TArray<FCandidatePose>& OutCandidates) const
{
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return;
	}

	TArray<AIFEconomyBonusZone*> BonusZones;
	Registry->GetBonusZones(BonusZones);

	for (const AIFEconomyBonusZone* const Zone : BonusZones)
	{
		if (!IsValid(Zone)
			|| !DoesBonusZoneMatchStructure(Zone->GetResourceType(), StructureType)
			|| Zone->IsOccupiedByEconomyStructure(World))
		{
			continue;
		}

		const FVector ZoneLoc = Zone->GetActorLocation();
		for (const FIFCommanderTerritoryInfo& Owned : Snapshot.OwnedTerritories)
		{
			const AIFTerritory* const Terr = Owned.Territory.Get();
			if (IsValid(Terr) && Terr->HasActiveKeep() && Terr->ContainsPoint2D(ZoneLoc))
			{
				FCandidatePose Pose;
				Pose.Location = ZoneLoc;
				Pose.YawDegrees = Zone->GetActorRotation().Yaw;
				OutCandidates.Add(Pose);
				break;
			}
		}
	}
}

void FIFBasePlacementPlanner::BuildPolarRingCandidates(
	const AIFTerritory* Territory,
	const FVector& ForwardDir,
	EIFStructureType StructureType,
	TArray<FCandidatePose>& OutCandidates) const
{
	if (!IsValid(Territory))
	{
		return;
	}

	const FVector Center = Territory->GetActorLocation();
	const FVector2D HalfExtent = Territory->GetTerritoryHalfExtent();
	const float MinExtent = FMath::Max(400.f, FMath::Min(HalfExtent.X, HalfExtent.Y));
	const float BaseYaw = ForwardDir.Rotation().Yaw;

	TArray<float, TInlineAllocator<12>> AnglesDeg;
	TArray<float, TInlineAllocator<4>> RadiiScale;

	if (StructureType == EIFStructureType::Keep)
	{
		AnglesDeg = { 180.f, 150.f, 210.f, 120.f, 240.f, 0.f };
		RadiiScale = { 0.24f, 0.42f };
	}
	else if (IsEconomyStructureType(StructureType))
	{
		// Rear arc for Economy (Farms, Supply Bays, Power Extractors)
		AnglesDeg = { 180.f, 150.f, 210.f, 125.f, 235.f, 105.f, 255.f };
		RadiiScale = { 0.42f, 0.62f, 0.72f };
	}
	else
	{
		// Front flanks for Barracks and field Siege engines
		AnglesDeg = { 35.f, -35.f, 60.f, -60.f, 15.f, -15.f, 85.f, -85.f };
		RadiiScale = { 0.44f, 0.62f, 0.72f };
	}

	for (const float Scale : RadiiScale)
	{
		const float Radius = MinExtent * Scale;
		for (const float OffsetDeg : AnglesDeg)
		{
			const float WorldYaw = BaseYaw + OffsetDeg;
			const FVector Dir = FRotator(0.f, WorldYaw, 0.f).Vector();
			const FVector Pos = Center + Dir * Radius;
			if (!Territory->ContainsPoint2D(Pos))
			{
				continue;
			}

			FCandidatePose Pose;
			Pose.Location = Pos;
			Pose.YawDegrees = BaseYaw;
			OutCandidates.Add(Pose);
		}
	}
}

void FIFBasePlacementPlanner::BuildPerimeterArcCandidates(
	const UWorld* World,
	const FIFCommanderSnapshot& Snapshot,
	const AIFTerritory* Territory,
	const FVector& ForwardDir,
	EIFStructureType StructureType,
	TArray<FCandidatePose>& OutCandidates) const
{
	if (!IsValid(Territory))
	{
		return;
	}

	const FVector Center = Territory->GetActorLocation();
	const FVector2D HalfExtent = Territory->GetTerritoryHalfExtent();
	const float MinHalfExtent = FMath::Min(HalfExtent.X, HalfExtent.Y);
	const float ArcRadii[] = {
		FMath::Max(450.f, MinHalfExtent * 0.70f),
		FMath::Max(450.f, MinHalfExtent * 0.60f),
		FMath::Max(450.f, MinHalfExtent * FrontArcExtentRatio)
	};
	const float ForwardYaw = ForwardDir.Rotation().Yaw;
	const float WallRunYaw = FRotator::NormalizeAxis(ForwardYaw + 90.f);

	if (StructureType == EIFStructureType::Gate)
	{
		static constexpr float GateAngles[] = { 0.f, 14.f, -14.f, 28.f, -28.f, 42.f, -42.f };
		for (const float ArcRadius : ArcRadii)
		{
			for (const float OffsetDeg : GateAngles)
			{
				const FVector Dir = FRotator(0.f, ForwardYaw + OffsetDeg, 0.f).Vector();
				const FVector Pos = Center + Dir * ArcRadius;
				if (!Territory->ContainsPoint2D(Pos))
				{
					continue;
				}
				FCandidatePose Pose;
				Pose.Location = Pos;
				Pose.YawDegrees = WallRunYaw;
				OutCandidates.Add(Pose);
			}
		}
		return;
	}

	if (StructureType == EIFStructureType::WallStairs)
	{
		// Place inner WallStairs behind existing intact friendly WallSegments in this territory
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			TArray<AIFStructure*> FriendlyStructures;
			Registry->GetStructuresForTeam(Snapshot.TeamId, FriendlyStructures);
			for (const AIFStructure* const Struct : FriendlyStructures)
			{
				if (!IsValid(Struct)
					|| !Struct->IsStructureAlive()
					|| Struct->GetStructureType() != EIFStructureType::WallSegment
					|| Struct->GetOwningTerritory() != Territory)
				{
					continue;
				}
				const FVector InwardDir = (Center - Struct->GetActorLocation()).GetSafeNormal2D();
				FCandidatePose Pose;
				Pose.Location = Struct->GetActorLocation() + InwardDir * 220.f;
				Pose.YawDegrees = Struct->GetActorRotation().Yaw;
				OutCandidates.Add(Pose);
			}
		}
		return;
	}

	// For WallSegment and GuardTower, first chain onto open PerimeterWall Snap Connectors
	// of existing friendly Gate / WallSegment / GuardTower structures in this territory
	// using the same orientation and outward-face polarity rules as SolveEndSnap.
	if (StructureType == EIFStructureType::WallSegment || StructureType == EIFStructureType::GuardTower)
	{
		const UIFStructureDataAsset* const PieceData = ResolveStructureData(World, StructureType);
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (IsValid(PieceData) && IsValid(Registry) && IFStructureBounds::HasSnapConnectors(PieceData))
		{
			const FIFStructureBlueprintLayout& PieceLayout = IFStructureBounds::GetBlueprintLayout(PieceData);
			TArray<FIFModularConnector, TInlineAllocator<8>> PiecePerimeterConns;
			for (const FIFModularConnector& Conn : PieceLayout.LocalConnectors)
			{
				if (Conn.Channel == EIFConnectorChannel::PerimeterWall)
				{
					PiecePerimeterConns.Add(Conn);
				}
			}

			if (!PiecePerimeterConns.IsEmpty())
			{
				TArray<AIFStructure*> FriendlyStructures;
				Registry->GetStructuresForTeam(Snapshot.TeamId, FriendlyStructures);

				TArray<FIFWorldConnector> HostConnectors;
				TArray<FIFWorldCollisionBox> OtherBoxes;

				for (const AIFStructure* const HostStruct : FriendlyStructures)
				{
					if (!IsValid(HostStruct) || !HostStruct->IsStructureAlive() || HostStruct->GetOwningTerritory() != Territory)
					{
						continue;
					}
					const EIFStructureType HostType = HostStruct->GetStructureType();
					if (HostType != EIFStructureType::Gate
						&& HostType != EIFStructureType::WallSegment
						&& HostType != EIFStructureType::GuardTower)
					{
						continue;
					}

					const UIFStructureDataAsset* const HostDA = HostStruct->GetStructureData();
					if (!IsValid(HostDA) || !IFStructureBounds::HasSnapConnectors(HostDA))
					{
						continue;
					}

					HostConnectors.Reset();
					HostStruct->GetWorldConnectors(HostConnectors);

					const bool bHostDirectionalOuterFace =
						(HostType == EIFStructureType::WallSegment || HostType == EIFStructureType::Gate);
					const FVector2D HostOuterDir = Rotate2DLocal(FVector2D(0.f, 1.f), HostStruct->GetActorRotation().Yaw);

					for (const FIFWorldConnector& TargetConn : HostConnectors)
					{
						if (TargetConn.Channel != EIFConnectorChannel::PerimeterWall)
						{
							continue;
						}

						const FVector2D TargetNormal = TargetConn.WorldOutwardNormal.GetSafeNormal();
						if (TargetNormal.IsNearlyZero())
						{
							continue;
						}

						const FVector2D ProbePos = TargetConn.WorldPosition + TargetNormal * ConnectorOccupancyProbeCm;
						bool bOccupied = false;
						for (const AIFStructure* const OtherStruct : FriendlyStructures)
						{
							if (!IsValid(OtherStruct) || !OtherStruct->IsStructureAlive() || OtherStruct == HostStruct)
							{
								continue;
							}
							const UIFStructureDataAsset* const OtherDA = OtherStruct->GetStructureData();
							if (!IsValid(OtherDA))
							{
								continue;
							}
							const FIFStructureBlueprintLayout& OtherLayout = IFStructureBounds::GetBlueprintLayout(OtherDA);
							const bool bSharesChannel = OtherLayout.LocalConnectors.ContainsByPredicate(
								[](const FIFModularConnector& C) { return C.Channel == EIFConnectorChannel::PerimeterWall; });
							if (!bSharesChannel)
							{
								continue;
							}
							OtherBoxes.Reset();
							OtherStruct->GetWorldCollisionBoxes(OtherBoxes);
							if (IsPointInsideAnyBox2DLocal(ProbePos, OtherBoxes))
							{
								bOccupied = true;
								break;
							}
						}
						if (bOccupied)
						{
							continue;
						}

						const float TargetAngleRad = FMath::Atan2(-TargetNormal.Y, -TargetNormal.X);
						for (const FIFModularConnector& GhostConn : PiecePerimeterConns)
						{
							const float GhostAngleRad = FMath::Atan2(GhostConn.LocalOutwardNormal.Y, GhostConn.LocalOutwardNormal.X);
							const float RequiredYaw = FRotator::NormalizeAxis(FMath::RadiansToDegrees(TargetAngleRad - GhostAngleRad));

							if (bHostDirectionalOuterFace && PiecePerimeterConns.Num() > 1)
							{
								const FVector2D CandOuterDir = Rotate2DLocal(FVector2D(0.f, 1.f), RequiredYaw);
								if (FVector2D::DotProduct(HostOuterDir, CandOuterDir) < -0.01f)
								{
									continue;
								}
							}

							const FVector2D RotatedLocal = Rotate2DLocal(GhostConn.LocalPosition, RequiredYaw);
							const FVector CandidatePos(
								TargetConn.WorldPosition.X - RotatedLocal.X,
								TargetConn.WorldPosition.Y - RotatedLocal.Y,
								HostStruct->GetActorLocation().Z);
							if (!Territory->ContainsPoint2D(CandidatePos))
							{
								continue;
							}

							FCandidatePose Pose;
							Pose.Location = CandidatePos;
							Pose.YawDegrees = RequiredYaw;
							OutCandidates.Add(Pose);
						}
					}
				}
			}
		}
	}

	// Flanking GuardTowers & WallSegments along the enemy-facing front arc (0.78 * TerritoryHalfExtent)
	TArray<float, TInlineAllocator<12>> ArcAngles;
	if (StructureType == EIFStructureType::GuardTower)
	{
		ArcAngles = { 24.f, -24.f, 48.f, -48.f, 0.f };
	}
	else
	{
		ArcAngles = { 16.f, -16.f, 34.f, -34.f, 52.f, -52.f, 68.f, -68.f };
	}

	for (const float ArcRadius : ArcRadii)
	{
		for (const float OffsetDeg : ArcAngles)
		{
			const FVector Dir = FRotator(0.f, ForwardYaw + OffsetDeg, 0.f).Vector();
			const FVector Pos = Center + Dir * ArcRadius;
			if (!Territory->ContainsPoint2D(Pos))
			{
				continue;
			}
			FCandidatePose Pose;
			Pose.Location = Pos;
			Pose.YawDegrees = FRotator::NormalizeAxis(ForwardYaw + OffsetDeg + 90.f);
			OutCandidates.Add(Pose);
		}
	}
}
