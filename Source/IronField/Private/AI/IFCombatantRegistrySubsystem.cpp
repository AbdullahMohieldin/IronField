#include "AI/IFCombatantRegistrySubsystem.h"

#include "AI/IFCommanderAIController.h"
#include "Character/IFUnitCharacter.h"
#include "Economy/IFEconomyBonusZone.h"

#include "Algo/Sort.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"

namespace
{
	constexpr float MaxVerticalHostileDeltaCm = 450.f;
	constexpr float VisibilityEyeHeightCm = 60.f;
	constexpr int32 MaxVisibilityCandidatesToCheck = 8;

	struct FHostileCandidate
	{
		AActor* Actor = nullptr;
		float EffectiveDistSq = 0.f;
	};

	float GetHostilePriorityOffsetCm(const AActor* Candidate, bool bPreferStructures = false)
	{
		if (Cast<AIFBaseCharacter>(Candidate) != nullptr)
		{
			return bPreferStructures ? 650.f : 0.f;
		}
		if (Cast<AIFSiegeEngine>(Candidate) != nullptr)
		{
			return bPreferStructures ? 20.f : 60.f;
		}
		if (const AIFStructure* const Struct = Cast<AIFStructure>(Candidate))
		{
			if (bPreferStructures)
			{
				switch (Struct->GetStructureType())
				{
				case EIFStructureType::GuardTower:  return 0.f;
				case EIFStructureType::Gate:        return 60.f;
				case EIFStructureType::WallSegment:
				case EIFStructureType::WallCorner:  return 110.f;
				case EIFStructureType::WallStairs:  return 125.f;
				case EIFStructureType::Keep:        return 40.f;
				case EIFStructureType::Barracks:    return 80.f;
				case EIFStructureType::GoldMine:
				case EIFStructureType::PowerExtractor:
				default:                            return 160.f;
				}
			}
			switch (Struct->GetStructureType())
			{
			case EIFStructureType::GuardTower:  return 140.f;
			case EIFStructureType::Keep:        return 260.f;
			case EIFStructureType::Barracks:    return 300.f;
			case EIFStructureType::GoldMine:
			case EIFStructureType::PowerExtractor: return 340.f;
			case EIFStructureType::Gate:        return 750.f;
			case EIFStructureType::WallSegment:
			case EIFStructureType::WallCorner:
			default:                            return 1150.f;
			}
		}
		return 500.f;
	}
}

bool UIFCombatantRegistrySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

void UIFCombatantRegistrySubsystem::RegisterCharacter(AIFBaseCharacter* Character)
{
	if (!IsValid(Character) || Character->IsDead())
	{
		return;
	}

	// Remove from any stale team bucket first in case team ID changed.
	for (TPair<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>>& Pair : CharactersByTeam)
	{
		Pair.Value.RemoveAllSwap([Character](const TWeakObjectPtr<AIFBaseCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Character;
		}, EAllowShrinking::No);
	}

	const uint8 TeamId = Character->GetGenericTeamId().GetId();
	CharactersByTeam.FindOrAdd(TeamId).AddUnique(Character);
}

void UIFCombatantRegistrySubsystem::UnregisterCharacter(AIFBaseCharacter* Character)
{
	for (TPair<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>>& Pair : CharactersByTeam)
	{
		Pair.Value.RemoveAllSwap([Character](const TWeakObjectPtr<AIFBaseCharacter>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Character;
		}, EAllowShrinking::No);
	}
}

void UIFCombatantRegistrySubsystem::RegisterSiegeEngine(AIFSiegeEngine* SiegeEngine)
{
	if (!IsValid(SiegeEngine) || SiegeEngine->IsDead())
	{
		return;
	}

	for (TPair<uint8, TArray<TWeakObjectPtr<AIFSiegeEngine>>>& Pair : SiegeEnginesByTeam)
	{
		Pair.Value.RemoveAllSwap([SiegeEngine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == SiegeEngine;
		}, EAllowShrinking::No);
	}

	const uint8 TeamId = SiegeEngine->GetGenericTeamId().GetId();
	SiegeEnginesByTeam.FindOrAdd(TeamId).AddUnique(SiegeEngine);
}

