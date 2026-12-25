#include "AI/IFUnitCrowdSubsystem.h"

#include "AI/IFUnitAIController.h"
#include "Castle/IFGateDoor.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "CollisionShape.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "NavMesh/NavMeshPath.h"
#include "NavMesh/RecastNavMesh.h"
#include "Navigation/CrowdManager.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"

namespace
{
	bool ProjectStandingPosition(const AIFUnitCharacter& Unit, const FVector& Desired, const FVector& Extent, FVector& OutPosition)
	{
		const UWorld* World = Unit.GetWorld();
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		FNavLocation Projected;
		if (!IsValid(Nav) || !Nav->ProjectPointToNavigation(Desired, Projected, Extent))
		{
			return false;
		}
		const UCapsuleComponent* Capsule = Unit.GetCapsuleComponent();
		const FVector Center = Projected.Location + FVector(0.0, 0.0, Capsule->GetScaledCapsuleHalfHeight() + 8.f);
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(IFUnitStandingPosition), false, &Unit);
		if (World->OverlapBlockingTestByChannel(Center, FQuat::Identity, Capsule->GetCollisionObjectType(),
			Capsule->GetCollisionShape(), Params))
		{
			return false;
		}
		OutPosition = Projected.Location;
		return true;
	}
}

bool UIFUnitCrowdSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && IsValid(World) && World->IsGameWorld();
}

void UIFUnitCrowdSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&InWorld))
	{
		Nav->OnNavigationGenerationFinishedDelegate.AddUniqueDynamic(this, &UIFUnitCrowdSubsystem::OnNavigationGenerated);
	}
}

void UIFUnitCrowdSubsystem::Deinitialize()
{
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		Nav->OnNavigationGenerationFinishedDelegate.RemoveDynamic(this, &UIFUnitCrowdSubsystem::OnNavigationGenerated);
	}
	if (UCrowdManager* Manager = UCrowdManager::GetCurrent(GetWorld()))
	{
		for (const TWeakObjectPtr<AIFBaseCharacter>& Entry : RegisteredHeroes)
		{
			if (AIFBaseCharacter* Hero = Entry.Get())
			{
				Manager->UnregisterAgent(Hero);
			}
		}
	}
	RegisteredHeroes.Reset();
	Gates.Reset();
	MeleePositions.Reset();
	CorpseExpiryTimes.Reset();
	PathResults.Reset();
	Super::Deinitialize();
}

void UIFUnitCrowdSubsystem::OnNavigationGenerated(ANavigationData*)
{
	++NavigationRevision;
}

TStatId UIFUnitCrowdSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UIFUnitCrowdSubsystem, STATGROUP_Tickables);
}

void UIFUnitCrowdSubsystem::RegisterCharacter(AIFBaseCharacter* Character)
{
	if (IsValid(Character) && Character->IsCommanderHero() && Character->IsAlive() && !RegisteredHeroes.Contains(Character))
	{
		if (UCrowdManager* Manager = UCrowdManager::GetCurrent(GetWorld()))
		{
			Manager->RegisterAgent(Character);
			RegisteredHeroes.Add(Character);
		}
	}
}

void UIFUnitCrowdSubsystem::UnregisterCharacter(AIFBaseCharacter* Character)
{
	if (Character && RegisteredHeroes.Remove(Character) > 0)
	{
		if (UCrowdManager* Manager = UCrowdManager::GetCurrent(GetWorld()))
		{
			Manager->UnregisterAgent(Character);
		}
	}
}

void UIFUnitCrowdSubsystem::QueueCorpseCleanup(AIFUnitCharacter* Unit, float LifetimeSeconds)
{
	CorpseExpiryTimes.Add(Unit, GetWorld()->GetRealTimeSeconds() + LifetimeSeconds);
}

void UIFUnitCrowdSubsystem::QueuePathResult(
	AIFUnitAIController* Controller, uint32 QueryId, ENavigationQueryResult::Type Result, FNavPathSharedPtr Path)
{
	PathResults.Add({Controller, QueryId, Result, MoveTemp(Path)});
}

