#include "AI/Commander/IFCommanderBaseBuilder.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/Commander/IFCommanderBuildCatalog.h"
#include "AI/Commander/IFFortressTemplateDataAsset.h"
#include "Castle/IFBarracksStructure.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFStructurePlacementService.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Core/IFGameState.h"
#include "Core/IFGameMode.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"

namespace
{
	constexpr float BonusPadSnapRadiusCm = 110.f;
	constexpr float ConnectorSnapRadiusCm = 110.f;

	// Deterministic Keep & Barracks keep-out geometry (cm).
	constexpr float KeepKeepOutRadiusCm = 420.f;
	constexpr float PerimeterKeepKeepOutRadiusCm = 270.f;
	constexpr float PerimeterRespawnKeepOutRadiusCm = 180.f;
	constexpr float PerimeterBarracksKeepOutRadiusCm = 230.f;
	constexpr float KeepRespawnKeepOutRadiusCm = 300.f;
	constexpr float BarracksKeepOutRadiusCm = 350.f;
	constexpr float BarracksRallyBackwardMarginCm = 110.f;
	constexpr float BarracksRallyForwardLengthCm = 620.f;
	constexpr float BarracksRallyHalfWidthCm = 230.f;

	struct FIFReservedTemplateSlot
	{
		FVector WorldLocation = FVector::ZeroVector;
		float WorldYawDegrees = 0.f;
		float ReservedRadiusCm = 180.f;
		EIFStructureType StructureType = EIFStructureType::WallSegment;
		const UIFStructureDataAsset* StructureData = nullptr;
	};

	const UIFCommanderBuildCatalog* GetBuildCatalog(const UWorld* World)
	{
		const AIFGameMode* const Rules = IsValid(World) ? World->GetAuthGameMode<AIFGameMode>() : nullptr;
		return IsValid(Rules) ? Rules->GetCommanderBuildCatalog() : nullptr;
	}

	UIFStructureDataAsset* GetStructureData(const UWorld* World, EIFStructureType Type)
	{
		const UIFCommanderBuildCatalog* const Catalog = GetBuildCatalog(World);
		const TSoftObjectPtr<UIFStructureDataAsset>* const Asset = IsValid(Catalog) ? Catalog->Structures.Find(Type) : nullptr;
		return Asset ? Asset->Get() : nullptr;
	}