void UIFCombatantRegistrySubsystem::UnregisterSiegeEngine(AIFSiegeEngine* SiegeEngine)
{
	for (TPair<uint8, TArray<TWeakObjectPtr<AIFSiegeEngine>>>& Pair : SiegeEnginesByTeam)
	{
		Pair.Value.RemoveAllSwap([SiegeEngine](const TWeakObjectPtr<AIFSiegeEngine>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == SiegeEngine;
		}, EAllowShrinking::No);
	}
}

void UIFCombatantRegistrySubsystem::RegisterStructure(AIFStructure* Structure)
{
	if (!IsValid(Structure) || !Structure->IsStructureAlive())
	{
		return;
	}

	for (TPair<uint8, TArray<TWeakObjectPtr<AIFStructure>>>& Pair : StructuresByTeam)
	{
		Pair.Value.RemoveAllSwap([Structure](const TWeakObjectPtr<AIFStructure>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Structure;
		}, EAllowShrinking::No);
	}

	const uint8 TeamId = Structure->GetGenericTeamId().GetId();
	StructuresByTeam.FindOrAdd(TeamId).AddUnique(Structure);
}

void UIFCombatantRegistrySubsystem::UnregisterStructure(AIFStructure* Structure)
{
	for (TPair<uint8, TArray<TWeakObjectPtr<AIFStructure>>>& Pair : StructuresByTeam)
	{
		Pair.Value.RemoveAllSwap([Structure](const TWeakObjectPtr<AIFStructure>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Structure;
		}, EAllowShrinking::No);
	}
}

void UIFCombatantRegistrySubsystem::RegisterBreachedStructure(AIFStructure* Structure)
{
	if (!IsValid(Structure) || !Structure->IsBreachedRubble())
	{
		return;
	}

	UnregisterBreachedStructure(Structure);
	const uint8 TeamId = Structure->GetGenericTeamId().GetId();
	BreachedStructuresByTeam.FindOrAdd(TeamId).AddUnique(Structure);
}

void UIFCombatantRegistrySubsystem::UnregisterBreachedStructure(AIFStructure* Structure)
{
	for (TPair<uint8, TArray<TWeakObjectPtr<AIFStructure>>>& Pair : BreachedStructuresByTeam)
	{
		Pair.Value.RemoveAllSwap([Structure](const TWeakObjectPtr<AIFStructure>& Ptr)
		{
			return !Ptr.IsValid() || Ptr.Get() == Structure;
		}, EAllowShrinking::No);
	}
}

void UIFCombatantRegistrySubsystem::RegisterBonusZone(AIFEconomyBonusZone* BonusZone)
{
	if (!IsValid(BonusZone))
	{
		return;
	}
	BonusZones.RemoveAllSwap([](const TWeakObjectPtr<AIFEconomyBonusZone>& Ptr)
	{
		return !Ptr.IsValid();
	}, EAllowShrinking::No);
	BonusZones.AddUnique(BonusZone);
}

void UIFCombatantRegistrySubsystem::UnregisterBonusZone(AIFEconomyBonusZone* BonusZone)
{
	BonusZones.RemoveAllSwap([BonusZone](const TWeakObjectPtr<AIFEconomyBonusZone>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == BonusZone;
	}, EAllowShrinking::No);
}

void UIFCombatantRegistrySubsystem::RegisterCommanderController(AIFCommanderAIController* Controller, FGenericTeamId TeamId)
{
	if (!IsValid(Controller))
	{
		return;
	}
	UnregisterCommanderController(Controller);
	CommanderControllersByTeam.Add(TeamId.GetId(), Controller);
}

void UIFCombatantRegistrySubsystem::UnregisterCommanderController(AIFCommanderAIController* Controller)
{
	for (TPair<uint8, TWeakObjectPtr<AIFCommanderAIController>>& Pair : CommanderControllersByTeam)
	{
		if (Pair.Value.Get() == Controller)
		{
			Pair.Value.Reset();
		}
	}
}

AIFCommanderAIController* UIFCombatantRegistrySubsystem::FindCommanderControllerForTeam(FGenericTeamId TeamId) const
{
	const TWeakObjectPtr<AIFCommanderAIController>* const Found = CommanderControllersByTeam.Find(TeamId.GetId());
	return Found ? Found->Get() : nullptr;
}

