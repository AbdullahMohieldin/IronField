#include "Castle/IFStructurePlacementService.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFUnitAIController.h"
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
#include "NavigationSystem.h"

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
	AIFStructure::ComputeWorldCollisionBoxes(StructureData, Location, YawDegrees, CandidateBoxes);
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

	float FootprintRadius = 0.f;
	for (const FIFWorldCollisionBox& Box : CandidateBoxes)
	{
		const float CornerRadius = FVector2D(Box.WorldCenter.X - Location.X, Box.WorldCenter.Y - Location.Y).Size()
			+ FVector2D(Box.HalfExtent.X, Box.HalfExtent.Y).Size();
		FootprintRadius = FMath::Max(FootprintRadius, CornerRadius);
	}
	const float MaxSearchRadius = FMath::Min(1800.f, FootprintRadius + 700.f);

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

		const float BaseAngle = FMath::Atan2(PawnLocation.Y - Location.Y, PawnLocation.X - Location.X);
		bool bFound = false;
		FVector DestinationFeet = Feet;
		for (float RingRadius = 100.f; RingRadius <= MaxSearchRadius && !bFound; RingRadius += 60.f)
		{
			for (int32 Step = 0; Step < 24 && !bFound; ++Step)
			{
				const float Angle = BaseAngle + FMath::DegreesToRadians(static_cast<float>(Step) * 15.f);
				const FVector Candidate(
					Feet.X + FMath::Cos(Angle) * RingRadius,
					Feet.Y + FMath::Sin(Angle) * RingRadius,
					Feet.Z);
				FNavLocation Projected;
				if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(200.f, 200.f, 350.f)))
				{
					continue;
				}
				if (IsPointInExpandedBoxes(Projected.Location, CandidateBoxes, Radius + 28.f))
				{
					continue;
				}

				const FVector Center = Projected.Location + FVector(0.f, 0.f, HalfHeight + 2.f);
				FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFPlacementNudgeClearance), false);
				QueryParams.AddIgnoredActor(Pawn);
				bool bClear = true;
				if (IsValid(Capsule))
				{
					TArray<FOverlapResult> Overlaps;
					if (World->OverlapMultiByObjectType(
						Overlaps,
						Center,
						FQuat::Identity,
						FCollisionObjectQueryParams(ECC_Pawn),
						Capsule->GetCollisionShape(),
						QueryParams))
					{
						for (const FOverlapResult& Overlap : Overlaps)
						{
							const AActor* const HitActor = Overlap.GetActor();
							if (IsValid(HitActor) && HitActor != Pawn)
							{
								bClear = false;
								break;
							}
						}
					}
				}
				if (!bClear)
				{
					continue;
				}

				DestinationFeet = Projected.Location;
				bFound = true;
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
			if (AIFUnitAIController* const UnitAI = UnitChar->GetUnitController(); IsValid(UnitAI))
			{
				UnitAI->ExecuteMoveOrder(Request.DestinationFeet, Request.Yaw);
			}
		}
	}
}