	/** Canonical +X template forward direction for a territory anchored at its center (faces TeamA / battlefield front). */
	FVector ComputeTerritoryForwardDir(const AIFTerritory* Territory)
	{
		if (IsValid(Territory) && Territory->IsInitiallyNeutralTerritory())
		{
			return FVector(-1.f, 0.f, 0.f);
		}
		const FVector AnchorLoc = IsValid(Territory) ? Territory->GetActorLocation() : FVector(3350.f, 0.f, 0.f);
		FVector Dir = (FVector::ZeroVector - AnchorLoc).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector(-1.f, 0.f, 0.f);
		}
		return Dir;
	}

	FVector ComputeBattlefieldForwardDir(const FVector& FromLocation)
	{
		if (FromLocation.IsNearlyZero(10.f))
		{
			return FVector(-1.f, 0.f, 0.f);
		}
		FVector Dir = (FVector::ZeroVector - FromLocation).GetSafeNormal2D();
		if (Dir.IsNearlyZero())
		{
			Dir = FVector(-1.f, 0.f, 0.f);
		}
		return Dir;
	}

	bool TraceGroundAtLocation(
		const UWorld* World,
		const FVector& InLocation,
		FVector& OutGroundedLocation,
		const AActor*& OutGroundActor,
		FVector& OutGroundNormal)
	{
		OutGroundedLocation = InLocation;
		OutGroundActor = nullptr;
		OutGroundNormal = FVector::UpVector;

		if (!IsValid(World))
		{
			return false;
		}

		FCollisionObjectQueryParams GroundParams;
		GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFCommanderBaseBuildGround), false);

		FHitResult Hit;
		const FVector Start(InLocation.X, InLocation.Y, InLocation.Z + 450.f);
		const FVector End(InLocation.X, InLocation.Y, InLocation.Z - 650.f);
		if (!World->LineTraceSingleByObjectType(Hit, Start, End, GroundParams, QueryParams))
		{
			return false;
		}

		OutGroundedLocation = Hit.ImpactPoint;
		OutGroundActor = Hit.GetActor();
		OutGroundNormal = Hit.ImpactNormal;
		return true;
	}

	bool FindTeamHomeTerritory(
		const UWorld* World,
		FGenericTeamId BuilderTeamId,
		const AIFTerritory*& OutTerritory,
		const AIFStructure*& OutKeep)
	{
		OutTerritory = nullptr;
		OutKeep = nullptr;
		if (!IsValid(World) || BuilderTeamId == FGenericTeamId::NoTeam)
		{
			return false;
		}

		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				const bool bRequireNonNeutral = (Pass == 0);
				for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
				{
					const AIFTerritory* const Terr = TerrWeak.Get();
					if (!IsValid(Terr) || Terr->GetGenericTeamId() != BuilderTeamId)
					{
						continue;
					}
					if (bRequireNonNeutral && Terr->IsInitiallyNeutralTerritory())
					{
						continue;
					}
					if (const AIFStructure* const Keep = Terr->GetActiveKeep(); IsValid(Keep) && Keep->IsStructureAlive())
					{
						OutTerritory = Terr;
						OutKeep = Keep;
						return true;
					}
				}
			}
		}

		return false;
	}

	bool IsFortificationSlotOccupied(const UWorld* World, FGenericTeamId BuilderTeamId, const FVector& SlotLocation)
	{
		if (!IsValid(World))
		{
			return true;
		}
		constexpr float OccupiedRadiusSq = 185.f * 185.f;
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return true;
		}
		TArray<AIFStructure*> BuilderStructures;
		Registry->GetStructuresForTeam(BuilderTeamId, BuilderStructures);
		for (const AIFStructure* const Struct : BuilderStructures)
		{
			if (IsValid(Struct)
				&& Struct->IsStructureAlive()
				&& Struct->GetGenericTeamId() == BuilderTeamId
				&& FVector::DistSquared2D(Struct->GetActorLocation(), SlotLocation) <= OccupiedRadiusSq)
			{
				return true;
			}
		}
		return false;
	}

	FVector TransformTemplateOffsetToWorld(
		const AIFTerritory* Territory,
		const FVector& CanonicalRelLoc)
	{
		const FVector AnchorLoc = Territory->GetActorLocation();
		const FVector ForwardDir = ComputeTerritoryForwardDir(Territory);
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		return AnchorLoc + ForwardDir * CanonicalRelLoc.X + RightDir * CanonicalRelLoc.Y;
	}

	void GatherReservedTemplateSlotsForTerritory(
		const UWorld* World,
		const AIFTerritory* Territory,
		const UIFFortressTemplateDataAsset* Template,
		TArray<FIFReservedTemplateSlot>& OutReserved)
	{
		if (!IsValid(World) || !IsValid(Territory) || !IsValid(Template))
		{
			return;
		}

		const FVector ForwardDir = ComputeTerritoryForwardDir(Territory);
		const float BaseYaw = ForwardDir.Rotation().Yaw;

		for (const FIFFortressTemplatePiece& Piece : Template->Pieces)
		{
			const FVector SlotWorld = TransformTemplateOffsetToWorld(Territory, Piece.RelativeLocationCm);
			if (IsFortificationSlotOccupied(World, Territory->GetGenericTeamId(), SlotWorld))
			{
				continue;
			}
			const UIFStructureDataAsset* const StructData = GetStructureData(Territory->GetWorld(), Piece.StructureType);
			const float Radius = UIFFortressTemplateDataAsset::ResolveDefaultReservedRadius(Piece, StructData);
			const float WorldYaw = FRotator::NormalizeAxis(BaseYaw + Piece.RelativeYawDegrees);
			OutReserved.Add({ SlotWorld, WorldYaw, Radius, Piece.StructureType, StructData });
		}
	}

	void GatherAllUnbuiltTemplateReservations(
		const UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		TArray<FIFReservedTemplateSlot>& OutReserved)
	{
		OutReserved.Reset();
		const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
		if (!IsValid(GS))
		{
			return;
		}

		for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
		{
			const AIFTerritory* const Terr = TerrWeak.Get();
			if (!IsValid(Terr) || Terr->GetGenericTeamId() != Snapshot.TeamId)
			{
				continue;
			}
			if (const UIFFortressTemplateDataAsset* const Template =
				FIFCommanderBaseBuilder::ResolveTemplateForTerritory(Terr, Snapshot, Config))
			{
				GatherReservedTemplateSlotsForTerritory(World, Terr, Template, OutReserved);
			}
		}
	}

	bool OverlapsReservedTemplateSlot(
		const UIFStructureDataAsset* CandidateData,
		const FVector& CandidateLocation,
		float CandidateYawDegrees,
		float CandidateFootprintRadiusCm,
		TArrayView<const FIFReservedTemplateSlot> ReservedSlots,
		float MarginCm = 30.f)
	{
		for (const FIFReservedTemplateSlot& Reserved : ReservedSlots)
		{
			const float Broadphase = Reserved.ReservedRadiusCm + CandidateFootprintRadiusCm + MarginCm;
			if (FVector::DistSquared2D(CandidateLocation, Reserved.WorldLocation) > FMath::Square(Broadphase))
			{
				continue;
			}
			if (IsValid(CandidateData) && IsValid(Reserved.StructureData))
			{
				if (FIFBuildingSnapSolver::DoFootprintsOverlap2D(
					CandidateData, CandidateLocation, CandidateYawDegrees,
					Reserved.StructureData, Reserved.WorldLocation, Reserved.WorldYawDegrees, MarginCm))
				{
					return true;
				}
			}
			else
			{
				return true;
			}
		}
		return false;
	}

	float ResolveBarracksDoorYawOffsetDegrees(const UIFStructureDataAsset* BarracksData)
	{
		if (!IsValid(BarracksData) || !IsValid(BarracksData->StructureClassHard))
		{
			return 0.f;
		}
		if (AIFBarracksStructure* const CDO = Cast<AIFBarracksStructure>(BarracksData->StructureClassHard->GetDefaultObject()))
		{
			if (const USceneComponent* const SpawnPoint = Cast<USceneComponent>(CDO->GetDefaultSubobjectByName(TEXT("RecruitSpawnPoint"))))
			{
				return SpawnPoint->GetRelativeRotation().Yaw;
			}
		}
		return 0.f;
	}

	FVector ResolveExistingBarracksExitDir(const AIFStructure* Struct)
	{
		if (const AIFBarracksStructure* const Barracks = Cast<AIFBarracksStructure>(Struct);
			IsValid(Barracks) && Barracks->HasRecruitSpawnPoint())
		{
			const FVector ExitDir = Barracks->GetRecruitSpawnWorldTransform().GetUnitAxis(EAxis::X).GetSafeNormal2D();
			if (!ExitDir.IsNearlyZero())
			{
				return ExitDir;
			}
		}
		return ComputeBattlefieldForwardDir(IsValid(Struct) ? Struct->GetActorLocation() : FVector::ZeroVector);
	}

	bool IsPointInsideBarracksRallyCorridor(const FVector& BarracksLoc, const FVector& ExitDir, const FVector& TestPoint)
	{
		const FVector ForwardDir = ExitDir.GetSafeNormal2D();
		if (ForwardDir.IsNearlyZero())
		{
			return false;
		}
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		const FVector Delta = TestPoint - BarracksLoc;
		const float Fwd = FVector::DotProduct(Delta, ForwardDir);
		const float Right = FVector::DotProduct(Delta, RightDir);
		return Fwd >= -BarracksRallyBackwardMarginCm
			&& Fwd <= BarracksRallyForwardLengthCm
			&& FMath::Abs(Right) <= BarracksRallyHalfWidthCm;
	}

	bool IsInsideKeepOrBarracksKeepOut(
		const UWorld* World,
		FGenericTeamId BuilderTeamId,
		const FVector& CandidateLocation,
		bool bCheckBarracksRallyCorridor,
		bool bIsPerimeterFortification = false)
	{
		if (!IsValid(World))
		{
			return true;
		}

		const float EffectiveKeepRadiusSq = FMath::Square(bIsPerimeterFortification ? PerimeterKeepKeepOutRadiusCm : KeepKeepOutRadiusCm);
		const float EffectiveRespawnRadiusSq = FMath::Square(bIsPerimeterFortification ? PerimeterRespawnKeepOutRadiusCm : KeepRespawnKeepOutRadiusCm);
		const float EffectiveBarracksRadiusSq = FMath::Square(bIsPerimeterFortification ? PerimeterBarracksKeepOutRadiusCm : BarracksKeepOutRadiusCm);

		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return true;
		}
		TArray<AIFStructure*> BuilderStructures;
		Registry->GetStructuresForTeam(BuilderTeamId, BuilderStructures);
		for (const AIFStructure* const Struct : BuilderStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive() || Struct->GetGenericTeamId() != BuilderTeamId)
			{
				continue;
			}

			const FVector StructLoc = Struct->GetActorLocation();
			if (Struct->IsKeep())
			{
				if (FVector::DistSquared2D(CandidateLocation, StructLoc) < EffectiveKeepRadiusSq)
				{
					return true;
				}
				if (const AIFTerritory* const Terr = Struct->GetOwningTerritory(); IsValid(Terr))
				{
					const FVector RespawnLoc = Terr->GetHeroRespawnTransform().GetLocation();
					if (FVector::DistSquared2D(CandidateLocation, RespawnLoc) < EffectiveRespawnRadiusSq)
					{
						return true;
					}
				}
			}
			else if (Struct->IsBarracks())
			{
				if (FVector::DistSquared2D(CandidateLocation, StructLoc) < EffectiveBarracksRadiusSq)
				{
					return true;
				}
				if (bCheckBarracksRallyCorridor
					&& IsPointInsideBarracksRallyCorridor(StructLoc, ResolveExistingBarracksExitDir(Struct), CandidateLocation))
				{
					return true;
				}
			}
		}

		return false;
	}

	bool IsTooCloseToBonusZones(const UWorld* World, const FVector& CandidateLocation, float ExtraMarginCm = 140.f)
	{
		if (!IsValid(World))
		{
			return false;
		}
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return false;
		}
		TArray<AIFEconomyBonusZone*> BonusZones;
		Registry->GetBonusZones(BonusZones);
		for (const AIFEconomyBonusZone* const Pad : BonusZones)
		{
			if (!IsValid(Pad))
			{
				continue;
			}
			const UBoxComponent* const Bounds = Pad->GetZoneBounds();
			const float PadRadius = IsValid(Bounds)
				? FMath::Max(Bounds->GetScaledBoxExtent().X, Bounds->GetScaledBoxExtent().Y)
				: 160.f;
			const float MinDist = PadRadius + ExtraMarginCm;
			if (FVector::DistSquared2D(CandidateLocation, Pad->GetActorLocation()) < FMath::Square(MinDist))
			{
				return true;
			}
		}
		return false;
	}

	bool DoesProspectiveBarracksHaveClearRally(
		UWorld* World,
		const FVector& CandidateBarracksLoc,
		const FVector& ExitDir,
		TArrayView<const FIFReservedTemplateSlot> ReservedSlots)
	{
		if (!IsValid(World))
		{
			return false;
		}

		const FVector NormExit = ExitDir.GetSafeNormal2D();
		if (NormExit.IsNearlyZero())
		{
			return false;
		}

		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		if (!IsValid(Registry))
		{
			return false;
		}
		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);
		for (const AIFStructure* const Existing : AllStructures)
		{
			if (!IsValid(Existing) || !Existing->IsStructureAlive())
			{
				continue;
			}
			if (Existing->GetStructureType() == EIFStructureType::Gate)
			{
				continue;
			}
			if (IsPointInsideBarracksRallyCorridor(CandidateBarracksLoc, NormExit, Existing->GetActorLocation()))
			{
				return false;
			}
		}

		// Also guarantee future unbuilt template Walls/Towers never wall off this Barracks rally lane.
		for (const FIFReservedTemplateSlot& Reserved : ReservedSlots)
		{
			if (Reserved.StructureType == EIFStructureType::Gate)
			{
				continue;
			}
			if (IsPointInsideBarracksRallyCorridor(CandidateBarracksLoc, NormExit, Reserved.WorldLocation))
			{
				return false;
			}
		}

		// Verify the doorway exit lane lands on navigable ground (distances derived from BarracksRallyForwardLengthCm).
		if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			IsValid(NavSys))
		{
			const float NearProbeDist = BarracksRallyForwardLengthCm * 0.25f;
			const float MidProbeDist = BarracksRallyForwardLengthCm * 0.50f;
			const FVector QueryExtent(80.f, 80.f, 220.f);
			FNavLocation Projected;
			if (!NavSys->ProjectPointToNavigation(CandidateBarracksLoc + NormExit * NearProbeDist, Projected, QueryExtent)
				|| !NavSys->ProjectPointToNavigation(CandidateBarracksLoc + NormExit * MidProbeDist, Projected, QueryExtent))
			{
				return false;
			}
		}

		return true;
	}

	bool CanAffordWithReservePolicy(
		const UIFEconomySubsystem* Economy,
		uint8 TeamId,
		EIFStructureType StructureType,
		const UIFStructureDataAsset* StructureData,
		int32 ReserveSupplies,
		int32 ReservePower)
	{
		if (!IsValid(Economy) || !IsValid(StructureData))
		{
			return false;
		}
		const FIFResourceBundle Cost = Economy->ResolveStructureCost(StructureType, StructureData);
		const FIFResourceBundle Balances = Economy->GetTeamBalances(TeamId);
		return (Balances.Supplies - Cost.Supplies) >= ReserveSupplies
			&& (Balances.Power - Cost.Power) >= ReservePower;
	}

	void LogBuiltStructure(const UWorld* World, const AIFStructure* BuiltStructure)
	{
		if (!IsValid(World) || !IsValid(BuiltStructure))
		{
			return;
		}

		FIFResourceBundle PostBalances;
		if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			PostBalances = Economy->GetTeamBalances(BuiltStructure->GetGenericTeamId().GetId());
		}

		const FVector Loc = BuiltStructure->GetActorLocation();
		UE_LOG(LogIFCommander, Log,
			TEXT("[%.1fs] Action: Built %s at (%.0f, %.0f, %.0f) | Supplies: %d, Power: %d"),
			World->GetTimeSeconds(),
			FIFCommanderBaseBuilder::StructureTypeToLabel(BuiltStructure->GetStructureType()),
			Loc.X, Loc.Y, Loc.Z,
			PostBalances.Supplies,
			PostBalances.Power);
	}

	AIFStructure* TryPlaceSnappedCandidate(
		UWorld* World,
		FGenericTeamId BuilderTeamId,
		UIFStructureDataAsset* StructureData,
		const FVector& RawLocation,
		float DesiredYawDegrees,
		bool bEnforceKeepOutAfterSnap,
		bool bCheckBarracksRallyCorridor,
		EIFPlacementInvalidReason& OutInvalidReason)
	{
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		if (!IsValid(World) || !IsValid(StructureData))
		{
			return nullptr;
		}

		FVector GroundLoc = RawLocation;
		const AActor* GroundActor = nullptr;
		FVector GroundNormal = FVector::UpVector;
		if (!TraceGroundAtLocation(World, RawLocation, GroundLoc, GroundActor, GroundNormal))
		{
			OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
			return nullptr;
		}

		FIFSnapSolverScratch Scratch;
		FIFBuildingSnapSolver::GatherAliveStructures(
			World, BuilderTeamId, nullptr, Scratch.AllAliveStructures, Scratch.FriendlyStructures);

		FIFSnapQuery Query;
		Query.World = World;
		Query.Data = StructureData;
		Query.CursorGroundLocation = GroundLoc;
		Query.FreeYawIndex = FMath::RoundToInt(FRotator::NormalizeAxis(DesiredYawDegrees) / 90.f);
		Query.SnapRadiusCm = ConnectorSnapRadiusCm;
		Query.BonusPadSnapRadiusCm = BonusPadSnapRadiusCm;
		Query.BuilderTeamId = BuilderTeamId;

		FIFSnapResult Snap = FIFBuildingSnapSolver::SolvePlacementTransform(
			Query, Scratch.FriendlyStructures, Scratch);
		if (!Snap.bSnapped)
		{
			Snap.YawDegrees = DesiredYawDegrees;
		}

		const bool bIsPerimeterPiece = (StructureData->StructureType != EIFStructureType::Barracks
			&& StructureData->StructureType != EIFStructureType::GoldMine
			&& StructureData->StructureType != EIFStructureType::PowerExtractor
			&& StructureData->StructureType != EIFStructureType::Keep);

		if (bEnforceKeepOutAfterSnap && IsInsideKeepOrBarracksKeepOut(World, BuilderTeamId, Snap.Location, bCheckBarracksRallyCorridor, bIsPerimeterPiece))
		{
			OutInvalidReason = EIFPlacementInvalidReason::BlockedByObstacle;
			return nullptr;
		}

		OutInvalidReason = EIFPlacementInvalidReason::None;
		FIFStructurePlacementRequest Request;
		Request.World = World;
		Request.TeamId = BuilderTeamId;
		Request.StructureData = StructureData;
		Request.Location = Snap.Location;
		Request.YawDegrees = Snap.YawDegrees;
		Request.HostStructure = Snap.HostStructure.Get();
		Request.PreSolvedSnap = &Snap;
		Request.GroundActor = GroundActor;
		Request.GroundNormal = GroundNormal;

		AIFStructure* const Built = FIFStructurePlacementService::TryPlaceStructureForTeam(Request, OutInvalidReason);

		if (IsValid(Built))
		{
			LogBuiltStructure(World, Built);
		}
		return Built;
	}

	float ComputeSectorThreatHeat(
		const FIFCommanderBoardSnapshot& Snapshot,
		bool bIsMidfieldTerritory,
		EIFBaseSector Sector)
	{
		if (bIsMidfieldTerritory)
		{
			return Snapshot.MidThreatHeat;
		}

		switch (Sector)
		{
		case EIFBaseSector::Front:      return Snapshot.HomeFrontThreatHeat;
		case EIFBaseSector::LeftFlank:  return Snapshot.HomeLeftThreatHeat;
		case EIFBaseSector::RightFlank: return Snapshot.HomeRightThreatHeat;
		case EIFBaseSector::Rear:       return Snapshot.HomeRearThreatHeat;
		case EIFBaseSector::Core:
		default:                        return Snapshot.HomeFrontThreatHeat;
		}
	}

	float EstimateStructureFootprintRadius(const UIFStructureDataAsset* Data)
	{
		if (!IsValid(Data))
		{
			return 180.f;
		}
		const FVector Ext = IFStructureBounds::GetFootprintExtent(Data);
		return FMath::Max(140.f, FMath::Max(Ext.X, Ext.Y));
	}

	/**
	 * Generates candidate XY ground coordinates inside a territory on a regular spatial lattice,
	 * plus tight ring samples around Keep/center for high-coverage fallback scoring.
	 */
	void GenerateTerritorySpatialCandidates(
		const UWorld* World,
		const AIFTerritory* Territory,
		float MarginFromBorderCm,
		float GridStepCm,
		TArray<FVector>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!IsValid(World) || !IsValid(Territory))
		{
			return;
		}

		const FVector Center = Territory->GetActorLocation();
		// Anchor floor reference Z by tracing the ground at the territory flag (actor root Z may sit offset below the playable courtyard floor).
		float RefFloorZ = Center.Z;
		{
			FVector FlagGround = Center;
			const AActor* FlagGroundActor = nullptr;
			FVector FlagGroundNormal = FVector::UpVector;
			if (TraceGroundAtLocation(World, Territory->GetFlagWorldLocation(), FlagGround, FlagGroundActor, FlagGroundNormal))
			{
				RefFloorZ = FlagGround.Z;
			}
		}

		const FVector ForwardDir = ComputeTerritoryForwardDir(Territory);
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		const FVector2D HalfExt = Territory->GetTerritoryHalfExtent();
		const float MaxFwd = FMath::Max(200.f, HalfExt.X - MarginFromBorderCm);
		const float MaxRight = FMath::Max(200.f, HalfExt.Y - MarginFromBorderCm);
		const float Step = FMath::Max(40.f, GridStepCm);

		for (float Fwd = MaxFwd; Fwd >= -MaxFwd; Fwd -= Step)
		{
			for (float Right = -MaxRight; Right <= MaxRight; Right += Step)
			{
				FVector Cand = Center + ForwardDir * Fwd + RightDir * Right;
				Cand.Z = RefFloorZ;
				if (!Territory->ContainsPoint2D(Cand))
				{
					continue;
				}
				FVector GroundLoc = Cand;
				const AActor* GroundActor = nullptr;
				FVector GroundNormal = FVector::UpVector;
				// Reject elevated perimeter parapets/cliffs above the playable courtyard floor.
				if (!TraceGroundAtLocation(World, Cand, GroundLoc, GroundActor, GroundNormal)
					|| FMath::Abs(GroundLoc.Z - RefFloorZ) > 90.f)
				{
					continue;
				}
				OutCandidates.Add(GroundLoc);
			}
		}
	}

	AIFStructure* TryBuildResourceOnPad(
		UWorld* World,
		EIFStructureType StructureType,
		EIFResourceType DesiredResource,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		int32 ReserveSupplies,
		int32 ReservePower,
		TArrayView<const FIFReservedTemplateSlot> ReservedSlots,
		FIFCommanderBuildFailure* OutFailureReason)
	{
		UIFStructureDataAsset* const Data = GetStructureData(World, StructureType);
		const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
		const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
		if (!IsValid(World) || !IsValid(Data) || !IsValid(Economy) || !IsValid(GS))
		{
			return nullptr;
		}

		if (!CanAffordWithReservePolicy(Economy, Snapshot.TeamId.GetId(), StructureType, Data, ReserveSupplies, ReservePower))
		{
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				OutFailureReason->Reason = EIFPlacementInvalidReason::InsufficientResources;
				OutFailureReason->Message = FString::Printf(TEXT("%s(Pad): InsufficientResources"),
					FIFCommanderBaseBuilder::StructureTypeToLabel(StructureType));
			}
			return nullptr;
		}

		TArray<const AIFEconomyBonusZone*> HomeFriendlyPads;
		TArray<const AIFEconomyBonusZone*> MidFriendlyPads;

		TArray<AIFEconomyBonusZone*> BonusZones;
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			Registry->GetBonusZones(BonusZones);
		}
		for (const AIFEconomyBonusZone* const Pad : BonusZones)
		{
			if (!IsValid(Pad)
				|| Pad->GetResourceType() != DesiredResource
				|| Pad->IsOccupiedByEconomyStructure(World))
			{
				continue;
			}

			const FVector PadLoc = Pad->GetActorLocation();
			const AIFTerritory* const PadTerr = GS->FindTerritoryAtLocation(PadLoc);
			if (!IsValid(PadTerr) || PadTerr->GetGenericTeamId() != Snapshot.TeamId || !PadTerr->HasActiveKeep())
			{
				continue;
			}

			if (PadTerr->IsInitiallyNeutralTerritory())
			{
				if (PadTerr->HasFriendlyBuildPresence(Snapshot.TeamId))
				{
					MidFriendlyPads.Add(Pad);
				}
			}
			else
			{
				HomeFriendlyPads.Add(Pad);
			}
		}

		auto TryPadList = [&](const TArray<const AIFEconomyBonusZone*>& Pads) -> AIFStructure*
		{
			for (const AIFEconomyBonusZone* const Pad : Pads)
			{
				const FVector PadLoc = Pad->GetActorLocation();
				if (IsInsideKeepOrBarracksKeepOut(World, Snapshot.TeamId, PadLoc, false))
				{
					continue;
				}
				const float FacingYaw = ComputeBattlefieldForwardDir(PadLoc).Rotation().Yaw;
				EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
				if (AIFStructure* const Built = TryPlaceSnappedCandidate(World, Snapshot.TeamId, Data, PadLoc, FacingYaw, true, false, InvalidReason))
				{
					return Built;
				}
				if (OutFailureReason && OutFailureReason->IsEmpty())
				{
					OutFailureReason->Reason = InvalidReason;
					OutFailureReason->Message = FString::Printf(TEXT("%s(Pad): %s"),
						FIFCommanderBaseBuilder::StructureTypeToLabel(StructureType),
						FIFCommanderBaseBuilder::InvalidReasonToLabel(InvalidReason));
				}
			}
			return nullptr;
		};

		// Prefer midfield Bonus Pads when captured & unlocked; fallback to Home pads.
		if (AIFStructure* const BuiltMid = TryPadList(MidFriendlyPads))
		{
			return BuiltMid;
		}
		return TryPadList(HomeFriendlyPads);
	}

	AIFStructure* TryBuildResourceNonPadSpatial(
		UWorld* World,
		EIFStructureType StructureType,
		const AIFTerritory* TargetTerritory,
		const AIFStructure* Keep,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		TArrayView<const FIFReservedTemplateSlot> ReservedSlots,
		FIFCommanderBuildFailure* OutFailureReason)
	{
		UIFStructureDataAsset* const Data = GetStructureData(World, StructureType);
		const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
		if (!IsValid(World) || !IsValid(Data) || !IsValid(Economy) || !IsValid(TargetTerritory) || !TargetTerritory->HasActiveKeep())
		{
			return nullptr;
		}

		if (!CanAffordWithReservePolicy(Economy, Snapshot.TeamId.GetId(), StructureType, Data, Config.SuppliesReserve, Config.PowerReserve))
		{
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				OutFailureReason->Reason = EIFPlacementInvalidReason::InsufficientResources;
				OutFailureReason->Message = FString::Printf(TEXT("%s(Spatial): InsufficientResources"),
					FIFCommanderBaseBuilder::StructureTypeToLabel(StructureType));
			}
			return nullptr;
		}

		const FVector TerrCenter = TargetTerritory->GetActorLocation();
		const FVector KeepLoc = IsValid(Keep) ? Keep->GetActorLocation() : TerrCenter;
		const FVector ForwardDir = ComputeTerritoryForwardDir(TargetTerritory);
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		const float FacingYaw = ForwardDir.Rotation().Yaw;
		const float StructRadius = EstimateStructureFootprintRadius(Data);
		const float FlagClearRadiusSq = FMath::Square(TargetTerritory->GetFlagCaptureRadius() + StructRadius + 60.f);

		TArray<FVector> Candidates;
		GenerateTerritorySpatialCandidates(World, TargetTerritory, 200.f, 140.f, Candidates);

		struct FScoredSite
		{
			FVector Location;
			float Score;
		};
		TArray<FScoredSite> ScoredSites;
		ScoredSites.Reserve(Candidates.Num());

		for (const FVector& Cand : Candidates)
		{
			if (FVector::DistSquared2D(Cand, TargetTerritory->GetFlagWorldLocation()) < FlagClearRadiusSq)
			{
				continue;
			}
			if (IsInsideKeepOrBarracksKeepOut(World, Snapshot.TeamId, Cand, true))
			{
				continue;
			}
			if (IsTooCloseToBonusZones(World, Cand, 150.f))
			{
				continue;
			}
			if (OverlapsReservedTemplateSlot(Data, Cand, FacingYaw, StructRadius, ReservedSlots, 30.f))
			{
				continue;
			}

			const FVector DeltaFromCenter = Cand - TerrCenter;
			const float FwdOffset = FVector::DotProduct(DeltaFromCenter, ForwardDir);
			const float RightOffset = FVector::DotProduct(DeltaFromCenter, RightDir);
			const float DistToKeep = FVector::Dist2D(Cand, KeepLoc);

			// Economy buildings score higher behind the front curtain, safely flanking the Keep.
			float Score = 1.0f;
			Score -= FwdOffset * 0.0007f;
			Score -= FMath::Abs(DistToKeep - 640.f) * 0.0005f;
			if (RightOffset < -200.f && Snapshot.HomeLeftThreatHeat > 0.2f)
			{
				Score -= Snapshot.HomeLeftThreatHeat * 0.45f;
			}
			if (RightOffset > 200.f && Snapshot.HomeRightThreatHeat > 0.2f)
			{
				Score -= Snapshot.HomeRightThreatHeat * 0.45f;
			}

			ScoredSites.Add({ Cand, Score });
		}

		ScoredSites.Sort([](const FScoredSite& A, const FScoredSite& B) { return A.Score > B.Score; });

		EIFPlacementInvalidReason LastReason = EIFPlacementInvalidReason::InvalidLocation;
		for (const FScoredSite& Site : ScoredSites)
		{
			EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
			if (AIFStructure* const Built = TryPlaceSnappedCandidate(
				World, Snapshot.TeamId, Data, Site.Location, FacingYaw, true, true, InvalidReason))
			{
				return Built;
			}
			LastReason = InvalidReason;
		}

		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			OutFailureReason->Reason = LastReason;
			OutFailureReason->Message = FString::Printf(TEXT("%s(Spatial): %s"),
				FIFCommanderBaseBuilder::StructureTypeToLabel(StructureType),
				FIFCommanderBaseBuilder::InvalidReasonToLabel(LastReason));
		}
		return nullptr;
	}
}