bool UIFCombatantRegistrySubsystem::IsValidHostileTarget(FGenericTeamId SourceTeamId, const AActor* Candidate)
{
	if (!IsValid(Candidate) || Candidate->IsActorBeingDestroyed())
	{
		return false;
	}

	if (IFTeamUtils::SolveAttitude(SourceTeamId, IFTeamUtils::GetActorTeamId(Candidate)) != ETeamAttitude::Hostile)
	{
		return false;
	}

	if (const AIFBaseCharacter* const CharTarget = Cast<AIFBaseCharacter>(Candidate))
	{
		return CharTarget->IsAlive() && !CharTarget->IsHiddenFromTeam(SourceTeamId);
	}

	if (const AIFSiegeEngine* const SiegeTarget = Cast<AIFSiegeEngine>(Candidate))
	{
		return SiegeTarget->IsAlive();
	}

	if (const AIFStructure* const StructTarget = Cast<AIFStructure>(Candidate))
	{
		if (!StructTarget->IsStructureAlive())
		{
			return false;
		}
		if (const AIFGateDoor* const Gate = Cast<AIFGateDoor>(StructTarget); IsValid(Gate) && Gate->IsGateOpen())
		{
			return false;
		}
		return true;
	}

	return false;
}

bool UIFCombatantRegistrySubsystem::FindNearestHostile(
	const FVector& Origin,
	float MaxRadius,
	FGenericTeamId SourceTeamId,
	AActor*& OutTarget,
	bool bRequireVisibilityOrReachable,
	const AActor* IgnoreActor) const
{
	return FindNearestHostileBounded(
		Origin,
		MaxRadius,
		SourceTeamId,
		OutTarget,
		Origin,
		TNumericLimits<float>::Max(),
		bRequireVisibilityOrReachable,
		IgnoreActor);
}

bool UIFCombatantRegistrySubsystem::FindNearestHostileBounded(
	const FVector& Origin,
	float MaxRadius,
	FGenericTeamId SourceTeamId,
	AActor*& OutTarget,
	const FVector& AnchorLocation,
	float MaxDistFromAnchor,
	bool bRequireVisibilityOrReachable,
	const AActor* IgnoreActor) const
{
	return FindNearestHostileForRole(
		Origin,
		MaxRadius,
		0.f,
		SourceTeamId,
		OutTarget,
		AnchorLocation,
		MaxDistFromAnchor,
		false,
		bRequireVisibilityOrReachable,
		IgnoreActor);
}

