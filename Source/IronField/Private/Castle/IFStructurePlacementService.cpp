#include "Castle/IFStructurePlacementService.h"

#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFPlacementGhost.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"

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
	const AActor* PlayerPawn,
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

		FHitResult GroundHit;
		const FVector TraceStart(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z + 250.f);
		const FVector TraceEnd(CandidateSnap->Location.X, CandidateSnap->Location.Y, CandidateSnap->Location.Z - 400.f);
		if (World->LineTraceSingleByObjectType(GroundHit, TraceStart, TraceEnd, GroundParams, QueryParams))
		{
			ResolvedGroundActor = GroundHit.GetActor();
			ResolvedGroundNormal = GroundHit.ImpactNormal;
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
		if (!EconomySubsystem->CanAffordBundle(TeamId.GetId(), StructureCost))
		{
			OutInvalidReason = EIFPlacementInvalidReason::InsufficientResources;
			return nullptr;
		}
	}

	UClass* StructureClass = StructureData->StructureClass.Get();
	if (!IsValid(StructureClass) && !StructureData->StructureClass.IsNull())
	{
		StructureClass = StructureData->StructureClass.LoadSynchronous();
	}
	if (!IsValid(StructureClass))
	{
		StructureClass = AIFStructure::StaticClass();
	}

	if (IsValid(EconomySubsystem) && !StructureCost.IsZero())
	{
		if (!EconomySubsystem->SpendBundle(TeamId.GetId(), StructureCost))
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
		if (IsValid(EconomySubsystem) && !StructureCost.IsZero())
		{
			EconomySubsystem->AddBundle(TeamId.GetId(), StructureCost);
		}
		OutInvalidReason = EIFPlacementInvalidReason::InvalidLocation;
		return nullptr;
	}

	// InitializeStructure and SetHostStructure must run before FinishSpawning because AIFStructure::BeginPlay reads data, team, and territory.
	NewStructure->InitializeStructure(StructureData, TeamId, ValidTerritory, true);
	if (IsValid(HostStructure))
	{
		NewStructure->SetHostStructure(HostStructure);
	}
	NewStructure->FinishSpawning(SpawnTransform);
	return NewStructure;
}