void UIFUnitCrowdSubsystem::Tick(float DeltaTime)
{
	// Unreal can deliver an army's async results in one frame. Limit corridor setup and gate work
	// per frame while preserving submission order within the batch.
	constexpr int32 MaxPathStartsPerFrame = 24;
	const int32 PathsToStart = FMath::Min(PathResults.Num(), MaxPathStartsPerFrame);
	for (int32 Index = 0; Index < PathsToStart; ++Index)
	{
		FPathResult PathResult = MoveTemp(PathResults[Index]);
		if (AIFUnitAIController* Controller = PathResult.Controller.Get())
		{
			Controller->ApplyPathResult(PathResult.QueryId, PathResult.Result, MoveTemp(PathResult.Path));
		}
	}
	PathResults.RemoveAt(0, PathsToStart, EAllowShrinking::No);

	const double Now = GetWorld()->GetRealTimeSeconds();
	TArray<TWeakObjectPtr<AIFUnitCharacter>, TInlineAllocator<8>> Expired;
	for (auto Entry = CorpseExpiryTimes.CreateIterator(); Entry; ++Entry)
	{
		if (!Entry.Key().IsValid() || Now >= Entry.Value())
		{
			Expired.Add(Entry.Key());
			Entry.RemoveCurrent();
		}
	}
	for (const TWeakObjectPtr<AIFUnitCharacter>& Corpse : Expired)
	{
		if (AIFUnitCharacter* Unit = Corpse.Get())
		{
			Unit->Destroy();
		}
	}
}

void UIFUnitCrowdSubsystem::RegisterGate(AIFGateDoor* Gate)
{
	Gates.FindOrAdd(Gate);
}

void UIFUnitCrowdSubsystem::UnregisterGate(AIFGateDoor* Gate)
{
	Gates.Remove(Gate);
}

void UIFUnitCrowdSubsystem::FindGateCrossings(const FNavigationPath& Path, TArray<FIFGateCrossing>& OutCrossings) const
{
	OutCrossings.Reset();
	const FNavMeshPath* MeshPath = Path.CastPath<FNavMeshPath>();
	const ARecastNavMesh* NavData = Cast<ARecastNavMesh>(Path.GetNavigationDataUsed());
	if (Gates.IsEmpty() || !MeshPath || !IsValid(NavData))
	{
		return;
	}
	TArray<FNavPathPoint> StraightPath;
	if (!NavData->FindStraightPath(Path.GetStartLocation(), Path.GetEndLocation(), MeshPath->PathCorridor, StraightPath))
	{
		return;
	}
	struct FOrderedCrossing
	{
		FIFGateCrossing Crossing;
		double PathOrder;
		uint32 GateId;
	};
	TArray<FOrderedCrossing, TInlineAllocator<4>> Crossings;
	for (const auto& Entry : Gates)
	{
		AIFGateDoor* Gate = Entry.Key.Get();
		const UBoxComponent* Doorway = IsValid(Gate) ? Gate->GetDoorwayBox() : nullptr;
		if (!IsValid(Doorway) || !Gate->IsGateOpen())
		{
			continue;
		}
		const FTransform& Transform = Doorway->GetComponentTransform();
		const FVector Extent = Doorway->GetUnscaledBoxExtent();
		for (int32 Index = 1; Index < StraightPath.Num(); ++Index)
		{
			const FVector From = Transform.InverseTransformPosition(StraightPath[Index - 1].Location);
			const FVector To = Transform.InverseTransformPosition(StraightPath[Index].Location);
			if ((From.Y < 0.0) == (To.Y < 0.0))
			{
				continue;
			}
			const double Alpha = From.Y / (From.Y - To.Y);
			const FVector Crossing = FMath::Lerp(From, To, Alpha);
			if (FMath::Abs(Crossing.X) < Extent.X && Crossing.Z >= -Extent.Z - 40.0 && Crossing.Z < Extent.Z)
			{
				Crossings.Add({{Gate, To.Y > From.Y ? 1 : -1}, Index + Alpha, Gate->GetUniqueID()});
				break;
			}
		}
	}
	Crossings.Sort([](const FOrderedCrossing& A, const FOrderedCrossing& B)
	{
		return A.PathOrder == B.PathOrder ? A.GateId < B.GateId : A.PathOrder < B.PathOrder;
	});
	for (const FOrderedCrossing& Entry : Crossings)
	{
		OutCrossings.Add(Entry.Crossing);
	}
}