void FIFCommanderBaseBuilder::GatherPreloadAssetPaths(const UWorld* World, TArray<FSoftObjectPath>& OutAssetPaths)
{
	const UIFCommanderBuildCatalog* const Catalog = GetBuildCatalog(World);
	if (!IsValid(Catalog))
	{
		return;
	}
	for (const auto& Entry : Catalog->Structures)
	{
		if (!Entry.Value.IsNull())
		{
			OutAssetPaths.AddUnique(Entry.Value.ToSoftObjectPath());
		}
	}
	for (const TSoftObjectPtr<UIFFortressTemplateDataAsset>& Asset : Catalog->DefaultFortressTemplates)
	{
		if (!Asset.IsNull())
		{
			OutAssetPaths.AddUnique(Asset.ToSoftObjectPath());
		}
	}
}

const TCHAR* FIFCommanderBaseBuilder::StructureTypeToLabel(EIFStructureType StructureType)
{
	switch (StructureType)
	{
	case EIFStructureType::Keep:        return TEXT("Keep");
	case EIFStructureType::Barracks:    return TEXT("Barracks");
	case EIFStructureType::GoldMine:       return TEXT("GoldMine");
	case EIFStructureType::PowerExtractor: return TEXT("PowerExtractor");
	case EIFStructureType::GuardTower:  return TEXT("GuardTower");
	case EIFStructureType::WallStairs:  return TEXT("WallStairs");
	case EIFStructureType::WallSegment: return TEXT("WallSegment");
	case EIFStructureType::WallCorner:  return TEXT("WallCorner");
	case EIFStructureType::Gate:        return TEXT("Gate");
	default:                            return TEXT("Structure");
	}
}

