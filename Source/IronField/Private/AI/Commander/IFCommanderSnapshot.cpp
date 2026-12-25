#include "AI/Commander/IFCommanderSnapshot.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFCastleTypes.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFBatteringRam.h"
#include "Character/IFCommanderCharacter.h"
#include "Character/IFSiegeTower.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Engine/World.h"
#include "Siege/IFSiegeEngine.h"
#include "Stats/IFHealthComponent.h"

namespace
{
	constexpr float LocalThreatScanPaddingCm = 600.f;
	constexpr float DefaultLocalThreatRadiusCm = 1800.f;

	bool IsDefensiveFortification(EIFStructureType Type)
	{
		return Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::WallCorner
			|| Type == EIFStructureType::Gate
			|| Type == EIFStructureType::GuardTower
			|| Type == EIFStructureType::WallStairs;
	}

	bool IsCriticalFriendlyStructure(EIFStructureType Type)
	{
		return Type == EIFStructureType::Keep
			|| Type == EIFStructureType::Barracks
			|| Type == EIFStructureType::Farm
			|| Type == EIFStructureType::GoldMine
			|| Type == EIFStructureType::PowerExtractor;
	}
}

void FIFCommanderSnapshotBuilder::BuildSnapshot(
	const UWorld* World,
	FGenericTeamId TeamId,
	const AIFCommanderCharacter* Hero,
	double MatchStartTimeSeconds,
	float RecentCriticalDamageRatio,
	FIFCommanderSnapshot& OutSnapshot)
{
	OutSnapshot = FIFCommanderSnapshot();
	if (!IsValid(World) || TeamId == FGenericTeamId::NoTeam)
	{
		return;
	}

	const uint8 MyTeamRaw = TeamId.GetId();
	OutSnapshot.WorldTimeSeconds = World->GetTimeSeconds();
	OutSnapshot.MatchElapsedSeconds = (MatchStartTimeSeconds >= 0.0)
		? FMath::Max(0.0, OutSnapshot.WorldTimeSeconds - MatchStartTimeSeconds)
		: OutSnapshot.WorldTimeSeconds;
	OutSnapshot.TeamId = TeamId;
	OutSnapshot.RecentCriticalDamageRatio = FMath::Max(0.f, RecentCriticalDamageRatio);

	// 1. Hero state
	if (IsValid(Hero) && Hero->IsAlive())
	{
		OutSnapshot.bHeroAlive = true;
		OutSnapshot.HeroLocation = Hero->GetActorLocation();
		if (const UIFHealthComponent* const HeroHP = Hero->GetHealthComponent(); IsValid(HeroHP))
		{
			OutSnapshot.HeroHealthPercent = HeroHP->GetHealthPercent();
		}
	}

	// 2. Economy (all 3 resources)
	if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>(); IsValid(Economy))
	{
		const FIFResourceBundle Balances = Economy->GetTeamBalances(MyTeamRaw);
		OutSnapshot.Supplies = Balances.Supplies;
		OutSnapshot.Power = Balances.Power;
		OutSnapshot.Food = Balances.Food;
		OutSnapshot.NetSuppliesPerCycle = Economy->GetNetPerCycle(MyTeamRaw, EIFResourceType::Supplies);
		OutSnapshot.NetPowerPerCycle = Economy->GetNetPerCycle(MyTeamRaw, EIFResourceType::Power);
		OutSnapshot.NetFoodPerCycle = Economy->GetNetPerCycle(MyTeamRaw, EIFResourceType::Food);
		OutSnapshot.bIsTeamStarving = Economy->IsTeamStarving(MyTeamRaw);

		if (const UIFEconomyConfig* const EconCfg = Economy->GetEconomyConfig(); IsValid(EconCfg))
		{
			OutSnapshot.UnitFoodUpkeepPerCycle = FMath::Max(1, EconCfg->CombatUnitSuppliesUpkeepPerCycle);
		}
	}

	// 3. Recruitment queues
	if (const UIFRecruitmentSubsystem* const Recruit = World->GetSubsystem<UIFRecruitmentSubsystem>(); IsValid(Recruit))
	{
		OutSnapshot.QueuedMeleeUnits = Recruit->GetQueuedCount(MyTeamRaw, EIFRecruitUnitType::CombatUnit);
		OutSnapshot.QueuedBruteUnits = Recruit->GetQueuedCount(MyTeamRaw, EIFRecruitUnitType::HeavyMeleeUnit);
		OutSnapshot.QueuedMarksmanUnits = Recruit->GetQueuedCount(MyTeamRaw, EIFRecruitUnitType::RangedUnit);
		OutSnapshot.QueuedSiegeUnits = Recruit->GetQueuedCount(MyTeamRaw, EIFRecruitUnitType::SiegeUnit);
		OutSnapshot.QueuedWorkerCount = Recruit->GetQueuedCount(MyTeamRaw, EIFRecruitUnitType::WorkerUnit);
		OutSnapshot.QueuedCombatUnits = OutSnapshot.QueuedMeleeUnits
			+ OutSnapshot.QueuedBruteUnits
			+ OutSnapshot.QueuedMarksmanUnits
			+ OutSnapshot.QueuedSiegeUnits;
	}

	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	const AIFGameState* const GameState = World->GetGameState<AIFGameState>();

	TArray<AIFStructure*> FriendlyStructures;
	TArray<AIFStructure*> AllStructures;
	TArray<AIFBaseCharacter*> AllCharacters;
	TArray<AIFSiegeEngine*> FriendlySiegeEngines;
	TArray<AIFEconomyBonusZone*> BonusZones;

	if (IsValid(Registry))
	{
		Registry->GetStructuresForTeam(TeamId, FriendlyStructures);
		Registry->GetAllStructures(AllStructures);
		Registry->GetAllCharacters(AllCharacters);
		Registry->GetSiegeEnginesForTeam(TeamId, FriendlySiegeEngines);
		Registry->GetBonusZones(BonusZones);
	}

	// 4. Friendly structures & Keep health
	float KeepHpSum = 0.f;
	int32 KeepHpCount = 0;
	for (AIFStructure* const Struct : FriendlyStructures)
	{
		if (!IsValid(Struct) || !Struct->IsStructureAlive())
		{
			continue;
		}

		const EIFStructureType Type = Struct->GetStructureType();
		const bool bActive = Struct->IsStructureActive();
		if (Struct->IsUnderConstruction())
		{
			++OutSnapshot.UnderConstructionCount;
		}

		switch (Type)
		{
		case EIFStructureType::Keep:
			++OutSnapshot.KeepCount;
			if (bActive)
			{
				++OutSnapshot.ActiveKeepCount;
			}
			if (!OutSnapshot.PrimaryKeep.IsValid() || (bActive && !OutSnapshot.PrimaryKeep->IsStructureActive()))
			{
				OutSnapshot.PrimaryKeep = Struct;
			}
			if (const UIFHealthComponent* const HP = Struct->GetHealthComponent(); IsValid(HP))
			{
				KeepHpSum += HP->GetHealthPercent();
				++KeepHpCount;
			}
			break;
		case EIFStructureType::Barracks:
			++OutSnapshot.BarracksCount;
			if (bActive)
			{
				++OutSnapshot.ActiveBarracksCount;
			}
			break;
		case EIFStructureType::Farm:
			++OutSnapshot.FarmCount;
			break;
		case EIFStructureType::GoldMine:
			++OutSnapshot.SupplyBayCount;
			break;
		case EIFStructureType::PowerExtractor:
			++OutSnapshot.PowerExtractorCount;
			break;
		case EIFStructureType::GuardTower:
			++OutSnapshot.GuardTowerCount;
			++OutSnapshot.DefenseStructureCount;
			break;
		case EIFStructureType::Gate:
			++OutSnapshot.GateCount;
			++OutSnapshot.DefenseStructureCount;
			break;
		case EIFStructureType::WallSegment:
		case EIFStructureType::WallCorner:
			++OutSnapshot.WallCount;
			++OutSnapshot.DefenseStructureCount;
			break;
		case EIFStructureType::WallStairs:
			++OutSnapshot.WallStairsCount;
			++OutSnapshot.DefenseStructureCount;
			break;
		case EIFStructureType::BatteringRam:
			++OutSnapshot.PendingRamBuildCount;
			break;
		case EIFStructureType::SiegeTower:
			++OutSnapshot.PendingSiegeTowerBuildCount;
			break;
		default:
			break;
		}

		if (IsCriticalFriendlyStructure(Type))
		{
			if (const UIFHealthComponent* const HP = Struct->GetHealthComponent(); IsValid(HP))
			{
				OutSnapshot.LowestCriticalStructureHealthPercent = FMath::Min(
					OutSnapshot.LowestCriticalStructureHealthPercent,
					HP->GetHealthPercent());
			}
		}
	}
	OutSnapshot.FriendlyKeepHealthPercent = (KeepHpCount > 0) ? (KeepHpSum / KeepHpCount) : 0.f;

	// 5. Active mobile siege engines
	for (const AIFSiegeEngine* const Engine : FriendlySiegeEngines)
	{
		if (!IsValid(Engine) || !Engine->IsAlive())
		{
			continue;
		}
		if (Cast<AIFBatteringRam>(Engine))
		{
			++OutSnapshot.ActiveRamCount;
		}
		else if (Cast<AIFSiegeTower>(Engine))
		{
			++OutSnapshot.ActiveSiegeTowerCount;
		}
	}

	// 6. Living characters by role and faction
	for (const AIFBaseCharacter* const Char : AllCharacters)
	{
		if (!IsValid(Char) || Char->IsDead())
		{
			continue;
		}
		const FGenericTeamId CharTeam = Char->GetGenericTeamId();
		if (CharTeam == TeamId)
		{
			if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char))
			{
				switch (Unit->GetUnitRole())
				{
				case EIFUnitRole::Worker:
					++OutSnapshot.FriendlyWorkerUnits;
					++OutSnapshot.FriendlyWorkerCount;
					break;
				case EIFUnitRole::Melee:
					++OutSnapshot.FriendlyMeleeUnits;
					++OutSnapshot.FriendlyCombatUnits;
					break;
				case EIFUnitRole::HeavyMelee:
					++OutSnapshot.FriendlyBruteUnits;
					++OutSnapshot.FriendlyCombatUnits;
					break;
				case EIFUnitRole::Ranged:
					++OutSnapshot.FriendlyMarksmanUnits;
					++OutSnapshot.FriendlyCombatUnits;
					break;
				case EIFUnitRole::Siege:
					++OutSnapshot.FriendlySiegeUnits;
					++OutSnapshot.FriendlyCombatUnits;
					break;
				default:
					++OutSnapshot.FriendlyCombatUnits;
					break;
				}
			}
		}
		else if (CharTeam.GetId() != IFTeamIds::NeutralGarrison
			&& IFTeamUtils::SolveAttitude(TeamId, CharTeam) == ETeamAttitude::Hostile)
		{
			const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
			if (!IsValid(Unit) || !Unit->IsWorkerUnit())
			{
				++OutSnapshot.EnemyCombatUnits;
			}
		}
	}

	// 7. Resolve HomeBaseLocation
	if (OutSnapshot.PrimaryKeep.IsValid())
	{
		OutSnapshot.HomeBaseLocation = OutSnapshot.PrimaryKeep->GetActorLocation();
		OutSnapshot.HomeTerritory = OutSnapshot.PrimaryKeep->GetOwningTerritory();
	}
	else if (OutSnapshot.bHeroAlive)
	{
		OutSnapshot.HomeBaseLocation = OutSnapshot.HeroLocation;
	}

	// 8. Territories (owned, neutral, and nearest enemy base)
	float BestEnemyDistSq = FLT_MAX;
	if (IsValid(GameState))
	{
		for (const TWeakObjectPtr<AIFTerritory>& WeakTerr : GameState->GetRegisteredTerritories())
		{
			AIFTerritory* const Terr = WeakTerr.Get();
			if (!IsValid(Terr))
			{
				continue;
			}

			const FGenericTeamId TerrTeam = Terr->GetGenericTeamId();
			const uint8 TerrTeamRaw = TerrTeam.GetId();

			FIFCommanderTerritoryInfo Info;
			Info.Territory = Terr;
			Info.Location = Terr->GetActorLocation();
			Info.FlagLocation = Terr->GetFlagWorldLocation();
			Info.HalfExtent = Terr->GetTerritoryHalfExtent();
			Info.OwnerTeamId = TerrTeamRaw;
			Info.bHasActiveKeep = Terr->HasActiveKeep();
			Info.bContested = (Terr->GetCaptureState() == EIFTerritoryCaptureState::Contested
				|| Terr->GetCaptureState() == EIFTerritoryCaptureState::Capturing);
			Info.DistToHomeCm = OutSnapshot.HomeBaseLocation.IsNearlyZero()
				? 0.f
				: FVector::Dist2D(OutSnapshot.HomeBaseLocation, Info.Location);

			if (TerrTeam == TeamId)
			{
				Info.bHasFriendlyPresence = Terr->HasFriendlyBuildPresence(TeamId, Hero);

				// Check unoccupied bonus zones inside this owned territory
				for (const AIFEconomyBonusZone* const Zone : BonusZones)
				{
					if (IsValid(Zone)
						&& Terr->ContainsPoint2D(Zone->GetActorLocation())
						&& !Zone->IsOccupiedByEconomyStructure(World))
					{
						Info.bHasUnoccupiedBonusZone = true;
						++OutSnapshot.UnoccupiedOwnedBonusZoneCount;
					}
				}

				if (Info.bContested)
				{
					OutSnapshot.bAnyOwnedTerritoryContested = true;
				}
				if (!Info.bHasActiveKeep)
				{
					OutSnapshot.bHasCapturedTerritoryNeedingKeep = true;
				}
				if (!OutSnapshot.HomeTerritory.IsValid())
				{
					OutSnapshot.HomeTerritory = Terr;
					if (OutSnapshot.HomeBaseLocation.IsNearlyZero())
					{
						OutSnapshot.HomeBaseLocation = Info.Location;
					}
				}

				OutSnapshot.OwnedTerritories.Add(Info);
			}
			else if (TerrTeamRaw == IFTeamIds::Neutral)
			{
				const float GarrisonRadius = FMath::Max(Info.HalfExtent.X, Info.HalfExtent.Y) + 350.f;
				const float GarrisonRadiusSq = FMath::Square(GarrisonRadius);
				for (const AIFBaseCharacter* const Char : AllCharacters)
				{
					if (!IsValid(Char) || Char->IsDead())
					{
						continue;
					}
					const uint8 CharTeamRaw = Char->GetGenericTeamId().GetId();
					if (CharTeamRaw == IFTeamIds::NeutralGarrison
						&& FVector::DistSquared2D(Char->GetActorLocation(), Info.Location) <= GarrisonRadiusSq)
					{
						++Info.NeutralGarrisonStrength;
					}
					else if (CharTeamRaw != MyTeamRaw
						&& IFTeamUtils::SolveAttitude(TeamId, Char->GetGenericTeamId()) == ETeamAttitude::Hostile
						&& FVector::DistSquared2D(Char->GetActorLocation(), Info.Location) <= GarrisonRadiusSq)
					{
						++Info.EnemyDefenderCount;
					}
				}

				OutSnapshot.NeutralTerritories.Add(Info);
			}
			else if (IFTeamUtils::SolveAttitude(TeamId, TerrTeam) == ETeamAttitude::Hostile)
			{
				const float DistSq = FVector::DistSquared2D(OutSnapshot.HomeBaseLocation, Info.Location);
				if (DistSq < BestEnemyDistSq)
				{
					BestEnemyDistSq = DistSq;
					OutSnapshot.bHasEnemyBase = true;
					OutSnapshot.NearestEnemyTerritory = Terr;
					OutSnapshot.NearestEnemyKeep = Terr->GetActiveKeep();
					OutSnapshot.NearestEnemyBaseLocation = IsValid(Terr->GetActiveKeep())
						? Terr->GetActiveKeep()->GetActorLocation()
						: Info.FlagLocation;
					OutSnapshot.NearestEnemyBaseDistCm = FMath::Sqrt(DistSq);
				}
			}
		}

		// Sort neutral territories nearest-first
		OutSnapshot.NeutralTerritories.Sort([](const FIFCommanderTerritoryInfo& A, const FIFCommanderTerritoryInfo& B)
		{
			return A.DistToHomeCm < B.DistToHomeCm;
		});
	}

	// Fallback enemy base detection from hostile structures if no hostile territory registered
	if (!OutSnapshot.bHasEnemyBase)
	{
		for (AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive())
			{
				continue;
			}
			if (IFTeamUtils::SolveAttitude(TeamId, Struct->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(OutSnapshot.HomeBaseLocation, Struct->GetActorLocation());
			if (Struct->IsKeep() || DistSq < BestEnemyDistSq)
			{
				BestEnemyDistSq = DistSq;
				OutSnapshot.bHasEnemyBase = true;
				OutSnapshot.NearestEnemyBaseLocation = Struct->GetActorLocation();
				OutSnapshot.NearestEnemyBaseDistCm = FMath::Sqrt(DistSq);
				if (Struct->IsKeep())
				{
					OutSnapshot.NearestEnemyKeep = Struct;
					break;
				}
			}
		}
	}

	// 9. Determine whether nearest enemy base is walled
	if (OutSnapshot.bHasEnemyBase)
	{
		const AIFTerritory* const EnemyTerr = OutSnapshot.NearestEnemyTerritory.Get();
		const float ScanRadiusSq = IsValid(EnemyTerr)
			? FMath::Square(FMath::Max(EnemyTerr->GetTerritoryHalfExtent().X, EnemyTerr->GetTerritoryHalfExtent().Y) + 400.f)
			: FMath::Square(2000.f);

		int32 WallOrGateCount = 0;
		for (const AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive() || Struct->IsBreachedRubble())
			{
				continue;
			}
			if (IFTeamUtils::SolveAttitude(TeamId, Struct->GetGenericTeamId()) != ETeamAttitude::Hostile)
			{
				continue;
			}
			const EIFStructureType Type = Struct->GetStructureType();
			if (!IsDefensiveFortification(Type))
			{
				continue;
			}
			const bool bInEnemyBase = IsValid(EnemyTerr)
				? (Struct->GetOwningTerritory() == EnemyTerr
					|| FVector::DistSquared2D(Struct->GetActorLocation(), EnemyTerr->GetActorLocation()) <= ScanRadiusSq)
				: (FVector::DistSquared2D(Struct->GetActorLocation(), OutSnapshot.NearestEnemyBaseLocation) <= ScanRadiusSq);

			if (bInEnemyBase)
			{
				++OutSnapshot.NearestEnemyDefenseCount;
				if (Type == EIFStructureType::WallSegment || Type == EIFStructureType::WallCorner || Type == EIFStructureType::Gate)
				{
					++WallOrGateCount;
				}
			}
		}
		OutSnapshot.bNearestEnemyBaseWalled = (WallOrGateCount >= 1 || OutSnapshot.NearestEnemyDefenseCount >= 2);
	}

	// 10. Local threat heat around owned territories / HomeBaseLocation
	float BestThreatDistSq = FLT_MAX;
	for (AIFBaseCharacter* const Char : AllCharacters)
	{
		if (!IsValid(Char) || Char->IsDead())
		{
			continue;
		}
		const FGenericTeamId CharTeam = Char->GetGenericTeamId();
		if (CharTeam.GetId() == IFTeamIds::NeutralGarrison)
		{
			continue;
		}

		const FVector CharLoc = Char->GetActorLocation();
		bool bNearOwnedTerritory = false;
		float MinDistToOwnedSq = FLT_MAX;

		for (const FIFCommanderTerritoryInfo& Owned : OutSnapshot.OwnedTerritories)
		{
			const float Radius = FMath::Max(Owned.HalfExtent.X, Owned.HalfExtent.Y) + LocalThreatScanPaddingCm;
			const float DistSq = FVector::DistSquared2D(CharLoc, Owned.Location);
			if (DistSq <= FMath::Square(Radius))
			{
				bNearOwnedTerritory = true;
				MinDistToOwnedSq = FMath::Min(MinDistToOwnedSq, DistSq);
			}
		}

		if (!bNearOwnedTerritory && !OutSnapshot.HomeBaseLocation.IsNearlyZero())
		{
			const float DistSq = FVector::DistSquared2D(CharLoc, OutSnapshot.HomeBaseLocation);
			if (DistSq <= FMath::Square(DefaultLocalThreatRadiusCm))
			{
				bNearOwnedTerritory = true;
				MinDistToOwnedSq = DistSq;
			}
		}

		if (!bNearOwnedTerritory)
		{
			continue;
		}

		if (CharTeam == TeamId)
		{
			const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
			if (!IsValid(Unit) || !Unit->IsWorkerUnit())
			{
				++OutSnapshot.LocalDefenderCount;
			}
		}
		else if (IFTeamUtils::SolveAttitude(TeamId, CharTeam) == ETeamAttitude::Hostile)
		{
			++OutSnapshot.LocalAttackerCount;
			if (MinDistToOwnedSq < BestThreatDistSq)
			{
				BestThreatDistSq = MinDistToOwnedSq;
				OutSnapshot.PrimaryThreatActor = Char;
				OutSnapshot.PrimaryThreatLocation = CharLoc;
			}
		}
	}

	// Normalized 0..1 local threat heat combining attacker count, contested flags, and critical damage
	const float AttackerHeat = FMath::Clamp(static_cast<float>(OutSnapshot.LocalAttackerCount) / 6.f, 0.f, 1.f);
	const float DamageHeat = FMath::Clamp(OutSnapshot.RecentCriticalDamageRatio * 4.f, 0.f, 1.f);
	const float ContestHeat = OutSnapshot.bAnyOwnedTerritoryContested ? 0.35f : 0.f;
	const float KeepDangerHeat = (OutSnapshot.KeepCount > 0 && OutSnapshot.FriendlyKeepHealthPercent < 0.70f)
		? FMath::Clamp((0.70f - OutSnapshot.FriendlyKeepHealthPercent) * 1.4f, 0.f, 0.6f)
		: 0.f;
	OutSnapshot.LocalThreatHeat = FMath::Clamp(FMath::Max(AttackerHeat, DamageHeat) + ContestHeat + KeepDangerHeat, 0.f, 1.f);
}
