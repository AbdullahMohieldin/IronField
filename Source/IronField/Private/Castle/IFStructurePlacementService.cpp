#include "Castle/IFStructurePlacementService.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFNavAreas.h"
#include "AI/IFOrderTypes.h"
#include "AI/IFSquadCommandSubsystem.h"
#include "Castle/IFBuildingSnapInternal.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFPlacementGhost.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"

namespace
{
	bool IsPointInExpandedBoxes(const FVector& Point, const TArray<FIFWorldCollisionBox>& Boxes, float PadCm)
	{
		for (const FIFWorldCollisionBox& Box : Boxes)
		{
			if (Point.Z < Box.WorldMinZ - 100.f || Point.Z > Box.WorldMaxZ + 100.f)
			{
				continue;
			}
			const FVector2D Half(
				FMath::Max(4.f, Box.HalfExtent.X + PadCm),
				FMath::Max(4.f, Box.HalfExtent.Y + PadCm));
			if (IFBuildingSnapInternal::DoesOrientedBox2DOverlap(
				FVector2D(Point.X, Point.Y), FVector2D(4.f, 4.f), 0.f,
				FVector2D(Box.WorldCenter.X, Box.WorldCenter.Y), Half, Box.WorldRotation.Yaw))
			{
				return true;
			}
		}
		return false;
	}

	struct FNudgeRequest
	{
		AActor* Pawn = nullptr;
		FVector DestinationFeet = FVector::ZeroVector;
		float HalfHeight = 90.f;
		float Yaw = 0.f;
	};
}