bool UIFUnitCrowdSubsystem::RequestGatePassage(AIFGateDoor* Gate, AIFUnitCharacter* Unit, int32 Direction)
{
	FGateTraffic* Traffic = Gates.Find(Gate);
	if (!Traffic)
	{
		return true;
	}
	auto& Requests = Traffic->Requests;
	Requests.RemoveAll([](const FGateRequest& Request) { return !Request.Unit.IsValid(); });
	int32 Index = Requests.IndexOfByPredicate([Unit](const FGateRequest& Request) { return Request.Unit.Get() == Unit; });
	if (Index == INDEX_NONE)
	{
		Index = Requests.Add({Unit, Direction, false});
	}
	FGateRequest& Request = Requests[Index];
	if (Request.bAdmitted)
	{
		return true;
	}

	const FGateRequest* Active = Requests.FindByPredicate([](const FGateRequest& Entry) { return Entry.bAdmitted; });
	const int32 ActiveDirection = Active ? Active->Direction : Requests[0].Direction;
	// An opposing queue closes the current convoy. The oldest waiter gets the next turn.
	if (Direction != ActiveDirection || (Index > 0 && Requests.ContainsByPredicate([Direction](const FGateRequest& Entry)
	{
		return !Entry.bAdmitted && Entry.Direction != Direction;
	})))
	{
		return false;
	}
	Request.bAdmitted = true;
	return true;
}

void UIFUnitCrowdSubsystem::ReleaseGatePassage(AIFGateDoor* Gate, const AIFUnitCharacter* Unit)
{
	if (FGateTraffic* Traffic = Gates.Find(Gate))
	{
		Traffic->Requests.RemoveAll([Unit](const FGateRequest& Request) { return Request.Unit.Get() == Unit || !Request.Unit.IsValid(); });
	}
}

bool UIFUnitCrowdSubsystem::IsWaitingNearClosedGate(const FVector& Feet, const FVector& Destination) const
{
	for (const auto& Entry : Gates)
	{
		const AIFGateDoor* Gate = Entry.Key.Get();
		const UBoxComponent* Box = IsValid(Gate) && !Gate->IsGateOpen() ? Gate->GetDoorwayBox() : nullptr;
		if (!IsValid(Box) || FVector::DistSquared2D(Feet, Box->GetComponentLocation()) > FMath::Square(320.0))
		{
			continue;
		}
		const FVector From = Box->GetComponentTransform().InverseTransformPosition(Feet);
		const FVector To = Box->GetComponentTransform().InverseTransformPosition(Destination);
		if ((From.Y < 0.0) != (To.Y < 0.0) && From.Z < Box->GetUnscaledBoxExtent().Z)
		{
			const double Across = FMath::Lerp(From.X, To.X, From.Y / (From.Y - To.Y));
			if (FMath::Abs(Across) <= Box->GetUnscaledBoxExtent().X + 100.0)
			{
				return true;
			}
		}
	}
	return false;
}

bool UIFUnitCrowdSubsystem::FindYieldPosition(
	const AIFUnitCharacter& Unit, const FVector& TravelDirection, float Clearance, FVector& OutPosition) const
{
	const FVector Feet = Unit.GetCrowdAgentLocation();
	const FVector Right(-TravelDirection.Y, TravelDirection.X, 0.0);
	for (const FVector& Offset : {Right * Clearance, -Right * Clearance,
		(Right - TravelDirection * 0.5) * Clearance, (-Right - TravelDirection * 0.5) * Clearance})
	{
		FVector Hit;
		if (ProjectStandingPosition(Unit, Feet + Offset, FVector(20.0, 20.0, 55.0), OutPosition)
			&& !UNavigationSystemV1::NavigationRaycast(GetWorld(), Feet, OutPosition, Hit))
		{
			return true;
		}
	}
	return false;
}