AIFStructure* FIFStructurePlacementService::TryPlaceStructureForTeam(
	UWorld* World,
	FGenericTeamId TeamId,
	UIFStructureDataAsset* StructureData,
	const FVector& Location,
	float YawDegrees,
	EIFPlacementInvalidReason& OutInvalidReason,
	AIFStructure* HostStructure,
	const FIFSnapResult* PreSolvedSnap,
	const AActor* GroundActor,
	const FVector& GroundNormal,
	const AIFPlacementGhost* PlacementGhost,
	AActor* PlayerPawn,
	bool bRequireHeroInTerritory,
	float MaxPlacementSlopeDegrees)
{
	OutInvalidReason = EIFPlacementInvalidReason::None;
	if (!IsValid(World) || !IsValid(StructureData))
	{
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		return nullptr;
	}

	FIFSnapResult LocalSnap;
	const FIFSnapResult* CandidateSnap = PreSolvedSnap;
	if (CandidateSnap == nullptr)
	{
		LocalSnap.bSnapped = IsValid(HostStructure);
		LocalSnap.Location = Location;
		LocalSnap.YawDegrees = YawDegrees;
		LocalSnap.HostStructure = HostStructure;
		CandidateSnap = &LocalSnap;
	}

	const AActor* ResolvedGroundActor = GroundActor;
	const UPrimitiveComponent* ResolvedGroundComponent = nullptr;
	FVector ResolvedGroundNormal = GroundNormal;
	if (!IsValid(ResolvedGroundActor) && !CandidateSnap->bSnapped)
	{
		FCollisionObjectQueryParams GroundParams;
		GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFSharedPlaceGroundCheck), false);
		if (IsValid(PlacementGhost))
		{
			QueryParams.AddIgnoredActor(PlacementGhost);
		}

		TArray<FHitResult> GroundHits;
		const FVector TraceStart(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z + 250.f);
		const FVector TraceEnd(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z - 400.f);
		if (World->LineTraceMultiByObjectType(GroundHits, TraceStart, TraceEnd, GroundParams, QueryParams))
		{
			for (const FHitResult& GroundHit : GroundHits)
			{
				const AActor* const HitActor = GroundHit.GetActor();
				const UPrimitiveComponent* const HitComp = GroundHit.GetComponent();
				if (GroundHit.bBlockingHit
					&& (!IsValid(HitActor) || !HitActor->IsA<AIFStructure>())
					&& (!IsValid(HitComp) || !HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
				{
					ResolvedGroundActor = GroundHit.GetActor();
					ResolvedGroundComponent = HitComp;
					ResolvedGroundNormal = GroundHit.ImpactNormal;
					break;
				}
			}
		}
	}

	FIFSnapSolverScratch Scratch;
	FIFBuildingSnapSolver::GatherAliveStructures(
		World,
		TeamId,
		nullptr,
		Scratch.AllAliveStructures,
		Scratch.FriendlyStructures);

	FIFPlacementValidationContext ValidationCtx;
	ValidationCtx.World = World;
	ValidationCtx.Data = StructureData;
	ValidationCtx.Candidate = CandidateSnap;
	ValidationCtx.PlayerPawn = PlayerPawn;
	ValidationCtx.GroundActor = ResolvedGroundActor;
	ValidationCtx.GroundComponent = ResolvedGroundComponent;
	ValidationCtx.GroundNormal = ResolvedGroundNormal;
	ValidationCtx.MaxPlacementSlopeDegrees = MaxPlacementSlopeDegrees;
	ValidationCtx.BuilderTeamId = TeamId;
	ValidationCtx.bRequireHeroInTerritory = bRequireHeroInTerritory;
	ValidationCtx.RelocatingStructure = nullptr;
	ValidationCtx.PlacementGhost = PlacementGhost;

	AIFTerritory* ValidTerritory = nullptr;
	if (!FIFBuildingSnapSolver::ValidatePlacement(
		ValidationCtx,
		Scratch.AllAliveStructures,
		Scratch,
		ValidTerritory,
		OutInvalidReason)
		|| !IsValid(ValidTerritory))
	{
		return nullptr;
	}

	UIFEconomySubsystem* const EconomySubsystem = World->GetSubsystem<UIFEconomySubsystem>();
	FIFResourceBundle StructureCost;
	if (IsValid(EconomySubsystem))
	{
		StructureCost = EconomySubsystem->ResolveStructureCost(StructureData->StructureType, StructureData);
	}

	AIFStructure* SwappedWall = nullptr;
	FIFResourceBundle NetCost = StructureCost;
	if (CandidateSnap->bWallToGateSwap && StructureData->StructureType == EIFStructureType::Gate)
	{
		const AIFStructure* const SwappedWallConst = CandidateSnap->SwappedWallStructure.Get();
		if (IsValid(SwappedWallConst) && SwappedWallConst->IsStructureAlive()
			&& SwappedWallConst->GetStructureType() == EIFStructureType::WallSegment
			&& SwappedWallConst->GetGenericTeamId() == TeamId)
		{
			if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
			{
				TArray<AIFStructure*> AllStructures;
				Registry->GetAllStructures(AllStructures);
				for (AIFStructure* const Struct : AllStructures)
				{
					if (Struct == SwappedWallConst)
					{
						SwappedWall = Struct;
						break;
					}
				}
			}
			if (IsValid(SwappedWall))
			{
				FIFResourceBundle WallCost;
				if (IsValid(EconomySubsystem))
				{
					WallCost = EconomySubsystem->ResolveStructureCost(SwappedWall->GetStructureType(), SwappedWall->GetStructureData());
				}
				NetCost.Supplies = FMath::Max(0, StructureCost.Supplies - WallCost.Supplies);
				NetCost.Power = FMath::Max(0, StructureCost.Power - WallCost.Power);
			}
		}
	}

	if (IsValid(EconomySubsystem) && !EconomySubsystem->CanAffordBundle(TeamId.GetId(), NetCost))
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
		if (!EconomySubsystem->SpendBundle(TeamId.GetId(), NetCost))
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
			EconomySubsystem->AddBundle(TeamId.GetId(), NetCost);
		}
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		return nullptr;
	}

	// InitializeStructure and SetHostStructure/SetSupportWall must run before FinishSpawning because AIFStructure::BeginPlay reads data, team, and territory.
	NewStructure->InitializeStructure(StructureData, TeamId, ValidTerritory, true);
	AIFStructure* ResolvedHost = IsValid(HostStructure) ? HostStructure : nullptr;
	if (!IsValid(ResolvedHost) && CandidateSnap->HostStructure.IsValid())
	{
		const AIFStructure* const SnapHostConst = CandidateSnap->HostStructure.Get();
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			TArray<AIFStructure*> AllStructures;
			Registry->GetAllStructures(AllStructures);
			for (AIFStructure* const Struct : AllStructures)
			{
				if (Struct == SnapHostConst)
				{
					ResolvedHost = Struct;
					break;
				}
			}
		}
	}
	if (IsValid(ResolvedHost) && !IsValid(SwappedWall))
	{
		if (StructureData->StructureType == EIFStructureType::WallStairs)
		{
			NewStructure->SetSupportWall(ResolvedHost);
		}
		else if (IsValid(HostStructure))
		{
			NewStructure->SetHostStructure(HostStructure);
		}
	}
	NudgeFriendlyPawnsOutOfFootprint(World, TeamId, StructureData, CandidateSnap->Location, CandidateSnap->YawDegrees, PlayerPawn);
	NewStructure->FinishSpawning(SpawnTransform);

	if (IsValid(SwappedWall) && SwappedWall->IsStructureAlive())
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			TArray<AIFStructure*> AllStructures;
			Registry->GetAllStructures(AllStructures);
			for (AIFStructure* const Struct : AllStructures)
			{
				if (IsValid(Struct) && Struct != NewStructure)
				{
					if (Struct->GetSupportWall() == SwappedWall)
					{
						Struct->SetSupportWall(nullptr);
					}
					else if (Struct->GetHostStructure() == SwappedWall)
					{
						Struct->SetHostStructure(nullptr);
					}
				}
			}
		}
		SwappedWall->CollapseStructure(nullptr);
	}
	return NewStructure;
}