bool UIFCombatantRegistrySubsystem::FindNearestHostileForRole(
	const FVector& Origin,
	float MaxRadius,
	float MinRadius,
	FGenericTeamId SourceTeamId,
	AActor*& OutTarget,
	const FVector& AnchorLocation,
	float MaxDistFromAnchor,
	bool bPreferStructures,
	bool bRequireVisibilityOrReachable,
	const AActor* IgnoreActor,
	bool bFromFiringPosition) const
{
	OutTarget = nullptr;
	const AIFUnitCharacter* const Shooter = bFromFiringPosition ? Cast<AIFUnitCharacter>(IgnoreActor) : nullptr;

	// Enforce explicit finite search radius (never allow unbounded/FLT_MAX map-wide scans).
	if (MaxRadius <= 0.f || !FMath::IsFinite(MaxRadius) || MaxDistFromAnchor <= 0.f)
	{
		return false;
	}

	const bool bUseAnchorBound = FMath::IsFinite(MaxDistFromAnchor);
	const float MaxAnchorDistSq = bUseAnchorBound ? FMath::Square(MaxDistFromAnchor) : 0.f;
	const float MaxRadiusSq = FMath::Square(MaxRadius);
	const float MinRadiusSq = (MinRadius > 0.f) ? FMath::Square(MinRadius) : 0.f;
	TArray<FHostileCandidate, TInlineAllocator<32>> Candidates;

	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>>& Pair : CharactersByTeam)
	{
		if (IFTeamUtils::SolveAttitude(SourceTeamId, FGenericTeamId(Pair.Key)) != ETeamAttitude::Hostile)
		{
			continue;
		}

		for (const TWeakObjectPtr<AIFBaseCharacter>& Ptr : Pair.Value)
		{
			AIFBaseCharacter* const Char = Ptr.Get();
			if (!IsValid(Char) || Char == IgnoreActor || !Char->IsAlive() || Char->IsHiddenFromTeam(SourceTeamId))
			{
				continue;
			}

			const FVector Loc = Char->GetActorLocation();
			if (FMath::Abs(Loc.Z - Origin.Z) > MaxVerticalHostileDeltaCm)
			{
				continue;
			}

			if (bUseAnchorBound && FVector::DistSquared2D(AnchorLocation, Loc) > MaxAnchorDistSq)
			{
				continue;
			}

			const float DistSq = FVector::DistSquared2D(Origin, Loc);
			if (DistSq <= MaxRadiusSq && DistSq >= MinRadiusSq)
			{
				const float PriorityDist = IsValid(Shooter) ? DistSq
					: FMath::Square(FMath::Sqrt(DistSq) + GetHostilePriorityOffsetCm(Char, bPreferStructures));
				Candidates.Add(FHostileCandidate{ Char, PriorityDist });
			}
		}
	}

	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFSiegeEngine>>>& Pair : SiegeEnginesByTeam)
	{
		if (IFTeamUtils::SolveAttitude(SourceTeamId, FGenericTeamId(Pair.Key)) != ETeamAttitude::Hostile)
		{
			continue;
		}

		for (const TWeakObjectPtr<AIFSiegeEngine>& Ptr : Pair.Value)
		{
			AIFSiegeEngine* const Engine = Ptr.Get();
			if (!IsValid(Engine) || Engine == IgnoreActor || !Engine->IsAlive())
			{
				continue;
			}

			const FVector Loc = Engine->GetActorLocation();
			if (FMath::Abs(Loc.Z - Origin.Z) > MaxVerticalHostileDeltaCm)
			{
				continue;
			}

			if (bUseAnchorBound && Engine->GetHorizontalSurfaceDistance(AnchorLocation) > MaxDistFromAnchor)
			{
				continue;
			}

			const float Dist = Engine->GetHorizontalSurfaceDistance(Origin);
			if (Dist <= MaxRadius && Dist >= MinRadius)
			{
				const float EffDist = Dist + (IsValid(Shooter) ? 0.f : GetHostilePriorityOffsetCm(Engine, bPreferStructures));
				Candidates.Add(FHostileCandidate{ Engine, FMath::Square(EffDist) });
			}
		}
	}

	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFStructure>>>& Pair : StructuresByTeam)
	{
		if (IFTeamUtils::SolveAttitude(SourceTeamId, FGenericTeamId(Pair.Key)) != ETeamAttitude::Hostile)
		{
			continue;
		}

		for (const TWeakObjectPtr<AIFStructure>& Ptr : Pair.Value)
		{
			AIFStructure* const Struct = Ptr.Get();
			if (!IsValid(Struct) || Struct == IgnoreActor || !IsValidHostileTarget(SourceTeamId, Struct))
			{
				continue;
			}

			const FVector SurfacePt = Struct->GetClosestSurfacePoint(Origin);
			if (FMath::Abs(SurfacePt.Z - Origin.Z) > MaxVerticalHostileDeltaCm)
			{
				continue;
			}

			if (bUseAnchorBound && Struct->GetHorizontalSurfaceDistance(AnchorLocation) > MaxDistFromAnchor)
			{
				continue;
			}

			const float Dist = Struct->GetHorizontalSurfaceDistance(Origin);
			if (Dist <= MaxRadius && Dist >= MinRadius)
			{
				const float EffDist = Dist + (IsValid(Shooter) ? 0.f : GetHostilePriorityOffsetCm(Struct, bPreferStructures));
				Candidates.Add(FHostileCandidate{ Struct, FMath::Square(EffDist) });
			}
		}
	}

	if (Candidates.IsEmpty())
	{
		return false;
	}

	Algo::Sort(Candidates, [](const FHostileCandidate& A, const FHostileCandidate& B)
	{
		return A.EffectiveDistSq < B.EffectiveDistSq;
	});

	if (IsValid(Shooter))
	{
		for (const FHostileCandidate& Entry : Candidates)
		{
			if (Shooter->IsTargetWithinAttackRange(Entry.Actor) && Shooter->HasLineOfSightToTarget(Entry.Actor))
			{
				OutTarget = Entry.Actor;
				return true;
			}
		}
		return false;
	}
	if (!bRequireVisibilityOrReachable)
	{
		OutTarget = Candidates[0].Actor;
		return true;
	}

	const int32 CheckLimit = FMath::Min(Candidates.Num(), MaxVisibilityCandidatesToCheck);
	for (int32 i = 0; i < CheckLimit; ++i)
	{
		AActor* const Candidate = Candidates[i].Actor;
		if (HasVisibilityOrNavReach(Origin, Candidate, IgnoreActor))
		{
			OutTarget = Candidate;
			return true;
		}
	}

	return false;
}