bool UIFUnitCrowdSubsystem::FindGateWaitingPosition(
	const AIFUnitCharacter& Unit, const FIFGateCrossing& Crossing, FVector& OutPosition) const
{
	const AIFGateDoor* Gate = Crossing.Gate.Get();
	const UBoxComponent* Box = IsValid(Gate) ? Gate->GetDoorwayBox() : nullptr;
	if (!IsValid(Box))
	{
		return false;
	}
	const FVector Feet = Unit.GetCrowdAgentLocation();
	const FTransform& Transform = Box->GetComponentTransform();
	const FVector LocalFeet = Transform.InverseTransformPositionNoScale(Feet);
	const FVector Extent = Box->GetScaledBoxExtent();
	const double Radius = Unit.GetSimpleCollisionRadius();
	const double NearDepth = FMath::Max(FMath::Abs(LocalFeet.Y), Extent.Y + 2.0 * Radius + 35.0);
	const int32 PreferredSide = FMath::Abs(LocalFeet.X) > 10.0 ? (LocalFeet.X > 0.0 ? 1 : -1) : Crossing.Direction;
	for (int32 Row = 0; Row < 3; ++Row)
	{
		const double Depth = NearDepth + Row * (2.0 * Radius + 35.0);
		for (int32 Side : {PreferredSide, -PreferredSide})
		{
			const FVector Candidate = Transform.TransformPositionNoScale(
				FVector(Side * (Extent.X + Radius + 30.0), -Crossing.Direction * Depth, LocalFeet.Z));
			FVector Hit;
			if (ProjectStandingPosition(Unit, Candidate, FVector(28.0, 28.0, 75.0), OutPosition)
				&& !UNavigationSystemV1::NavigationRaycast(GetWorld(), Feet, OutPosition, Hit))
			{
				return true;
			}
		}
	}
	return false;
}