const TCHAR* FIFCommanderBaseBuilder::InvalidReasonToLabel(EIFPlacementInvalidReason Reason)
{
	switch (Reason)
	{
	case EIFPlacementInvalidReason::None:                  return TEXT("None");
	case EIFPlacementInvalidReason::OutsideOwnedTerritory: return TEXT("OutsideOwnedTerritory");
	case EIFPlacementInvalidReason::NoStandingKeep:        return TEXT("NoStandingKeep");
	case EIFPlacementInvalidReason::HeroNotInTerritory:    return TEXT("HeroNotInTerritory");
	case EIFPlacementInvalidReason::KeepAlreadyExists:     return TEXT("KeepAlreadyExists");
	case EIFPlacementInvalidReason::TooCloseToFlag:        return TEXT("TooCloseToFlag");
	case EIFPlacementInvalidReason::SlopeTooSteep:         return TEXT("SlopeTooSteep");
	case EIFPlacementInvalidReason::BlockedByObstacle:     return TEXT("BlockedByObstacle");
	case EIFPlacementInvalidReason::BlockedByUnit:         return TEXT("BlockedByUnit");
	case EIFPlacementInvalidReason::InsufficientResources: return TEXT("InsufficientResources");
	case EIFPlacementInvalidReason::InvalidLocation:       return TEXT("InvalidLocation");
	default:                                               return TEXT("Unknown");
	}
}