void UIFCombatantRegistrySubsystem::GetStructuresForTeam(FGenericTeamId TeamId, TArray<AIFStructure*>& OutStructures) const
{
	OutStructures.Reset();
	const TArray<TWeakObjectPtr<AIFStructure>>* const TeamList = StructuresByTeam.Find(TeamId.GetId());
	if (!TeamList)
	{
		return;
	}

	OutStructures.Reserve(TeamList->Num());
	for (const TWeakObjectPtr<AIFStructure>& Ptr : *TeamList)
	{
		if (AIFStructure* const Struct = Ptr.Get(); IsValid(Struct) && Struct->IsStructureAlive())
		{
			OutStructures.Add(Struct);
		}
	}
}

void UIFCombatantRegistrySubsystem::GetBreachedStructuresForTeam(FGenericTeamId TeamId, TArray<AIFStructure*>& OutStructures) const
{
	OutStructures.Reset();
	const TArray<TWeakObjectPtr<AIFStructure>>* const TeamList = BreachedStructuresByTeam.Find(TeamId.GetId());
	if (!TeamList)
	{
		return;
	}

	OutStructures.Reserve(TeamList->Num());
	for (const TWeakObjectPtr<AIFStructure>& Ptr : *TeamList)
	{
		if (AIFStructure* const Struct = Ptr.Get(); IsValid(Struct) && Struct->IsBreachedRubble())
		{
			OutStructures.Add(Struct);
		}
	}
}

void UIFCombatantRegistrySubsystem::GetAllStructures(TArray<AIFStructure*>& OutStructures) const
{
	OutStructures.Reset();
	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFStructure>>>& Pair : StructuresByTeam)
	{
		OutStructures.Reserve(OutStructures.Num() + Pair.Value.Num());
		for (const TWeakObjectPtr<AIFStructure>& Ptr : Pair.Value)
		{
			if (AIFStructure* const Struct = Ptr.Get(); IsValid(Struct) && Struct->IsStructureAlive())
			{
				OutStructures.Add(Struct);
			}
		}
	}
}

void UIFCombatantRegistrySubsystem::GetCharactersForTeam(FGenericTeamId TeamId, TArray<AIFBaseCharacter*>& OutCharacters) const
{
	OutCharacters.Reset();
	const TArray<TWeakObjectPtr<AIFBaseCharacter>>* const TeamList = CharactersByTeam.Find(TeamId.GetId());
	if (!TeamList)
	{
		return;
	}

	OutCharacters.Reserve(TeamList->Num());
	for (const TWeakObjectPtr<AIFBaseCharacter>& Ptr : *TeamList)
	{
		if (AIFBaseCharacter* const Char = Ptr.Get(); IsValid(Char) && Char->IsAlive())
		{
			OutCharacters.Add(Char);
		}
	}
}

void UIFCombatantRegistrySubsystem::GetAllCharacters(TArray<AIFBaseCharacter*>& OutCharacters) const
{
	OutCharacters.Reset();
	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>>& Pair : CharactersByTeam)
	{
		OutCharacters.Reserve(OutCharacters.Num() + Pair.Value.Num());
		for (const TWeakObjectPtr<AIFBaseCharacter>& Ptr : Pair.Value)
		{
			if (AIFBaseCharacter* const Char = Ptr.Get(); IsValid(Char) && Char->IsAlive())
			{
				OutCharacters.Add(Char);
			}
		}
	}
}

void UIFCombatantRegistrySubsystem::GetSiegeEnginesForTeam(FGenericTeamId TeamId, TArray<AIFSiegeEngine*>& OutSiegeEngines) const
{
	OutSiegeEngines.Reset();
	const TArray<TWeakObjectPtr<AIFSiegeEngine>>* const List = SiegeEnginesByTeam.Find(TeamId.GetId());
	if (!List)
	{
		return;
	}

	OutSiegeEngines.Reserve(List->Num());
	for (const TWeakObjectPtr<AIFSiegeEngine>& Ptr : *List)
	{
		if (AIFSiegeEngine* const Engine = Ptr.Get(); IsValid(Engine) && Engine->IsAlive())
		{
			OutSiegeEngines.Add(Engine);
		}
	}
}