FVector UIFUnitCrowdSubsystem::ReserveMeleeApproach(AIFUnitCharacter& Unit, AActor& Target)
{
	auto& Positions = MeleePositions.FindOrAdd(&Target);
	Positions.RemoveAllSwap([](const FMeleePosition& Entry) { return !Entry.Unit.IsValid(); }, EAllowShrinking::No);
	const FVector Feet = Unit.GetCrowdAgentLocation();
	const FVector TargetLocation = Target.GetActorLocation();
	const AIFStructure* Structure = Cast<AIFStructure>(&Target);
	const AIFSiegeEngine* SiegeEngine = Cast<AIFSiegeEngine>(&Target);
	const bool bIsLargeSurfaceTarget = (Structure != nullptr || SiegeEngine != nullptr);
	const FVector Surface = Structure
		? Structure->GetClosestSurfacePoint(Feet)
		: (SiegeEngine ? SiegeEngine->GetClosestSurfacePoint2D(Feet) : TargetLocation);
	const float Radius = Unit.GetSimpleCollisionRadius();
	const float TargetSurfaceRadius = bIsLargeSurfaceTarget ? 0.f : Target.GetSimpleCollisionRadius();
	const float EffectiveRange = Unit.GetEffectiveAttackRange(&Target);
	const float MinClearStandoff = Radius + TargetSurfaceRadius + 8.f;
	const float MaxReachableStandoff = FMath::Max(
		MinClearStandoff,
		EffectiveRange - FMath::Max(Unit.GetAITuningConfig().TravelAcceptance + 10.f, 28.f));
	const float Standoff = FMath::Clamp(Radius + 16.f + TargetSurfaceRadius, MinClearStandoff, MaxReachableStandoff);

	if (const int32 ExistingIdx = Positions.IndexOfByPredicate([&Unit](const FMeleePosition& Entry) { return Entry.Unit.Get() == &Unit; });
		ExistingIdx != INDEX_NONE)
	{
		const FVector ExistingWorld = TargetLocation + Positions[ExistingIdx].TargetOffset;
		const FVector ExistingSurface = Structure
			? Structure->GetClosestSurfacePoint(ExistingWorld)
			: (SiegeEngine ? SiegeEngine->GetClosestSurfacePoint2D(ExistingWorld) : TargetLocation);
		if (FVector::DistSquared2D(ExistingWorld, ExistingSurface) <= FMath::Square(MaxReachableStandoff + 12.f))
		{
			return ExistingWorld;
		}
		Positions.RemoveAtSwap(ExistingIdx, EAllowShrinking::No);
	}

	FVector Outward = (Feet - Surface).GetSafeNormal2D();
	if (Outward.IsNearlyZero())
	{
		Outward = -Unit.GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector Tangent(-Outward.Y, Outward.X, 0.0);
	const float Spacing = 2.f * Radius + 16.f;

	auto TrySeat = [&](const FVector& Candidate) -> TOptional<FVector>
	{
		FVector Projected;
		if (!ProjectStandingPosition(Unit, Candidate, FVector(35.0, 35.0, 100.0), Projected))
		{
			return TOptional<FVector>();
		}
		const FVector ProjectedSurface = Structure
			? Structure->GetClosestSurfacePoint(Projected)
			: (SiegeEngine ? SiegeEngine->GetClosestSurfacePoint2D(Projected) : TargetLocation);
		if (FVector::DistSquared2D(Projected, ProjectedSurface) > FMath::Square(MaxReachableStandoff + 6.f))
		{
			return TOptional<FVector>();
		}
		const FVector Offset = Projected - TargetLocation;
		if (Positions.ContainsByPredicate([&](const FMeleePosition& Entry)
		{
			return FVector::DistSquared2D(Offset, Entry.TargetOffset) < FMath::Square(Radius + Entry.Radius + 12.f);
		}))
		{
			return TOptional<FVector>();
		}
		Positions.Add({&Unit, Offset, Radius});
		return Projected;
	};

	if (bIsLargeSurfaceTarget)
	{
		static constexpr int32 LateralSeats[] = { 0, -1, 1, -2, 2, -3, 3, -4, 4 };
		for (const int32 Side : LateralSeats)
		{
			const FVector AlongSurface = Surface + Tangent * (Side * Spacing);
			const FVector SeatSurface = Structure
				? Structure->GetClosestSurfacePoint(AlongSurface)
				: SiegeEngine->GetClosestSurfacePoint2D(AlongSurface);
			FVector SeatOutward = (AlongSurface - SeatSurface).GetSafeNormal2D();
			if (SeatOutward.IsNearlyZero())
			{
				SeatOutward = Outward;
			}
			FVector Candidate = SeatSurface + SeatOutward * Standoff;
			Candidate.Z = Feet.Z;
			if (TOptional<FVector> Accepted = TrySeat(Candidate); Accepted.IsSet())
			{
				return Accepted.GetValue();
			}
		}
	}
	else
	{
		static constexpr float SeatAnglesDeg[] = { 0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f };
		const float Distances[] = { Standoff, FMath::Min(Standoff + 12.f, MaxReachableStandoff) };
		for (const float Distance : Distances)
		{
			for (const float AngleDeg : SeatAnglesDeg)
			{
				FVector Candidate = Surface + Outward.RotateAngleAxis(AngleDeg, FVector::UpVector) * Distance;
				Candidate.Z = Feet.Z;
				if (TOptional<FVector> Accepted = TrySeat(Candidate); Accepted.IsSet())
				{
					return Accepted.GetValue();
				}
			}
		}
	}

	return FVector(Surface.X + Outward.X * Standoff, Surface.Y + Outward.Y * Standoff, Feet.Z);
}

void UIFUnitCrowdSubsystem::ReleaseMeleeApproach(const AIFUnitCharacter* Unit, const TWeakObjectPtr<AActor>& Target)
{
	if (auto* Positions = MeleePositions.Find(Target))
	{
		Positions->RemoveAllSwap([Unit](const FMeleePosition& Entry) { return Entry.Unit.Get() == Unit || !Entry.Unit.IsValid(); }, EAllowShrinking::No);
		if (Positions->IsEmpty())
		{
			MeleePositions.Remove(Target);
		}
	}
}