const UIFFortressTemplateDataAsset* FIFCommanderBaseBuilder::ResolveTemplateForTerritory(
	const AIFTerritory* Territory,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config)
{
	const bool bIsMidfield = IsValid(Territory) && Territory->IsInitiallyNeutralTerritory();
	const EIFTemplateTerritoryRole DesiredRole = bIsMidfield
		? EIFTemplateTerritoryRole::Midfield
		: EIFTemplateTerritoryRole::Home;

	const bool bUnderThreatEscalation = (Snapshot.ConsecutiveFailedAssaults > 0)
		|| (Snapshot.LocalAttackerCount > 0)
		|| (Snapshot.HomeFrontThreatHeat > 0.1f)
		|| (Snapshot.HomeLeftThreatHeat > 0.1f)
		|| (Snapshot.HomeRightThreatHeat > 0.1f)
		|| (Snapshot.HomeRearThreatHeat > 0.1f);

	TArray<const UIFFortressTemplateDataAsset*, TInlineAllocator<8>> Pool;
	for (const TObjectPtr<UIFFortressTemplateDataAsset>& Asset : Config.FortressTemplates)
	{
		if (IsValid(Asset))
		{
			Pool.Add(Asset.Get());
		}
	}
	if (Pool.IsEmpty())
	{
		if (const UIFCommanderBuildCatalog* const Catalog = GetBuildCatalog(Territory->GetWorld()); IsValid(Catalog))
		{
			for (const TSoftObjectPtr<UIFFortressTemplateDataAsset>& Asset : Catalog->DefaultFortressTemplates)
			{
				if (const UIFFortressTemplateDataAsset* const Loaded = Asset.Get())
				{
					Pool.AddUnique(Loaded);
				}
			}
		}
	}

	const UIFFortressTemplateDataAsset* FallbackCandidate = nullptr;
	for (const UIFFortressTemplateDataAsset* const Template : Pool)
	{
		if (Template->TerritoryRole != DesiredRole && Template->TerritoryRole != EIFTemplateTerritoryRole::Any)
		{
			continue;
		}
		if (!IsValid(FallbackCandidate))
		{
			FallbackCandidate = Template;
		}
		if (!Template->SupportsPreset(Snapshot.ActivePersonalityPreset))
		{
			continue;
		}
		if (!bIsMidfield && bUnderThreatEscalation && Template->bEscalateToEnclosedUnderSiege)
		{
			// Skip lightweight aggressive template when Home is pressured or an assault failed; escalate to full CitadelBox.
			continue;
		}
		return Template;
	}

	// Second pass if escalation skipped the only preset-matching template: pick the first non-escalating Home template (CitadelBox).
	for (const UIFFortressTemplateDataAsset* const Template : Pool)
	{
		if ((Template->TerritoryRole == DesiredRole || Template->TerritoryRole == EIFTemplateTerritoryRole::Any)
			&& !Template->bEscalateToEnclosedUnderSiege)
		{
			return Template;
		}
	}

	return FallbackCandidate;
}

AIFStructure* FIFCommanderBaseBuilder::TryBuildBarracks(
	UWorld* World,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	bool bRequireReserves,
	FIFCommanderBuildFailure* OutFailureReason,
	const AIFTerritory* PreferredTerritory)
{
	if (!IsValid(World))
	{
		return nullptr;
	}
	if (Snapshot.FriendlyKeepCount <= 0)
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::NoStandingKeep, TEXT("Barracks: NoStandingKeep") };
		}
		return nullptr;
	}

	const AIFTerritory* TargetTerritory = PreferredTerritory;
	const AIFStructure* Keep = nullptr;
	if (IsValid(TargetTerritory))
	{
		if (TargetTerritory->GetGenericTeamId() != Snapshot.TeamId || !TargetTerritory->HasActiveKeep())
		{
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				*OutFailureReason = { EIFPlacementInvalidReason::NoStandingKeep, TEXT("Barracks: NoStandingKeep") };
			}
			return nullptr;
		}
		Keep = TargetTerritory->GetActiveKeep();
	}
	else if (!FindTeamHomeTerritory(World, Snapshot.TeamId, TargetTerritory, Keep))
	{
		return nullptr;
	}

	if (TargetTerritory->IsInitiallyNeutralTerritory()
		&& !TargetTerritory->HasFriendlyBuildPresence(Snapshot.TeamId))
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::HeroNotInTerritory, TEXT("Barracks: HeroNotInTerritory") };
		}
		return nullptr;
	}

	UIFStructureDataAsset* const BarracksData = GetStructureData(World, EIFStructureType::Barracks);
	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(BarracksData) || !IsValid(Economy))
	{
		return nullptr;
	}

	const int32 ReserveS = bRequireReserves ? (Config.SuppliesReserve * 2) : 0;
	const int32 ReserveP = bRequireReserves ? (Config.PowerReserve * 2) : 0;
	if (!CanAffordWithReservePolicy(Economy, Snapshot.TeamId.GetId(), EIFStructureType::Barracks, BarracksData, ReserveS, ReserveP))
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::InsufficientResources, TEXT("Barracks: InsufficientResources") };
		}
		return nullptr;
	}

	TArray<FIFReservedTemplateSlot> ReservedSlots;
	GatherAllUnbuiltTemplateReservations(World, Snapshot, Config, ReservedSlots);

	const FVector TerrCenter = TargetTerritory->GetActorLocation();
	const FVector KeepLoc = IsValid(Keep) ? Keep->GetActorLocation() : TerrCenter;
	const FVector ForwardDir = ComputeTerritoryForwardDir(TargetTerritory);
	const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
	const float DoorYawOffset = ResolveBarracksDoorYawOffsetDegrees(BarracksData);
	const float BarracksYaw = FRotator::NormalizeAxis(ForwardDir.Rotation().Yaw - DoorYawOffset);
	const float BarracksRadius = EstimateStructureFootprintRadius(BarracksData);
	const float FlagClearRadiusSq = FMath::Square(TargetTerritory->GetFlagCaptureRadius() + BarracksRadius + 65.f);

	TArray<FVector> Candidates;
	GenerateTerritorySpatialCandidates(World, TargetTerritory, 180.f, 120.f, Candidates);

	struct FScoredSite
	{
		FVector Location;
		float Score;
	};
	TArray<FScoredSite> ScoredSites;
	ScoredSites.Reserve(Candidates.Num());

	for (const FVector& Cand : Candidates)
	{
		if (FVector::DistSquared2D(Cand, TargetTerritory->GetFlagWorldLocation()) < FlagClearRadiusSq)
		{
			continue;
		}
		if (IsInsideKeepOrBarracksKeepOut(World, Snapshot.TeamId, Cand, true))
		{
			continue;
		}
		if (IsTooCloseToBonusZones(World, Cand, 140.f))
		{
			continue;
		}
		if (OverlapsReservedTemplateSlot(BarracksData, Cand, BarracksYaw, BarracksRadius, ReservedSlots, 30.f))
		{
			continue;
		}
		if (!DoesProspectiveBarracksHaveClearRally(World, Cand, ForwardDir, ReservedSlots))
		{
			continue;
		}

		const FVector Delta = Cand - TerrCenter;
		const float FwdOffset = FVector::DotProduct(Delta, ForwardDir);
		const float RightOffset = FVector::DotProduct(Delta, RightDir);
		const float DistToKeep = FVector::Dist2D(Cand, KeepLoc);

		// Score: favor flanked courtyard placement behind front walls, close enough to Gate/Keep with safe cover.
		float Score = 1.0f;
		Score -= FMath::Abs(DistToKeep - 620.f) * 0.0007f;
		Score -= FMath::Abs(RightOffset) * 0.00025f;
		if (!TargetTerritory->IsInitiallyNeutralTerritory())
		{
			// Keep Home Barracks inside interior courtyard rather than exposed against outer edge.
			if (FwdOffset > 520.f)
			{
				Score -= 0.40f;
			}
		}
		ScoredSites.Add({ Cand, Score });
	}

	ScoredSites.Sort([](const FScoredSite& A, const FScoredSite& B) { return A.Score > B.Score; });

	EIFPlacementInvalidReason LastReason = EIFPlacementInvalidReason::InvalidLocation;
	for (const FScoredSite& Site : ScoredSites)
	{
		EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
		if (AIFStructure* const Built = TryPlaceSnappedCandidate(
			World, Snapshot.TeamId, BarracksData, Site.Location, BarracksYaw, true, true, InvalidReason))
		{
			return Built;
		}
		LastReason = InvalidReason;
	}

	if (OutFailureReason && OutFailureReason->IsEmpty())
	{
		*OutFailureReason = { LastReason, FString::Printf(TEXT("Barracks: %s"), InvalidReasonToLabel(LastReason)) };
	}
	return nullptr;
}