void FIFStructurePlacementService::NudgeFriendlyPawnsOutOfFootprint(
	UWorld* World,
	FGenericTeamId TeamId,
	const UIFStructureDataAsset* StructureData,
	const FVector& Location,
	float YawDegrees,
	AActor* PlayerPawn)
{
	if (!IsValid(World) || !IsValid(StructureData) || TeamId == FGenericTeamId::NoTeam)
	{
		return;
	}

	TArray<FIFWorldCollisionBox> CandidateBoxes;
	IFStructureBounds::ComputeWorldCollisionBoxes(StructureData, Location, YawDegrees, CandidateBoxes);
	if (CandidateBoxes.IsEmpty())
	{
		return;
	}

	TArray<AActor*> Pawns;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		TArray<AIFBaseCharacter*> TeamCharacters;
		Registry->GetCharactersForTeam(TeamId, TeamCharacters);
		for (AIFBaseCharacter* const Character : TeamCharacters)
		{
			if (IsValid(Character) && Character->IsAlive())
			{
				Pawns.AddUnique(Character);
			}
		}
	}
	if (IsValid(PlayerPawn))
	{
		const FGenericTeamId PawnTeam = IFTeamUtils::GetActorTeamId(PlayerPawn);
		const bool bIsFriendlyHero = (PawnTeam == TeamId) || (PawnTeam == FGenericTeamId::NoTeam);
		const AIFBaseCharacter* const HeroCharacter = Cast<AIFBaseCharacter>(PlayerPawn);
		if (bIsFriendlyHero && (!IsValid(HeroCharacter) || HeroCharacter->IsAlive()))
		{
			Pawns.AddUnique(PlayerPawn);
		}
	}
	if (Pawns.IsEmpty())
	{
		return;
	}

	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!IsValid(NavSys))
	{
		return;
	}
	const ANavigationData* const NavData = NavSys->GetDefaultNavDataInstance();
	const FSharedConstNavQueryFilter GroundFilter = IsValid(NavData)
		? UNavigationQueryFilter::GetQueryFilter<UIFNavFilter_GroundOnly>(*NavData)
		: nullptr;

	TArray<AIFStructure*> AllStructures;
	if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
	{
		Registry->GetAllStructures(AllStructures);
	}
	TArray<FIFWorldCollisionBox> ExistingBoxes;

	float FootprintRadius = 0.f;
	for (const FIFWorldCollisionBox& Box : CandidateBoxes)
	{
		const float CornerRadius = FVector2D(Box.WorldCenter.X - Location.X, Box.WorldCenter.Y - Location.Y).Size()
			+ FVector2D(Box.HalfExtent.X, Box.HalfExtent.Y).Size();
		FootprintRadius = FMath::Max(FootprintRadius, CornerRadius);
	}

	// Clean directional exit fan (8 directions x 3 distances outside footprint + capsule clearance).
	constexpr int32 NumDirections = 8;
	constexpr float DistanceOffsetsCm[3] = { 0.f, 120.f, 260.f };
	constexpr float AngleOffsetsDeg[NumDirections] = { 0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f };

	FCollisionObjectQueryParams ClearanceObjects;
	ClearanceObjects.AddObjectTypesToQuery(ECC_Pawn);
	ClearanceObjects.AddObjectTypesToQuery(ECC_WorldStatic);
	ClearanceObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
	ClearanceObjects.AddObjectTypesToQuery(IFCollision::Damageable);

	TArray<FNudgeRequest> Requests;
	for (AActor* const Pawn : Pawns)
	{
		const UCapsuleComponent* const Capsule = Pawn->FindComponentByClass<UCapsuleComponent>();
		const float Radius = IsValid(Capsule) ? Capsule->GetScaledCapsuleRadius() : 40.f;
		const float HalfHeight = IsValid(Capsule) ? Capsule->GetScaledCapsuleHalfHeight() : 90.f;
		const FVector PawnLocation = Pawn->GetActorLocation();
		const FVector Feet(PawnLocation.X, PawnLocation.Y, PawnLocation.Z - HalfHeight);
		if (!IsPointInExpandedBoxes(PawnLocation, CandidateBoxes, Radius + 24.f))
		{
			continue;
		}

		const FVector2D OutDir2D(PawnLocation.X - Location.X, PawnLocation.Y - Location.Y);
		const float BaseAngle = OutDir2D.IsNearlyZero() ? 0.f : FMath::Atan2(OutDir2D.Y, OutDir2D.X);
		const float BaseExitDist = FootprintRadius + Radius + 28.f;
		const FCollisionShape ClearanceShape = FCollisionShape::MakeCapsule(Radius, FMath::Max(10.f, HalfHeight - 6.f));

		bool bFound = false;
		FVector DestinationFeet = Feet;
		for (float DistOffset : DistanceOffsetsCm)
		{
			const float ExitDist = BaseExitDist + DistOffset;
			for (float AngleOffsetDeg : AngleOffsetsDeg)
			{
				const float Angle = BaseAngle + FMath::DegreesToRadians(AngleOffsetDeg);
				const FVector Candidate(
					Location.X + FMath::Cos(Angle) * ExitDist,
					Location.Y + FMath::Sin(Angle) * ExitDist,
					Feet.Z);
				FNavLocation Projected;
				const bool bProjected = IsValid(NavData)
					? NavData->ProjectPoint(Candidate, Projected, FVector(160.f, 160.f, 160.f), GroundFilter)
					: NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(160.f, 160.f, 160.f));
				if (!bProjected || FMath::Abs(Projected.Location.Z - Feet.Z) > 130.f)
				{
					continue;
				}
				if (IsPointInExpandedBoxes(Projected.Location, CandidateBoxes, Radius + 28.f))
				{
					continue;
				}

				bool bInsideExisting = false;
				for (const AIFStructure* const Existing : AllStructures)
				{
					if (!IsValid(Existing) || !Existing->IsStructureAlive())
					{
						continue;
					}
					if (FVector::DistSquared2D(Projected.Location, Existing->GetActorLocation()) > FMath::Square(1200.f))
					{
						continue;
					}
					ExistingBoxes.Reset();
					Existing->GetWorldCollisionBoxes(ExistingBoxes);
					if (IsPointInExpandedBoxes(Projected.Location, ExistingBoxes, Radius + 20.f))
					{
						bInsideExisting = true;
						break;
					}
				}
				if (bInsideExisting)
				{
					continue;
				}

				const FVector Center = Projected.Location + FVector(0.f, 0.f, HalfHeight + 6.f);
				FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFPlacementNudgeClearance), false);
				QueryParams.AddIgnoredActor(Pawn);
				const bool bClear = !World->OverlapAnyTestByObjectType(
					Center,
					FQuat::Identity,
					ClearanceObjects,
					ClearanceShape,
					QueryParams);
				if (!bClear)
				{
					continue;
				}

				DestinationFeet = Projected.Location;
				bFound = true;
				break;
			}
			if (bFound)
			{
				break;
			}
		}

		if (bFound)
		{
			FNudgeRequest Request;
			Request.Pawn = Pawn;
			Request.DestinationFeet = DestinationFeet;
			Request.HalfHeight = HalfHeight;
			Request.Yaw = Pawn->GetActorRotation().Yaw;
			Requests.Add(Request);
		}
	}

	for (const FNudgeRequest& Request : Requests)
	{
		AActor* const Pawn = Request.Pawn;
		if (!IsValid(Pawn))
		{
			continue;
		}
		if (ACharacter* const Character = Cast<ACharacter>(Pawn))
		{
			if (UCharacterMovementComponent* const Movement = Character->GetCharacterMovement(); IsValid(Movement))
			{
				Movement->StopMovementImmediately();
				Movement->Velocity = FVector::ZeroVector;
			}
		}
		const FVector Destination = Request.DestinationFeet + FVector(0.f, 0.f, Request.HalfHeight + 2.f);
		Pawn->SetActorLocationAndRotation(
			Destination,
			FRotator(0.f, Request.Yaw, 0.f),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);

		if (AIFUnitCharacter* const UnitChar = Cast<AIFUnitCharacter>(Pawn))
		{
			if (UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>(); IsValid(SquadCmd))
			{
				FIFTacticalOrder NudgeOrder;
				NudgeOrder.Source = EIFTacticalOrderSource::SystemAuto;
				NudgeOrder.Type = EIFOrderType::MoveTo;
				NudgeOrder.TargetLocation = Request.DestinationFeet;
				NudgeOrder.FacingYaw = Request.Yaw;
				AActor* Recipient[1] = { UnitChar };
				SquadCmd->DispatchOrder(TeamId, Recipient, NudgeOrder);
			}
		}
	}
}