void UIFCombatantRegistrySubsystem::GetAllSiegeEngines(TArray<AIFSiegeEngine*>& OutSiegeEngines) const
{
	OutSiegeEngines.Reset();
	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFSiegeEngine>>>& Pair : SiegeEnginesByTeam)
	{
		OutSiegeEngines.Reserve(OutSiegeEngines.Num() + Pair.Value.Num());
		for (const TWeakObjectPtr<AIFSiegeEngine>& Ptr : Pair.Value)
		{
			if (AIFSiegeEngine* const Engine = Ptr.Get(); IsValid(Engine) && Engine->IsAlive())
			{
				OutSiegeEngines.Add(Engine);
			}
		}
	}
}

void UIFCombatantRegistrySubsystem::GetBonusZones(TArray<AIFEconomyBonusZone*>& OutBonusZones) const
{
	OutBonusZones.Reset();
	OutBonusZones.Reserve(BonusZones.Num());
	for (const TWeakObjectPtr<AIFEconomyBonusZone>& Ptr : BonusZones)
	{
		if (AIFEconomyBonusZone* const Zone = Ptr.Get(); IsValid(Zone))
		{
			OutBonusZones.Add(Zone);
		}
	}
}

void UIFCombatantRegistrySubsystem::FindHostileCharactersInRadius(
	const FVector& Origin,
	float MaxRadius,
	FGenericTeamId SourceTeamId,
	TArray<AIFBaseCharacter*>& OutHostiles,
	const AActor* IgnoreActor) const
{
	OutHostiles.Reset();
	if (MaxRadius <= 0.f || !FMath::IsFinite(MaxRadius))
	{
		return;
	}

	const float MaxRadiusSq = FMath::Square(MaxRadius);
	for (const TPair<uint8, TArray<TWeakObjectPtr<AIFBaseCharacter>>>& Pair : CharactersByTeam)
	{
		if (IFTeamUtils::SolveAttitude(SourceTeamId, FGenericTeamId(Pair.Key)) != ETeamAttitude::Hostile)
		{
			continue;
		}

		for (const TWeakObjectPtr<AIFBaseCharacter>& Ptr : Pair.Value)
		{
			AIFBaseCharacter* const Char = Ptr.Get();
			if (!IsValid(Char) || Char == IgnoreActor || !Char->IsAlive() || Char->IsHiddenFromTeam(SourceTeamId))
			{
				continue;
			}

			const FVector Loc = Char->GetActorLocation();
			if (FMath::Abs(Loc.Z - Origin.Z) > MaxVerticalHostileDeltaCm)
			{
				continue;
			}

			if (FVector::DistSquared2D(Origin, Loc) <= MaxRadiusSq)
			{
				OutHostiles.Add(Char);
			}
		}
	}
}

bool UIFCombatantRegistrySubsystem::HasVisibilityOrNavReach(
	const FVector& Origin,
	const AActor* Candidate,
	const AActor* IgnoreActor) const
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsValid(Candidate))
	{
		return false;
	}

	FVector TargetPoint = Candidate->GetActorLocation();
	if (const AIFStructure* const Struct = Cast<AIFStructure>(Candidate))
	{
		TargetPoint = Struct->GetClosestSurfacePoint(Origin);
	}
	else if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(Candidate))
	{
		TargetPoint = Engine->GetClosestSurfacePoint2D(Origin);
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatantRegistryLOS), false);
	Params.AddIgnoredActor(Candidate);
	if (IsValid(IgnoreActor))
	{
		Params.AddIgnoredActor(IgnoreActor);
	}

	FHitResult Hit;
	const bool bBlocked = World->LineTraceSingleByChannel(
		Hit,
		Origin + FVector(0.f, 0.f, VisibilityEyeHeightCm),
		TargetPoint + FVector(0.f, 0.f, VisibilityEyeHeightCm),
		ECC_Visibility,
		Params);

	if (!bBlocked || Hit.GetActor() == Candidate)
	{
		return true;
	}

	if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FVector NavHitLoc = FVector::ZeroVector;
		// NavigationRaycast returns true if blocked by NavMesh edge/wall, false if clear.
		const bool bNavBlocked = UNavigationSystemV1::NavigationRaycast(World, Origin, TargetPoint, NavHitLoc);
		if (!bNavBlocked)
		{
			return true;
		}
	}

	return false;
}