AIFStructure* FIFCommanderBaseBuilder::TryBuildMidfieldKeep(
	UWorld* World,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	FIFCommanderBuildFailure* OutFailureReason)
{
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	UIFStructureDataAsset* const KeepData = GetStructureData(World, EIFStructureType::Keep);
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(World) || !IsValid(GS) || !IsValid(KeepData) || !IsValid(Economy))
	{
		return nullptr;
	}

	if (!CanAffordWithReservePolicy(Economy, Snapshot.TeamId.GetId(), EIFStructureType::Keep, KeepData, 0, 0))
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::InsufficientResources, TEXT("MidfieldKeep: InsufficientResources") };
		}
		return nullptr;
	}

	TArray<FIFReservedTemplateSlot> ReservedSlots;
	GatherAllUnbuiltTemplateReservations(World, Snapshot, Config, ReservedSlots);

	const float KeepRadius = EstimateStructureFootprintRadius(KeepData);

	for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
	{
		const AIFTerritory* const Terr = TerrWeak.Get();
		if (!IsValid(Terr)
			|| Terr->GetGenericTeamId() != Snapshot.TeamId
			|| !Terr->IsInitiallyNeutralTerritory()
			|| Terr->HasActiveKeep())
		{
			continue;
		}
		if (!Terr->HasFriendlyBuildPresence(Snapshot.TeamId))
		{
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				*OutFailureReason = { EIFPlacementInvalidReason::HeroNotInTerritory, TEXT("MidfieldKeep: HeroNotInTerritory") };
			}
			continue;
		}

		const FVector TerrCenter = Terr->GetActorLocation();
		const FVector ForwardDir = ComputeTerritoryForwardDir(Terr);
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		const float KeepYaw = ForwardDir.Rotation().Yaw;
		const float FlagClearRadiusSq = FMath::Square(Terr->GetFlagCaptureRadius() + KeepRadius + 5.f);

		TArray<FVector> Candidates;
		GenerateTerritorySpatialCandidates(World, Terr, 240.f, 45.f, Candidates);

		struct FScoredKeepSite
		{
			FVector Location;
			float Score;
		};
		TArray<FScoredKeepSite> ScoredSites;

		for (const FVector& Cand : Candidates)
		{
			if (FVector::DistSquared2D(Cand, Terr->GetFlagWorldLocation()) < FlagClearRadiusSq)
			{
				continue;
			}
			if (IsTooCloseToBonusZones(World, Cand, 120.f))
			{
				continue;
			}
			if (OverlapsReservedTemplateSlot(KeepData, Cand, KeepYaw, KeepRadius, ReservedSlots, 5.f))
			{
				continue;
			}

			const FVector Delta = Cand - TerrCenter;
			const float FwdOffset = FVector::DotProduct(Delta, ForwardDir);
			const float RightOffset = FVector::DotProduct(Delta, RightDir);

			// Anchor Keep safely inside rear stronghold interior (negative Forward = behind Flag toward friendly Home).
			if (FwdOffset > -260.f)
			{
				continue;
			}

			float MinWallDist = 2000.f;
			for (const FIFReservedTemplateSlot& Reserved : ReservedSlots)
			{
				MinWallDist = FMath::Min(MinWallDist, FVector::Dist2D(Cand, Reserved.WorldLocation) - Reserved.ReservedRadiusCm);
			}

			const float Score = 1.0f
				+ (MinWallDist * 0.002f)
				- (FMath::Abs(RightOffset) * 0.003f)
				- (FMath::Abs(FwdOffset + 540.f) * 0.001f);
			ScoredSites.Add({ Cand, Score });
		}

		ScoredSites.Sort([](const FScoredKeepSite& A, const FScoredKeepSite& B) { return A.Score > B.Score; });

		for (const FScoredKeepSite& Site : ScoredSites)
		{
			EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
			if (AIFStructure* const Built = TryPlaceSnappedCandidate(World, Snapshot.TeamId, KeepData, Site.Location, KeepYaw, false, false, InvalidReason))
			{
				return Built;
			}
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				*OutFailureReason = { InvalidReason, FString::Printf(TEXT("MidfieldKeep: %s"), InvalidReasonToLabel(InvalidReason)) };
			}
		}
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			OutFailureReason->Reason = EIFPlacementInvalidReason::InvalidLocation;
			OutFailureReason->Message = FString::Printf(TEXT("MidfieldKeep: NoValidSpatialSite (Candidates=%d, Scored=%d)"), Candidates.Num(), ScoredSites.Num());
		}
	}

	return nullptr;
}