AIFStructure* FIFStructurePlacementService::TryPlaceStructureForTeam(
	const FIFStructurePlacementRequest& Request,
	EIFPlacementInvalidReason& OutInvalidReason)
{
	OutInvalidReason = EIFPlacementInvalidReason::None;
	UWorld* const World = Request.World;
	UIFStructureDataAsset* const StructureData = Request.StructureData;
	if (!IsValid(World) || !IsValid(StructureData))
	{
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		return nullptr;
	}

	FIFSnapResult LocalSnap;
	const FIFSnapResult* CandidateSnap = Request.PreSolvedSnap;
	if (CandidateSnap == nullptr)
	{
		LocalSnap.bSnapped = IsValid(Request.HostStructure);
		LocalSnap.Location = Request.Location;
		LocalSnap.YawDegrees = Request.YawDegrees;
		LocalSnap.HostStructure = Request.HostStructure;
		CandidateSnap = &LocalSnap;
	}

	AIFTerritory* ValidTerritory = Request.PreValidatedTerritory;
	if (!Request.bSkipValidation)
	{
		const AActor* ResolvedGroundActor = Request.GroundActor;
		const UPrimitiveComponent* ResolvedGroundComponent = Request.GroundComponent;
		FVector ResolvedGroundNormal = Request.GroundNormal;
		if (!IsValid(ResolvedGroundActor) && !CandidateSnap->bSnapped)
		{
			FHitResult GroundHit;
			if (IFBuildingSnapInternal::TraceBuildGround(
				World,
				FVector(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z + 250.f),
				FVector(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z - 400.f),
				FName(TEXT("IFSharedPlaceGroundCheck")),
				Request.PlacementGhost,
				nullptr,
				GroundHit))
			{
				ResolvedGroundActor = GroundHit.GetActor();
				ResolvedGroundComponent = GroundHit.GetComponent();
				ResolvedGroundNormal = GroundHit.ImpactNormal;
			}
		}

		FIFSnapSolverScratch Scratch;
		FIFBuildingSnapSolver::GatherAliveStructures(
			World,
			Request.TeamId,
			nullptr,
			Scratch);

		FIFPlacementValidationContext ValidationCtx;
		ValidationCtx.World = World;
		ValidationCtx.Data = StructureData;
		ValidationCtx.Candidate = CandidateSnap;
		ValidationCtx.PlayerPawn = Request.PlayerPawn;
		ValidationCtx.GroundActor = ResolvedGroundActor;
		ValidationCtx.GroundComponent = ResolvedGroundComponent;
		ValidationCtx.GroundNormal = ResolvedGroundNormal;
		ValidationCtx.MaxPlacementSlopeDegrees = Request.MaxPlacementSlopeDegrees;
		ValidationCtx.BuilderTeamId = Request.TeamId;
		ValidationCtx.RelocatingStructure = nullptr;
		ValidationCtx.PlacementGhost = Request.PlacementGhost;

		if (!FIFBuildingSnapSolver::ValidatePlacement(
			ValidationCtx,
			Scratch.AllAliveStructures,
			Scratch,
			ValidTerritory,
			OutInvalidReason))
		{
			return nullptr;
		}
	}

	UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>();
	FIFResourceBundle StructureCost;
	if (IsValid(EconomySubsystem))
	{
		StructureCost = EconomySubsystem->ResolveStructureCost(StructureData->StructureType, StructureData);
	}

	AIFStructure* SwappedWall = nullptr;
	const FIFResourceBundle NetCost = IFBuildingSnapInternal::ComputeWallToGateSwapNetCost(
		EconomySubsystem,
		StructureData,
		*CandidateSnap,
		Request.TeamId,
		StructureCost,
		&SwappedWall);

	if (IsValid(EconomySubsystem) && !EconomySubsystem->CanAffordBundle(Request.TeamId.GetId(), NetCost))
	{
		OutInvalidReason = EIFPlacementInvalidReason::InsufficientResources;
		return nullptr;
	}

	UClass* StructureClass = StructureData->StructureClassHard;
	if (!IsValid(StructureClass))
	{
		StructureClass = AIFStructure::StaticClass();
	}

	if (IsValid(EconomySubsystem) && !NetCost.IsZero())
	{
		if (!EconomySubsystem->SpendBundle(Request.TeamId.GetId(), NetCost))
		{
			OutInvalidReason = EIFPlacementInvalidReason::InsufficientResources;
			return nullptr;
		}
	}

	const FTransform SpawnTransform(FRotator(0.f, CandidateSnap->YawDegrees, 0.f), CandidateSnap->Location);
	AIFStructure* const NewStructure = World->SpawnActorDeferred<AIFStructure>(
		StructureClass,
		SpawnTransform,
		ValidTerritory,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!IsValid(NewStructure))
	{
		if (IsValid(EconomySubsystem) && !NetCost.IsZero())
		{
			EconomySubsystem->AddBundle(Request.TeamId.GetId(), NetCost);
		}
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		return nullptr;
	}

	// InitializeStructure and SetHostStructure must run before FinishSpawning because AIFStructure::BeginPlay reads data, team, and territory.
	NewStructure->InitializeStructure(StructureData, Request.TeamId, ValidTerritory, true);
	AIFStructure* const ResolvedHost = IsValid(Request.HostStructure)
		? Request.HostStructure
		: CandidateSnap->HostStructure.Get();
	if (IsValid(ResolvedHost) && !IsValid(SwappedWall))
	{
		if (StructureData->StructureType == EIFStructureType::WallStairs || IsValid(Request.HostStructure))
		{
			NewStructure->SetHostStructure(ResolvedHost);
		}
	}
	NudgeFriendlyPawnsOutOfFootprint(World, Request.TeamId, StructureData, CandidateSnap->Location, CandidateSnap->YawDegrees, Request.PlayerPawn);
	NewStructure->FinishSpawning(SpawnTransform);

	if (IsValid(SwappedWall) && SwappedWall->IsStructureAlive())
	{
		SwappedWall->ClearAttachedDependents();
		SwappedWall->CollapseStructure(nullptr);
	}
	return NewStructure;
}