AIFStructure* FIFCommanderBaseBuilder::TryExecuteExpand(
	UWorld* World,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	FIFCommanderBuildFailure* OutFailureReason)
{
	if (!IsValid(World))
	{
		return nullptr;
	}
	if (Snapshot.FriendlyKeepCount <= 0)
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::NoStandingKeep, TEXT("Expand: NoStandingKeep") };
		}
		return nullptr;
	}

	const AIFTerritory* HomeTerritory = nullptr;
	const AIFStructure* HomeKeep = nullptr;
	if (!FindTeamHomeTerritory(World, Snapshot.TeamId, HomeTerritory, HomeKeep))
	{
		return nullptr;
	}

	const int32 TotalEcoStructures = Snapshot.FriendlySupplyBayCount + Snapshot.FriendlyPowerExtractorCount;
	const bool bNeedSuppliesUrgently = Snapshot.bIsTeamStarving || (Snapshot.NetSuppliesPerCycle <= 3);
	const bool bPreferSupplies = bNeedSuppliesUrgently
		|| (Snapshot.NetSuppliesPerCycle <= Snapshot.NetPowerPerCycle)
		|| (Snapshot.FriendlySupplyBayCount <= Snapshot.FriendlyPowerExtractorCount);

	const EIFStructureType FirstType = bPreferSupplies ? EIFStructureType::GoldMine : EIFStructureType::PowerExtractor;
	const EIFResourceType FirstRes = bPreferSupplies ? EIFResourceType::Supplies : EIFResourceType::Power;
	const EIFStructureType SecondType = bPreferSupplies ? EIFStructureType::PowerExtractor : EIFStructureType::GoldMine;
	const EIFResourceType SecondRes = bPreferSupplies ? EIFResourceType::Power : EIFResourceType::Supplies;

	const int32 PadReserveS = bNeedSuppliesUrgently ? 0 : ((TotalEcoStructures >= 2) ? (Config.SuppliesReserve / 2) : 0);
	const int32 PadReserveP = (TotalEcoStructures >= 2) ? (Config.PowerReserve / 2) : 0;

	TArray<FIFReservedTemplateSlot> ReservedSlots;
	GatherAllUnbuiltTemplateReservations(World, Snapshot, Config, ReservedSlots);

	// 1. Captured neutral territory must build its Keep first to unlock Midfield buildings & walls.
	if (Snapshot.bHasCapturedMidTerritoryNeedingKeep)
	{
		if (AIFStructure* const MidKeep = TryBuildMidfieldKeep(World, Snapshot, Config, OutFailureReason))
		{
			return MidKeep;
		}
		if (TotalEcoStructures >= 2 && !bNeedSuppliesUrgently)
		{
			return nullptr;
		}
	}

	// 2. Claim unoccupied Bonus Pads (110 cm snap) across Keep-enabled territories.
	if (AIFStructure* const Built = TryBuildResourceOnPad(World, FirstType, FirstRes, Snapshot, Config, PadReserveS, PadReserveP, ReservedSlots, OutFailureReason))
	{
		return Built;
	}
	if (!bNeedSuppliesUrgently)
	{
		if (AIFStructure* const Built = TryBuildResourceOnPad(World, SecondType, SecondRes, Snapshot, Config, PadReserveS, PadReserveP, ReservedSlots, OutFailureReason))
		{
			return Built;
		}
	}

	// 3. Restrained Barracks: max 1 forward Midfield Barracks (near MidKeep) OR extra Home Barracks only if genuinely behind & queue-clogged.
	if (Snapshot.FriendlyBarracksCount > 0 && Snapshot.FriendlyBarracksCount < Config.MaxBarracksCount && !Snapshot.bIsTeamStarving)
	{
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
			{
				const AIFTerritory* const Terr = TerrWeak.Get();
				if (IsValid(Terr)
					&& Terr->GetGenericTeamId() == Snapshot.TeamId
					&& Terr->IsInitiallyNeutralTerritory()
					&& Terr->HasActiveKeep()
					&& Snapshot.FriendlyMidBarracksCount == 0
					&& Snapshot.Supplies >= 180)
				{
					if (AIFStructure* const ForwardBarracks = TryBuildBarracks(World, Snapshot, Config, true, OutFailureReason, Terr))
					{
						return ForwardBarracks;
					}
				}
			}
		}

		const bool bBehindAndQueueCapped = (Snapshot.EnemyCombatants >= Snapshot.FriendlyCombatUnits + 5)
			&& (Snapshot.QueuedCombatUnits >= 2)
			&& (Snapshot.NetSuppliesPerCycle >= Snapshot.UnitSuppliesUpkeepPerCycle * 2);
		if (bBehindAndQueueCapped && Snapshot.FriendlyHomeBarracksCount < 2)
		{
			if (AIFStructure* const HomeExtraBarracks = TryBuildBarracks(World, Snapshot, Config, true, OutFailureReason, HomeTerritory))
			{
				return HomeExtraBarracks;
			}
		}
	}

	// 4. Spatial-scored non-pad economy fallback in Keep-enabled territory if income/economy is below target.
	const int32 DesiredEcoCount = Config.TargetEconomyStructureCount + (Snapshot.bHasCapturedMidTerritory ? 2 : 0);
	if (TotalEcoStructures < DesiredEcoCount || bNeedSuppliesUrgently)
	{
		if (AIFStructure* const Built = TryBuildResourceNonPadSpatial(World, FirstType, HomeTerritory, HomeKeep, Snapshot, Config, ReservedSlots, OutFailureReason))
		{
			return Built;
		}
		if (!bNeedSuppliesUrgently)
		{
			if (AIFStructure* const Built = TryBuildResourceNonPadSpatial(World, SecondType, HomeTerritory, HomeKeep, Snapshot, Config, ReservedSlots, OutFailureReason))
			{
				return Built;
			}
		}
	}

	return nullptr;
}

AIFStructure* FIFCommanderBaseBuilder::TryExecuteFortify(
	UWorld* World,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	FIFCommanderBuildFailure* OutFailureReason)
{
	if (!IsValid(World) || Snapshot.FriendlyDefenseStructureCount >= Config.TargetDefenseStructureCount)
	{
		return nullptr;
	}
	if (Snapshot.FriendlyKeepCount <= 0)
	{
		if (OutFailureReason && OutFailureReason->IsEmpty())
		{
			*OutFailureReason = { EIFPlacementInvalidReason::NoStandingKeep, TEXT("Fortify: NoStandingKeep") };
		}
		return nullptr;
	}

	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(Economy) || !IsValid(GS))
	{
		return nullptr;
	}

	const AIFTerritory* HomeTerritory = nullptr;
	const AIFStructure* HomeKeep = nullptr;
	if (!FindTeamHomeTerritory(World, Snapshot.TeamId, HomeTerritory, HomeKeep))
	{
		return nullptr;
	}

	AIFStructure* FirstBuilt = nullptr;
	int32 BuiltThisCall = 0;
	constexpr int32 MaxBuiltPerFortifyCall = 3;

	auto TryBuildTemplateInTerritory = [&](const AIFTerritory* Territory)
	{
		if (!IsValid(Territory) || !Territory->HasActiveKeep())
		{
			return;
		}
		const UIFFortressTemplateDataAsset* const Template = ResolveTemplateForTerritory(Territory, Snapshot, Config);
		if (!IsValid(Template) || Template->Pieces.IsEmpty())
		{
			return;
		}

		const bool bIsMidfield = Territory->IsInitiallyNeutralTerritory();
		const FVector AnchorLoc = Territory->GetActorLocation();
		const FVector ForwardDir = ComputeTerritoryForwardDir(Territory);
		const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
		const float BaseYaw = ForwardDir.Rotation().Yaw;

		// Sort pieces: Priority 1 (Gate & core cover towers) always build first, then highest live Sector Threat Heat, then BuildPriority.
		TArray<const FIFFortressTemplatePiece*> SortedPieces;
		SortedPieces.Reserve(Template->Pieces.Num());
		for (const FIFFortressTemplatePiece& Piece : Template->Pieces)
		{
			SortedPieces.Add(&Piece);
		}
		SortedPieces.Sort([&](const FIFFortressTemplatePiece& A, const FIFFortressTemplatePiece& B)
		{
			const bool bACorePrio = (A.BuildPriority <= 1);
			const bool bBCorePrio = (B.BuildPriority <= 1);
			if (bACorePrio != bBCorePrio)
			{
				return bACorePrio;
			}
			const float HeatA = ComputeSectorThreatHeat(Snapshot, bIsMidfield, A.Sector);
			const float HeatB = ComputeSectorThreatHeat(Snapshot, bIsMidfield, B.Sector);
			if (!FMath::IsNearlyEqual(HeatA, HeatB, 0.05f))
			{
				return HeatA > HeatB;
			}
			return A.BuildPriority < B.BuildPriority;
		});

		for (const FIFFortressTemplatePiece* const Piece : SortedPieces)
		{
			if (BuiltThisCall >= MaxBuiltPerFortifyCall
				|| (Snapshot.FriendlyDefenseStructureCount + BuiltThisCall) >= Config.TargetDefenseStructureCount)
			{
				break;
			}

			UIFStructureDataAsset* const StructData = GetStructureData(World, Piece->StructureType);
			if (!IsValid(StructData))
			{
				continue;
			}

			const FVector Candidate = AnchorLoc + ForwardDir * Piece->RelativeLocationCm.X + RightDir * Piece->RelativeLocationCm.Y;
			if (IsFortificationSlotOccupied(World, Snapshot.TeamId, Candidate))
			{
				continue;
			}

			if (IsInsideKeepOrBarracksKeepOut(World, Snapshot.TeamId, Candidate, false, true))
			{
				if (OutFailureReason && OutFailureReason->IsEmpty())
				{
					OutFailureReason->Reason = EIFPlacementInvalidReason::BlockedByObstacle;
					OutFailureReason->Message = FString::Printf(TEXT("%s: KeepOutZone"), StructureTypeToLabel(Piece->StructureType));
				}
				continue;
			}

			if (!CanAffordWithReservePolicy(Economy, Snapshot.TeamId.GetId(), Piece->StructureType, StructData, Config.SuppliesReserve, Config.PowerReserve))
			{
				if (OutFailureReason && OutFailureReason->IsEmpty())
				{
					OutFailureReason->Reason = EIFPlacementInvalidReason::InsufficientResources;
					OutFailureReason->Message = FString::Printf(TEXT("%s: InsufficientResources"), StructureTypeToLabel(Piece->StructureType));
				}
				return;
			}

			const float DesiredYaw = FRotator::NormalizeAxis(BaseYaw + Piece->RelativeYawDegrees);
			EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
			if (AIFStructure* const Built = TryPlaceSnappedCandidate(World, Snapshot.TeamId, StructData, Candidate, DesiredYaw, true, false, InvalidReason))
			{
				// New Gates start closed; AIFCommanderAIController::UpdateDynamicGateControls opens them on demand.
				if (AIFGateDoor* const Gate = Cast<AIFGateDoor>(Built))
				{
					Gate->SetGateOpen(false);
				}
				if (!IsValid(FirstBuilt))
				{
					FirstBuilt = Built;
				}
				++BuiltThisCall;
				continue;
			}
			if (OutFailureReason && OutFailureReason->IsEmpty())
			{
				OutFailureReason->Reason = InvalidReason;
				OutFailureReason->Message = FString::Printf(TEXT("%s: %s"),
					StructureTypeToLabel(Piece->StructureType),
					InvalidReasonToLabel(InvalidReason));
			}
		}
	};

	// Fortify held captured Midfield territory first (only once Keep & friendly presence exist), then Home Territory.
	for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
	{
		const AIFTerritory* const Terr = TerrWeak.Get();
		if (IsValid(Terr)
			&& Terr->GetGenericTeamId() == Snapshot.TeamId
			&& Terr->IsInitiallyNeutralTerritory()
			&& Terr->HasActiveKeep()
			&& Terr->HasFriendlyBuildPresence(Snapshot.TeamId))
		{
			TryBuildTemplateInTerritory(Terr);
			if (BuiltThisCall >= MaxBuiltPerFortifyCall)
			{
				break;
			}
		}
	}

	if (BuiltThisCall < MaxBuiltPerFortifyCall)
	{
		TryBuildTemplateInTerritory(HomeTerritory);
	}

	return FirstBuilt;
}

int32 FIFCommanderBaseBuilder::BuildTemplateSlotsForInspection(UWorld* World, int32 TemplateIndex, FGenericTeamId BuilderTeamId)
{
	if (!IsValid(World))
	{
		return 0;
	}

	const UIFCommanderBuildCatalog* const Catalog = GetBuildCatalog(World);
	const UIFFortressTemplateDataAsset* const Template = IsValid(Catalog) && !Catalog->DefaultFortressTemplates.IsEmpty()
		? Catalog->DefaultFortressTemplates[Catalog->DefaultFortressTemplates.IsValidIndex(TemplateIndex) ? TemplateIndex : 0].LoadSynchronous()
		: nullptr;
	if (!IsValid(Template) || Template->Pieces.IsEmpty())
	{
		return 0;
	}

	const AIFTerritory* TargetTerr = nullptr;
	if (TemplateIndex == 2)
	{
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
			{
				const AIFTerritory* const Terr = TerrWeak.Get();
				if (IsValid(Terr) && Terr->IsInitiallyNeutralTerritory())
				{
					TargetTerr = Terr;
					break;
				}
			}
		}
	}
	else
	{
		const AIFStructure* DummyKeep = nullptr;
		FindTeamHomeTerritory(World, BuilderTeamId, TargetTerr, DummyKeep);
	}

	if (!IsValid(TargetTerr))
	{
		return 0;
	}

	const FVector AnchorLoc = TargetTerr->GetActorLocation();
	const FVector ForwardDir = ComputeTerritoryForwardDir(TargetTerr);
	const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
	const float BaseYaw = ForwardDir.Rotation().Yaw;
	int32 BuiltCount = 0;

	for (const FIFFortressTemplatePiece& Piece : Template->Pieces)
	{
		const TSoftObjectPtr<UIFStructureDataAsset>* const Ref = Catalog->Structures.Find(Piece.StructureType);
		UIFStructureDataAsset* const StructData = Ref ? Ref->LoadSynchronous() : nullptr;
		if (!IsValid(StructData))
		{
			continue;
		}
		const FVector Candidate = AnchorLoc + ForwardDir * Piece.RelativeLocationCm.X + RightDir * Piece.RelativeLocationCm.Y;
		if (IsFortificationSlotOccupied(World, BuilderTeamId, Candidate) || IsInsideKeepOrBarracksKeepOut(World, BuilderTeamId, Candidate, false, true))
		{
			continue;
		}
		EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
		if (AIFStructure* const Built = TryPlaceSnappedCandidate(
			World, BuilderTeamId, StructData, Candidate, FRotator::NormalizeAxis(BaseYaw + Piece.RelativeYawDegrees), true, false, InvalidReason))
		{
			if (AIFGateDoor* const Gate = Cast<AIFGateDoor>(Built))
			{
				Gate->SetGateOpen(false);
			}
			++BuiltCount;
		}
	}
	return BuiltCount;
}

AIFStructure* FIFCommanderBaseBuilder::TryRepairDamagedStructure(
	UWorld* World,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config)
{
	if (!IsValid(World) || Snapshot.FriendlyKeepCount <= 0)
	{
		return nullptr;
	}

	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(Economy))
	{
		return nullptr;
	}

	auto GetRepairPriority = [](EIFStructureType Type) -> int32
	{
		switch (Type)
		{
		case EIFStructureType::Keep:        return 4;
		case EIFStructureType::Barracks:    return 3;
		case EIFStructureType::GuardTower:  return 2;
		case EIFStructureType::Gate:
		case EIFStructureType::WallSegment:
		case EIFStructureType::WallCorner:  return 1;
		default:                            return 0;
		}
	};

	AIFStructure* BestTarget = nullptr;
	int32 BestPriority = 0;
	float BestLowestHpPct = 1.f;

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return nullptr;
	}
	TArray<AIFStructure*> BuilderStructures;
	Registry->GetStructuresForTeam(Snapshot.TeamId, BuilderStructures);
	for (AIFStructure* const Struct : BuilderStructures)
	{
		if (!IsValid(Struct)
			|| !Struct->IsStructureAlive()
			|| Struct->IsUnderConstruction()
			|| Struct->GetGenericTeamId() != Snapshot.TeamId
			|| Struct->IsRepairing())
		{
			continue;
		}

		const int32 Priority = GetRepairPriority(Struct->GetStructureType());
		if (Priority <= 0)
		{
			continue;
		}

		const UIFHealthComponent* const HP = Struct->GetHealthComponent();
		if (!IsValid(HP))
		{
			continue;
		}
		const float HpPct = HP->GetHealthPercent();
		if (HpPct >= 0.95f)
		{
			continue;
		}

		const FIFResourceBundle RepairCost = Struct->ComputeRepairCost();
		const FIFResourceBundle Balances = Economy->GetTeamBalances(Snapshot.TeamId.GetId());
		const int32 ReserveS = Struct->IsKeep() ? 0 : (Config.SuppliesReserve / 2);
		const int32 ReserveP = Struct->IsKeep() ? 0 : (Config.PowerReserve / 2);
		if ((Balances.Supplies - RepairCost.Supplies) < ReserveS
			|| (Balances.Power - RepairCost.Power) < ReserveP)
		{
			continue;
		}

		if (!Struct->CanStartRepair())
		{
			continue;
		}

		if (Priority > BestPriority || (Priority == BestPriority && HpPct < BestLowestHpPct))
		{
			BestTarget = Struct;
			BestPriority = Priority;
			BestLowestHpPct = HpPct;
		}
	}

	if (!IsValid(BestTarget))
	{
		return nullptr;
	}

	const FIFResourceBundle Cost = BestTarget->ComputeRepairCost();
	const float PreHpPct = BestTarget->GetHealthComponent() ? BestTarget->GetHealthComponent()->GetHealthPercent() : 1.f;
	if (!BestTarget->StartRepair())
	{
		return nullptr;
	}

	UE_LOG(LogIFCommander, Log,
		TEXT("[%.1fs] Action: Repairing %s (HP %.0f%% | Cost: %dS/%dP)"),
		Snapshot.WorldTimeSeconds,
		StructureTypeToLabel(BestTarget->GetStructureType()),
		PreHpPct * 100.f,
		Cost.Supplies,
		Cost.Power);
	return BestTarget;
}
