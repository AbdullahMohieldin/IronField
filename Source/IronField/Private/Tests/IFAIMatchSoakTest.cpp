#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/Commander/IFCommanderSnapshot.h"
#include "AI/Commander/IFCommanderUtilityBrain.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFCommanderAIController.h"
#include "AI/IFNavAreas.h"
#include "AI/IFUnitAIController.h"
#include "AI/IFWorkerAIController.h"
#include "Castle/IFBuildingSnapInternal.h"
#include "Castle/IFCastleTypes.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/ConfigCacheIni.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "Tests/AutomationCommon.h"
#include "UI/IFTacticalHUDWidget.h"

namespace IFAIMatchSoakInternal
{
	constexpr double SoakDurationSeconds = 240.0;
	constexpr double SummaryIntervalSeconds = 30.0;
	constexpr double StartupTimeoutSeconds = 30.0;
	constexpr float StuckIdleDistanceCm = 1400.f;
	constexpr float KeepBlockedRadiusCm = 550.f;
	constexpr float RallyValidRadiusCm = 600.f;
	constexpr float KeepBonusZoneMinDistCm = 400.f;
	constexpr int32 MaxAllowedFinalStuckIdle = 3;
	constexpr double ConstructionAuditIntervalSeconds = 1.0;
	constexpr double MaxZeroProgressIdleOrUnreachableSeconds = 45.0;
	constexpr double MaxZeroProgressTotalSeconds = 90.0;

	struct FTeamPeakStats
	{
		bool bHasCommanderController = false;
		int32 MaxBarracks = 0;
		int32 MaxEconomyStructures = 0;
		int32 LastStuckIdle = 0;
		int32 PeakRallied = 0;
		int32 PeakDispatchedMain = 0;
		int32 SpreadSamples = 0;
		double SumSpreadAvgCm = 0.0;
		float PeakSpreadMaxCm = 0.f;
		float LastHeroKeepDistCm = -1.f;
		float LastHeroSpeedCmPerSec = 0.f;
		int32 HeroWedgedNearKeepSamples = 0;
	};

	struct FSoakState
	{
		double StartWorldSeconds = -1.0;
		double NextLogWorldSeconds = 30.0;
		double NextAuditWorldSeconds = ConstructionAuditIntervalSeconds;
		double LastAuditWorldSeconds = 0.0;
		double WaitStartPlatformSeconds = -1.0;
		bool bLoggedCompletion = false;
		TMap<uint8, FTeamPeakStats> PeakStats;
		TMap<TWeakObjectPtr<AIFStructure>, double> ZeroProgressDurationSeconds;
		TMap<TWeakObjectPtr<AIFStructure>, double> ZeroProgressUnreachableOrIdleSeconds;
		TSet<FString> ReportedStackedPairs;
		TSet<TWeakObjectPtr<AIFStructure>> ReportedStuckZeroProgress;
		int32 StackedStructureViolationCount = 0;
		int32 StuckZeroProgressViolationCount = 0;
	};

	void AuditStructuresForPlacementAndProgress(
		FAutomationTestBase* Test,
		UWorld* World,
		double ElapsedSeconds,
		double DeltaAuditSeconds,
		FSoakState& State)
	{
		const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
			? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
			: nullptr;
		if (!IsValid(Registry))
		{
			return;
		}

		TArray<AIFStructure*> AllStructures;
		Registry->GetAllStructures(AllStructures);

		// Check 1: No alive structure horizontally overlaps another (prevents roof stacking).
		TArray<FIFWorldCollisionBox> BoxesA;
		TArray<FIFWorldCollisionBox> BoxesB;
		for (int32 i = 0; i < AllStructures.Num(); ++i)
		{
			const AIFStructure* const StructA = AllStructures[i];
			if (!IsValid(StructA) || !StructA->IsStructureAlive())
			{
				continue;
			}
			BoxesA.Reset();
			StructA->GetWorldCollisionBoxes(BoxesA);
			for (int32 j = i + 1; j < AllStructures.Num(); ++j)
			{
				const AIFStructure* const StructB = AllStructures[j];
				if (!IsValid(StructB) || !StructB->IsStructureAlive())
				{
					continue;
				}
				BoxesB.Reset();
				StructB->GetWorldCollisionBoxes(BoxesB);

				bool bOverlaps2D = false;
				for (const FIFWorldCollisionBox& BA : BoxesA)
				{
					for (const FIFWorldCollisionBox& BB : BoxesB)
					{
						if (IFBuildingSnapInternal::DoesWorldBoxOverlap2D(BA, BB, 3.0f))
						{
							bOverlaps2D = true;
							break;
						}
					}
					if (bOverlaps2D)
					{
						break;
					}
				}
				if (!bOverlaps2D)
				{
					continue;
				}

				const FString NameA = StructA->GetName();
				const FString NameB = StructB->GetName();
				const FString PairKey = (NameA < NameB)
					? FString::Printf(TEXT("%s|%s"), *NameA, *NameB)
					: FString::Printf(TEXT("%s|%s"), *NameB, *NameA);
				if (!State.ReportedStackedPairs.Contains(PairKey))
				{
					State.ReportedStackedPairs.Add(PairKey);
					++State.StackedStructureViolationCount;
					const FVector LocA = StructA->GetActorLocation();
					const FVector LocB = StructB->GetActorLocation();
					Test->AddError(FString::Printf(
						TEXT("[IronField Soak][t=%.1fs] Overlapping/stacked structures: '%s' (type=%d, loc=(%.0f,%.0f,%.0f)) and '%s' (type=%d, loc=(%.0f,%.0f,%.0f))"),
						ElapsedSeconds,
						*NameA, static_cast<int32>(StructA->GetStructureType()), LocA.X, LocA.Y, LocA.Z,
						*NameB, static_cast<int32>(StructB->GetStructureType()), LocB.X, LocB.Y, LocB.Z));
				}
			}
		}

		// Check 2: No structure stays at 0% construction progress while unreachable/idle (>= 45s) or past hard starvation cap (>= 90s).
		TMap<uint8, int32> AliveWorkersByTeam;
		TMap<uint8, int32> IdleWorkersByTeam;
		TArray<AIFBaseCharacter*> AllChars;
		Registry->GetAllCharacters(AllChars);
		for (const AIFBaseCharacter* const Char : AllChars)
		{
			const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
			if (IsValid(Unit) && Unit->IsAlive() && Unit->IsWorkerUnit())
			{
				const uint8 TeamRaw = Unit->GetGenericTeamId().GetId();
				AliveWorkersByTeam.FindOrAdd(TeamRaw) += 1;
				const AIFWorkerAIController* const WCtrl = Cast<AIFWorkerAIController>(Unit->GetController());
				if (IsValid(WCtrl) && WCtrl->GetWorkerState() == EIFWorkerAIState::Idle)
				{
					IdleWorkersByTeam.FindOrAdd(TeamRaw) += 1;
				}
			}
		}

		const UNavigationSystemV1* const AuditNavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		const ANavigationData* const AuditNavData = IsValid(AuditNavSys) ? AuditNavSys->GetDefaultNavDataInstance() : nullptr;
		const FSharedConstNavQueryFilter AuditGroundFilter = IsValid(AuditNavData)
			? UNavigationQueryFilter::GetQueryFilter<UIFNavFilter_GroundOnly>(*AuditNavData)
			: nullptr;

		for (AIFStructure* const Struct : AllStructures)
		{
			if (!IsValid(Struct) || !Struct->IsStructureAlive())
			{
				State.ZeroProgressDurationSeconds.Remove(Struct);
				State.ZeroProgressUnreachableOrIdleSeconds.Remove(Struct);
				continue;
			}
			if (Struct->IsUnderConstruction() && Struct->GetConstructionProgress() <= KINDA_SMALL_NUMBER)
			{
				const uint8 TeamRaw = Struct->GetGenericTeamId().GetId();
				if (AliveWorkersByTeam.FindRef(TeamRaw) > 0)
				{
					double& TotalSecs = State.ZeroProgressDurationSeconds.FindOrAdd(Struct);
					TotalSecs += DeltaAuditSeconds;

					const bool bHasIdleWorker = IdleWorkersByTeam.FindRef(TeamRaw) > 0;
					bool bAnyWorkerCanReach = !IsValid(AuditNavSys) || !IsValid(AuditNavData);
					if (!bAnyWorkerCanReach)
					{
						for (const AIFBaseCharacter* const Char : AllChars)
						{
							const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
							if (!IsValid(Unit) || !Unit->IsAlive() || !Unit->IsWorkerUnit() || Unit->GetGenericTeamId().GetId() != TeamRaw)
							{
								continue;
							}
							const FVector WLoc = Unit->GetActorLocation();
							const FVector StandLoc = Struct->GetWorkerStandLocation(Unit);
							FNavLocation NavW, NavS;
							if (AuditNavData->ProjectPoint(WLoc, NavW, FVector(220.f, 220.f, 220.f), AuditGroundFilter)
								&& AuditNavData->ProjectPoint(StandLoc, NavS, FVector(120.f, 120.f, 150.f), AuditGroundFilter)
								&& AuditNavSys->TestPathSync(FPathFindingQuery(nullptr, *AuditNavData, NavW.Location, NavS.Location, AuditGroundFilter), EPathFindingMode::Regular))
							{
								bAnyWorkerCanReach = true;
								break;
							}
						}
					}

					double& IdleOrUnreachSecs = State.ZeroProgressUnreachableOrIdleSeconds.FindOrAdd(Struct);
					if (bHasIdleWorker || !bAnyWorkerCanReach)
					{
						IdleOrUnreachSecs += DeltaAuditSeconds;
					}

					const bool bExceededIdleOrUnreach = IdleOrUnreachSecs >= MaxZeroProgressIdleOrUnreachableSeconds;
					const bool bExceededHardCap = TotalSecs >= MaxZeroProgressTotalSeconds;
					if ((bExceededIdleOrUnreach || bExceededHardCap) && !State.ReportedStuckZeroProgress.Contains(Struct))
					{
						State.ReportedStuckZeroProgress.Add(Struct);
						++State.StuckZeroProgressViolationCount;
						const FVector Loc = Struct->GetActorLocation();
						Test->AddError(FString::Printf(
							TEXT("[IronField Soak][t=%.1fs] Structure '%s' (team=%u, type=%d, loc=(%.0f,%.0f,%.0f)) stuck at 0%% construction progress (total=%.1fs, idleOrUnreach=%.1fs, anyReach=%d, idleWorkers=%d)"),
							ElapsedSeconds,
							*Struct->GetName(),
							TeamRaw,
							static_cast<int32>(Struct->GetStructureType()),
							Loc.X, Loc.Y, Loc.Z,
							TotalSecs,
							IdleOrUnreachSecs,
							bAnyWorkerCanReach ? 1 : 0,
							IdleWorkersByTeam.FindRef(TeamRaw)));

						const FVector Ext = Struct->GetFootprintExtent();
						UE_LOG(LogIronField, Warning, TEXT("[SoakDiag-Stuck] Struct='%s' yaw=%.1f activeWorkers=%d ext=(%.0f,%.0f,%.0f)"),
							*Struct->GetName(), Struct->GetActorRotation().Yaw, Struct->GetActiveWorkerCount(), Ext.X, Ext.Y, Ext.Z);
						for (const AIFBaseCharacter* const Char : AllChars)
						{
							const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
							if (!IsValid(Unit) || !Unit->IsAlive() || !Unit->IsWorkerUnit() || Unit->GetGenericTeamId().GetId() != TeamRaw)
							{
								continue;
							}
							const AIFWorkerAIController* const WCtrl = Cast<AIFWorkerAIController>(Unit->GetController());
							const FVector WLoc = Unit->GetActorLocation();
							const FVector StandLoc = Struct->GetWorkerStandLocation(Unit);
							const float SurfDist = Struct->GetHorizontalSurfaceDistance(StandLoc);
							FNavLocation NavW, NavS;
							const bool bProjW = IsValid(AuditNavData) && AuditNavData->ProjectPoint(WLoc, NavW, FVector(220.f, 220.f, 220.f), AuditGroundFilter);
							const bool bProjS = IsValid(AuditNavData) && AuditNavData->ProjectPoint(StandLoc, NavS, FVector(120.f, 120.f, 150.f), AuditGroundFilter);
							const bool bPath = (bProjW && bProjS && IsValid(AuditNavSys))
								? AuditNavSys->TestPathSync(FPathFindingQuery(nullptr, *AuditNavData, NavW.Location, NavS.Location, AuditGroundFilter), EPathFindingMode::Regular)
								: false;
							UE_LOG(LogIronField, Warning, TEXT("[SoakDiag-Stuck]   Worker='%s' loc=(%.0f,%.0f,%.0f) dist2D=%.0f state=%s assigned='%s' stand=(%.0f,%.0f,%.0f) surfDist=%.0f projW=%d(z=%.0f) projS=%d(z=%.0f) path=%d"),
								*Unit->GetName(),
								WLoc.X, WLoc.Y, WLoc.Z,
								FVector::Dist2D(WLoc, Loc),
								WCtrl ? *WCtrl->GetCurrentAIStateName().ToString() : TEXT("NoCtrl"),
								(WCtrl && IsValid(WCtrl->GetAssignedStructure())) ? *WCtrl->GetAssignedStructure()->GetName() : TEXT("None"),
								StandLoc.X, StandLoc.Y, StandLoc.Z,
								SurfDist,
								bProjW ? 1 : 0, bProjW ? NavW.Location.Z : -9999.f,
								bProjS ? 1 : 0, bProjS ? NavS.Location.Z : -9999.f,
								bPath ? 1 : 0);
						}
					}
				}
			}
			else
			{
				State.ZeroProgressDurationSeconds.Remove(Struct);
				State.ZeroProgressUnreachableOrIdleSeconds.Remove(Struct);
			}
		}
	}

	const TCHAR* GetTeamDisplayName(uint8 TeamId)
	{
		switch (TeamId)
		{
		case IFTeamIds::TeamA: return TEXT("Dawn(0)");
		case IFTeamIds::TeamB: return TEXT("Dusk(1)");
		case IFTeamIds::TeamC: return TEXT("Verdant(2)");
		default:               return TEXT("Other");
		}
	}

	const TCHAR* GetUnitRoleDisplayName(EIFUnitRole Role)
	{
		switch (Role)
		{
		case EIFUnitRole::Melee:        return TEXT("Melee");
		case EIFUnitRole::HeavyMelee:   return TEXT("HeavyMelee");
		case EIFUnitRole::Ranged:       return TEXT("Ranged");
		case EIFUnitRole::Siege:        return TEXT("Siege");
		case EIFUnitRole::Worker:       return TEXT("Worker");
		case EIFUnitRole::BatteringRam: return TEXT("BatteringRam");
		case EIFUnitRole::SiegeTower:   return TEXT("SiegeTower");
		default:                        return TEXT("Unknown");
		}
	}

	FVector ResolveTeamObjectiveLocation(const AIFCommanderAIController* CmdAI, const FIFCommanderSnapshot& Snap)
	{
		FVector ObjLoc = Snap.HomeBaseLocation;
		if (!IsValid(CmdAI))
		{
			return ObjLoc;
		}
		const EIFCommanderIntent Intent = CmdAI->GetCommittedIntent();
		if ((Intent == EIFCommanderIntent::Assault || Intent == EIFCommanderIntent::Siege) && Snap.bHasEnemyBase)
		{
			ObjLoc = Snap.NearestEnemyBaseLocation;
		}
		else if (Intent == EIFCommanderIntent::Expand && !Snap.NeutralTerritories.IsEmpty())
		{
			ObjLoc = Snap.NeutralTerritories[0].FlagLocation;
		}
		else if (Intent == EIFCommanderIntent::Defend && Snap.LocalAttackerCount > 0 && !Snap.PrimaryThreatLocation.IsNearlyZero())
		{
			ObjLoc = Snap.PrimaryThreatLocation;
		}
		return ObjLoc;
	}

	bool IsUnitStagedAtRally(
		const AIFCommanderAIController* CmdAI,
		const AIFUnitCharacter* Unit,
		const FVector& HomeBaseLocation)
	{
		if (!IsValid(CmdAI) || !IsValid(Unit) || !CmdAI->IsUnitRallied(Unit))
		{
			return false;
		}
		const FVector RallyLoc = CmdAI->GetCurrentRallyLocation();
		if (RallyLoc.IsNearlyZero())
		{
			return false;
		}
		const FVector UnitLoc = Unit->GetActorLocation();
		const bool bNearRally = FVector::Dist2D(UnitLoc, RallyLoc) <= RallyValidRadiusCm;
		const bool bClearOfKeep = HomeBaseLocation.IsNearlyZero()
			|| FVector::Dist2D(UnitLoc, HomeBaseLocation) >= 450.f;
		return bNearRally && bClearOfKeep;
	}

	void LogSoakSnapshot(
		FAutomationTestBase* Test,
		UWorld* World,
		double ElapsedSeconds,
		const TCHAR* Tag,
		TMap<uint8, FTeamPeakStats>& PeakStats)
	{
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
		const AIFGameState* const GameState = World->GetGameState<AIFGameState>();
		if (!IsValid(Registry))
		{
			return;
		}

		const uint8 Teams[] = { IFTeamIds::TeamA, IFTeamIds::TeamB, IFTeamIds::TeamC };
		for (const uint8 TeamRaw : Teams)
		{
			const FGenericTeamId TeamId(TeamRaw);
			const AIFCommanderAIController* const CmdAI = Registry->FindCommanderControllerForTeam(TeamId);
			const bool bHasCmdAI = IsValid(CmdAI);
			FTeamPeakStats& Peaks = PeakStats.FindOrAdd(TeamRaw);
			if (bHasCmdAI)
			{
				Peaks.bHasCommanderController = true;
			}

			FIFCommanderSnapshot Snap;
			FIFCommanderSnapshotBuilder::BuildSnapshot(World, TeamId, nullptr, 0.0, 0.f, Snap);
			const FVector ObjLoc = ResolveTeamObjectiveLocation(CmdAI, Snap);

			TArray<AIFBaseCharacter*> Chars;
			Registry->GetCharactersForTeam(TeamId, Chars);
			int32 LivingCombat = 0;
			int32 LivingWorkers = 0;
			int32 StuckIdle = 0;
			int32 CountIdle = 0;
			int32 CountMove = 0;
			int32 CountEngage = 0;
			int32 CountFollow = 0;
			int32 CountRetreat = 0;
			TArray<FVector> MovingLocations;

			for (const AIFBaseCharacter* const Char : Chars)
			{
				const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
				if (!IsValid(Unit) || !Unit->IsAlive())
				{
					continue;
				}
				if (Unit->IsWorkerUnit())
				{
					++LivingWorkers;
					continue;
				}
				++LivingCombat;
				if (const AIFUnitAIController* const UnitAI = Cast<AIFUnitAIController>(Unit->GetController()))
				{
					switch (UnitAI->GetUnitAIState())
					{
					case EIFUnitAIState::Idle:
						++CountIdle;
						break;
					case EIFUnitAIState::Moving:
						++CountMove;
						MovingLocations.Add(Unit->GetActorLocation());
						break;
					case EIFUnitAIState::Engaging:
						++CountEngage;
						break;
					case EIFUnitAIState::Following:
						++CountFollow;
						break;
					case EIFUnitAIState::Returning:
						++CountRetreat;
						break;
					default:
						break;
					}

					if (UnitAI->GetFSMState() == EIFUnitFSMState::IdleGuard
						&& !IsValid(Unit->GetAssignedSiegeCrew())
						&& !IsUnitStagedAtRally(CmdAI, Unit, Snap.HomeBaseLocation)
						&& !ObjLoc.IsNearlyZero()
						&& FVector::Dist2D(Unit->GetActorLocation(), ObjLoc) > StuckIdleDistanceCm)
					{
						++StuckIdle;
					}
				}
			}

			float SpreadAvgCm = 0.f;
			float SpreadMaxCm = 0.f;
			if (MovingLocations.Num() >= 2)
			{
				FVector Centroid = FVector::ZeroVector;
				for (const FVector& Loc : MovingLocations)
				{
					Centroid += Loc;
				}
				Centroid /= static_cast<float>(MovingLocations.Num());

				float SumDist = 0.f;
				for (const FVector& Loc : MovingLocations)
				{
					const float Dist = FVector::Dist2D(Loc, Centroid);
					SumDist += Dist;
					SpreadMaxCm = FMath::Max(SpreadMaxCm, Dist);
				}
				SpreadAvgCm = SumDist / static_cast<float>(MovingLocations.Num());
				Peaks.SpreadSamples++;
				Peaks.SumSpreadAvgCm += SpreadAvgCm;
				Peaks.PeakSpreadMaxCm = FMath::Max(Peaks.PeakSpreadMaxCm, SpreadMaxCm);
			}

			const int32 RalliedCount = bHasCmdAI ? CmdAI->GetRalliedUnitCount() : 0;
			const int32 DispatchedMainCount = bHasCmdAI ? CmdAI->GetDispatchedMainUnitCount() : 0;
			Peaks.PeakRallied = FMath::Max(Peaks.PeakRallied, RalliedCount);
			Peaks.PeakDispatchedMain = FMath::Max(Peaks.PeakDispatchedMain, DispatchedMainCount);

			float HeroKeepDistCm = -1.f;
			float HeroSpeedCmPerSec = 0.f;
			const APawn* const HeroPawn = bHasCmdAI ? CmdAI->GetPawn() : nullptr;
			if (IsValid(HeroPawn))
			{
				if (!Snap.HomeBaseLocation.IsNearlyZero())
				{
					HeroKeepDistCm = FVector::Dist2D(HeroPawn->GetActorLocation(), Snap.HomeBaseLocation);
				}
				HeroSpeedCmPerSec = HeroPawn->GetVelocity().Size2D();
			}
			else if (Snap.bHeroAlive && !Snap.HomeBaseLocation.IsNearlyZero())
			{
				HeroKeepDistCm = FVector::Dist2D(Snap.HeroLocation, Snap.HomeBaseLocation);
			}
			Peaks.LastHeroKeepDistCm = HeroKeepDistCm;
			Peaks.LastHeroSpeedCmPerSec = HeroSpeedCmPerSec;
			if (HeroKeepDistCm >= 0.f && HeroKeepDistCm < 500.f && HeroSpeedCmPerSec < 15.f)
			{
				++Peaks.HeroWedgedNearKeepSamples;
			}

			const int32 EcoTotal = Snap.FarmCount + Snap.SupplyBayCount + Snap.PowerExtractorCount;
			Peaks.MaxBarracks = FMath::Max(Peaks.MaxBarracks, Snap.BarracksCount);
			Peaks.MaxEconomyStructures = FMath::Max(Peaks.MaxEconomyStructures, EcoTotal);
			Peaks.LastStuckIdle = StuckIdle;

			const FIFResourceBundle Bal = IsValid(Economy) ? Economy->GetTeamBalances(TeamRaw) : FIFResourceBundle();
			const int32 OwnedTerr = IsValid(GameState) ? GameState->CountTerritoriesOwnedByTeam(TeamId) : Snap.OwnedTerritories.Num();
			const TCHAR* const IntentStr = bHasCmdAI
				? FIFCommanderUtilityBrain::IntentToString(CmdAI->GetCommittedIntent())
				: TEXT("NoCmd");

			Test->AddInfo(FString::Printf(
				TEXT("[IronField Soak][%s][t=%.1fs] %s Intent=%s Res(S:%d P:%d F:%d) Terr=%d Units(C:%d W:%d StuckIdle:%d) FSM(Idle:%d Move:%d Engage:%d Follow:%d Retreat:%d) Wave(Rallied:%d DispatchedMain:%d) Spread(Avg:%.0fcm Max:%.0fcm) Hero(KeepDist:%.0fcm Speed:%.0fcm/s) Structs(Keep:%d Bar:%d Farm:%d Sup:%d Pow:%d Gate:%d Twr:%d Wall:%d St:%d UC:%d)"),
				Tag,
				ElapsedSeconds,
				GetTeamDisplayName(TeamRaw),
				IntentStr,
				Bal.Supplies,
				Bal.Power,
				Bal.Food,
				OwnedTerr,
				LivingCombat,
				LivingWorkers,
				StuckIdle,
				CountIdle,
				CountMove,
				CountEngage,
				CountFollow,
				CountRetreat,
				RalliedCount,
				DispatchedMainCount,
				SpreadAvgCm,
				SpreadMaxCm,
				HeroKeepDistCm,
				HeroSpeedCmPerSec,
				Snap.KeepCount,
				Snap.BarracksCount,
				Snap.FarmCount,
				Snap.SupplyBayCount,
				Snap.PowerExtractorCount,
				Snap.GateCount,
				Snap.GuardTowerCount,
				Snap.WallCount,
				Snap.WallStairsCount,
				Snap.UnderConstructionCount));
		}
	}

	void LogDiagnosticSummary(
		FAutomationTestBase* Test,
		UWorld* World,
		double ElapsedSeconds,
		const TCHAR* Tag,
		const TMap<uint8, FTeamPeakStats>& PeakStats)
	{
		const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
		const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
		const AIFGameState* const GameState = World->GetGameState<AIFGameState>();
		if (!IsValid(Registry))
		{
			return;
		}

		Test->AddInfo(FString::Printf(
			TEXT("[IronField Soak] ==================== DIAGNOSTIC SUMMARY (%s @ t=%.1fs) ===================="),
			Tag,
			ElapsedSeconds));

		const uint8 Teams[] = { IFTeamIds::TeamA, IFTeamIds::TeamB, IFTeamIds::TeamC };

		// (a) Stuck / stalled combat units per team
		for (const uint8 TeamRaw : Teams)
		{
			const FGenericTeamId TeamId(TeamRaw);
			const AIFCommanderAIController* const CmdAI = Registry->FindCommanderControllerForTeam(TeamId);
			const bool bHasCmdAI = IsValid(CmdAI);

			FIFCommanderSnapshot Snap;
			FIFCommanderSnapshotBuilder::BuildSnapshot(World, TeamId, nullptr, 0.0, 0.f, Snap);
			const FVector ObjLoc = ResolveTeamObjectiveLocation(CmdAI, Snap);
			const FVector RallyLoc = bHasCmdAI ? CmdAI->GetCurrentRallyLocation() : FVector::ZeroVector;

			TArray<AIFBaseCharacter*> Chars;
			Registry->GetCharactersForTeam(TeamId, Chars);

			int32 StalledCount = 0;
			for (const AIFBaseCharacter* const Char : Chars)
			{
				const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
				if (!IsValid(Unit) || !Unit->IsAlive() || Unit->IsWorkerUnit() || IsValid(Unit->GetAssignedSiegeCrew()))
				{
					continue;
				}
				const AIFUnitAIController* const UnitAI = Cast<AIFUnitAIController>(Unit->GetController());
				if (!IsValid(UnitAI))
				{
					continue;
				}

				const FVector UnitLoc = Unit->GetActorLocation();
				const float DistToObj = !ObjLoc.IsNearlyZero() ? FVector::Dist2D(UnitLoc, ObjLoc) : -1.f;
				const float DistToKeep = !Snap.HomeBaseLocation.IsNearlyZero() ? FVector::Dist2D(UnitLoc, Snap.HomeBaseLocation) : -1.f;
				const bool bRallied = bHasCmdAI && CmdAI->IsUnitRallied(Unit);
				const bool bDispatchedMain = bHasCmdAI && CmdAI->IsUnitDispatchedMain(Unit);
				const bool bStagedAtRally = IsUnitStagedAtRally(CmdAI, Unit, Snap.HomeBaseLocation);
				const float Speed2D = Unit->GetVelocity().Size2D();

				const bool bStuckIdle = (UnitAI->GetFSMState() == EIFUnitFSMState::IdleGuard)
					&& !bStagedAtRally
					&& !ObjLoc.IsNearlyZero()
					&& (DistToObj > StuckIdleDistanceCm);
				const bool bWedgedMovingNearKeep = (UnitAI->GetFSMState() == EIFUnitFSMState::MoveToSlot)
					&& (DistToKeep >= 0.f && DistToKeep < KeepBlockedRadiusCm)
					&& (Speed2D < 15.f);

				if (!bStuckIdle && !bWedgedMovingNearKeep)
				{
					continue;
				}

				const TCHAR* LikelyCause = TEXT("FarFromObjective");
				if (DistToKeep >= 0.f && DistToKeep < KeepBlockedRadiusCm)
				{
					LikelyCause = TEXT("BlockedNearKeep");
				}
				else if (!bHasCmdAI)
				{
					LikelyCause = TEXT("NoCommanderAI");
				}
				else if (bRallied && !RallyLoc.IsNearlyZero() && FVector::Dist2D(UnitLoc, RallyLoc) > RallyValidRadiusCm)
				{
					LikelyCause = TEXT("RallyPathStalled");
				}
				else if (!bDispatchedMain && !bRallied)
				{
					LikelyCause = TEXT("UnassignedIdle");
				}

				++StalledCount;
				Test->AddInfo(FString::Printf(
					TEXT("[IronField Soak][DIAG][Unit] %s STALLED Name=%s Role=%s FSMState=%s DistToObjective=%.0fcm DistToHomeKeep=%.0fcm LikelyCause=%s"),
					GetTeamDisplayName(TeamRaw),
					*Unit->GetName(),
					GetUnitRoleDisplayName(Unit->GetUnitRole()),
					*UnitAI->GetCurrentAIStateName().ToString(),
					DistToObj,
					DistToKeep,
					LikelyCause));
			}

			if (StalledCount == 0)
			{
				Test->AddInfo(FString::Printf(
					TEXT("[IronField Soak][DIAG][Unit] %s: 0 stuck/stalled combat units."),
					GetTeamDisplayName(TeamRaw)));
			}
		}

		// (b) Wave / cohesion verdict per team
		for (const uint8 TeamRaw : Teams)
		{
			const FTeamPeakStats* const Peaks = PeakStats.Find(TeamRaw);
			if (!Peaks || !Peaks->bHasCommanderController)
			{
				Test->AddInfo(FString::Printf(
					TEXT("[IronField Soak][DIAG][WaveCohesion] %s Verdict=SKIP (No Commander AI)"),
					GetTeamDisplayName(TeamRaw)));
				continue;
			}

			const double AvgSpreadCm = (Peaks->SpreadSamples > 0)
				? (Peaks->SumSpreadAvgCm / static_cast<double>(Peaks->SpreadSamples))
				: 0.0;
			const TCHAR* CohesionVerdict = TEXT("COHESIVE");
			if (Peaks->LastStuckIdle > MaxAllowedFinalStuckIdle)
			{
				CohesionVerdict = TEXT("STALLED_UNITS");
			}
			else if (Peaks->SpreadSamples > 0 && AvgSpreadCm > 1600.0)
			{
				CohesionVerdict = TEXT("SCATTERED");
			}
			else if (Peaks->SpreadSamples > 0 && AvgSpreadCm > 800.0)
			{
				CohesionVerdict = TEXT("MODERATE_SPREAD");
			}

			const FString HeroVerdict = (Peaks->HeroWedgedNearKeepSamples == 0)
				? TEXT("ClearOfKeep")
				: FString::Printf(TEXT("WedgedNearKeep(%d)"), Peaks->HeroWedgedNearKeepSamples);

			Test->AddInfo(FString::Printf(
				TEXT("[IronField Soak][DIAG][WaveCohesion] %s Verdict=%s PeakRallied=%d PeakDispatchedMain=%d MovingSpreadAvg=%.0fcm PeakSpreadMax=%.0fcm FinalStuckIdle=%d HeroStaging=%s (LastKeepDist=%.0fcm Speed=%.0fcm/s)"),
				GetTeamDisplayName(TeamRaw),
				CohesionVerdict,
				Peaks->PeakRallied,
				Peaks->PeakDispatchedMain,
				AvgSpreadCm,
				Peaks->PeakSpreadMaxCm,
				Peaks->LastStuckIdle,
				*HeroVerdict,
				Peaks->LastHeroKeepDistCm,
				Peaks->LastHeroSpeedCmPerSec));
		}

		// (c) Structure / economy verdict per team
		for (const uint8 TeamRaw : Teams)
		{
			const FGenericTeamId TeamId(TeamRaw);
			const FTeamPeakStats* const Peaks = PeakStats.Find(TeamRaw);
			FIFCommanderSnapshot Snap;
			FIFCommanderSnapshotBuilder::BuildSnapshot(World, TeamId, nullptr, 0.0, 0.f, Snap);
			const FIFResourceBundle Bal = IsValid(Economy) ? Economy->GetTeamBalances(TeamRaw) : FIFResourceBundle();
			const int32 OwnedTerr = IsValid(GameState) ? GameState->CountTerritoriesOwnedByTeam(TeamId) : Snap.OwnedTerritories.Num();

			const int32 PeakBar = Peaks ? Peaks->MaxBarracks : Snap.BarracksCount;
			const int32 PeakEco = Peaks ? Peaks->MaxEconomyStructures : (Snap.FarmCount + Snap.SupplyBayCount + Snap.PowerExtractorCount);

			const TCHAR* EcoVerdict = TEXT("HEALTHY");
			if (!Peaks || !Peaks->bHasCommanderController)
			{
				EcoVerdict = TEXT("NO_CMD_AI");
			}
			else if (Snap.KeepCount == 0)
			{
				EcoVerdict = TEXT("KEEP_LOST");
			}
			else if (PeakBar < 1 || PeakEco < 1)
			{
				EcoVerdict = TEXT("DEFICIENT_BUILD");
			}

			Test->AddInfo(FString::Printf(
				TEXT("[IronField Soak][DIAG][Economy] %s Verdict=%s PeakBarracks=%d PeakEco=%d FinalStructs(Keep:%d Bar:%d Farm:%d Sup:%d Pow:%d Def:%d UC:%d) Res(S:%d P:%d F:%d) Terr=%d"),
				GetTeamDisplayName(TeamRaw),
				EcoVerdict,
				PeakBar,
				PeakEco,
				Snap.KeepCount,
				Snap.BarracksCount,
				Snap.FarmCount,
				Snap.SupplyBayCount,
				Snap.PowerExtractorCount,
				Snap.DefenseStructureCount,
				Snap.UnderConstructionCount,
				Bal.Supplies,
				Bal.Power,
				Bal.Food,
				OwnedTerr));
		}

		Test->AddInfo(TEXT("[IronField Soak] =========================================================================="));
	}

	DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(
		FWaitAndRunSoakCommand,
		FAutomationTestBase*,
		Test,
		TSharedPtr<FSoakState>,
		State);

	bool FWaitAndRunSoakCommand::Update()
	{
		if (!Test || !State.IsValid())
		{
			return true;
		}

		UWorld* const World = AutomationCommon::GetAnyGameWorld();
		if (!IsValid(World))
		{
			const double NowPlatform = FPlatformTime::Seconds();
			if (State->WaitStartPlatformSeconds < 0.0)
			{
				State->WaitStartPlatformSeconds = NowPlatform;
			}
			if ((NowPlatform - State->WaitStartPlatformSeconds) > StartupTimeoutSeconds)
			{
				Test->TestTrue(TEXT("Game world started within timeout"), false);
				return true;
			}
			return false;
		}

		const double NowWorld = World->GetTimeSeconds();
		if (State->StartWorldSeconds < 0.0)
		{
			State->StartWorldSeconds = NowWorld;
			State->NextLogWorldSeconds = SummaryIntervalSeconds;
			State->NextAuditWorldSeconds = ConstructionAuditIntervalSeconds;
			State->LastAuditWorldSeconds = 0.0;
			LogSoakSnapshot(Test, World, 0.0, TEXT("Start"), State->PeakStats);
			return false;
		}

		const double Elapsed = NowWorld - State->StartWorldSeconds;
		if (Elapsed >= State->NextAuditWorldSeconds)
		{
			const double DeltaAudit = FMath::Max(0.0, Elapsed - State->LastAuditWorldSeconds);
			State->LastAuditWorldSeconds = Elapsed;
			AuditStructuresForPlacementAndProgress(Test, World, Elapsed, DeltaAudit, *State);
			while (State->NextAuditWorldSeconds <= Elapsed)
			{
				State->NextAuditWorldSeconds += ConstructionAuditIntervalSeconds;
			}
		}
		if (Elapsed >= State->NextLogWorldSeconds && Elapsed < SoakDurationSeconds)
		{
			LogSoakSnapshot(Test, World, Elapsed, TEXT("Tick"), State->PeakStats);
			while (State->NextLogWorldSeconds <= Elapsed)
			{
				State->NextLogWorldSeconds += SummaryIntervalSeconds;
			}
		}

		const AIFGameState* const GameState = World->GetGameState<AIFGameState>();
		const bool bMatchEnded = IsValid(GameState) && (GameState->GetMatchResult() != EIFGameResult::None);
		if (!bMatchEnded && Elapsed < SoakDurationSeconds)
		{
			return false;
		}

		if (!State->bLoggedCompletion)
		{
			State->bLoggedCompletion = true;
			const double FinalDeltaAudit = FMath::Max(0.0, Elapsed - State->LastAuditWorldSeconds);
			State->LastAuditWorldSeconds = Elapsed;
			AuditStructuresForPlacementAndProgress(Test, World, Elapsed, FinalDeltaAudit, *State);
			const TCHAR* const FinalTag = bMatchEnded ? TEXT("MatchEnd") : TEXT("Final");
			LogSoakSnapshot(Test, World, Elapsed, FinalTag, State->PeakStats);
			LogDiagnosticSummary(Test, World, Elapsed, FinalTag, State->PeakStats);

			Test->TestTrue(TEXT("Soak completed with valid game world"), IsValid(World));
			Test->TestEqual(TEXT("No structure built on top of another structure"), State->StackedStructureViolationCount, 0);
			Test->TestEqual(TEXT("No structure stuck at 0% construction progress (45s idle/unreachable or 90s total)"), State->StuckZeroProgressViolationCount, 0);

			const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
			Test->TestTrue(TEXT("CombatantRegistry subsystem valid"), IsValid(Registry));

			int32 CheckedCommanderTeams = 0;
			for (const TPair<uint8, FTeamPeakStats>& Pair : State->PeakStats)
			{
				if (!Pair.Value.bHasCommanderController)
				{
					continue;
				}
				++CheckedCommanderTeams;
				Test->TestTrue(
					FString::Printf(TEXT("%s built at least 1 Barracks (peak=%d)"), GetTeamDisplayName(Pair.Key), Pair.Value.MaxBarracks),
					Pair.Value.MaxBarracks >= 1);
				Test->TestTrue(
					FString::Printf(TEXT("%s built at least 1 Economy structure (peak=%d)"), GetTeamDisplayName(Pair.Key), Pair.Value.MaxEconomyStructures),
					Pair.Value.MaxEconomyStructures >= 1);
				Test->TestTrue(
					FString::Printf(TEXT("%s final StuckIdle <= %d (actual=%d)"), GetTeamDisplayName(Pair.Key), MaxAllowedFinalStuckIdle, Pair.Value.LastStuckIdle),
					Pair.Value.LastStuckIdle <= MaxAllowedFinalStuckIdle);
			}
			Test->TestTrue(TEXT("At least 2 Commander teams participated in soak"), CheckedCommanderTeams >= 2);

			if (IsValid(Registry))
			{
				TArray<AIFStructure*> AllStructures;
				TArray<AIFEconomyBonusZone*> BonusZones;
				Registry->GetAllStructures(AllStructures);
				Registry->GetBonusZones(BonusZones);

				bool bAnyKeepNearBonusZone = false;
				for (const AIFStructure* const Struct : AllStructures)
				{
					if (!IsValid(Struct) || !Struct->IsStructureAlive() || !Struct->IsKeep())
					{
						continue;
					}
					for (const AIFEconomyBonusZone* const Zone : BonusZones)
					{
						if (!IsValid(Zone))
						{
							continue;
						}
						const float Dist = FVector::Dist2D(Struct->GetActorLocation(), Zone->GetActorLocation());
						if (Dist < KeepBonusZoneMinDistCm)
						{
							bAnyKeepNearBonusZone = true;
							Test->AddError(FString::Printf(
								TEXT("[IronField Soak] Keep '%s' is %.1f cm from BonusZone '%s' (< %.0f cm)"),
								*Struct->GetName(),
								Dist,
								*Zone->GetName(),
								KeepBonusZoneMinDistCm));
						}
					}
				}
				Test->TestTrue(TEXT("No Keep within 400 cm of any BonusZone"), !bAnyKeepNearBonusZone);
			}
		}

		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FIFAIMatchSoakTest,
	"IronField.AI.MatchSoak",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FIFAIMatchSoakTest::RunTest(const FString& Parameters)
{
	FString DefaultMap;
	if (GConfig == nullptr
		|| !GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameDefaultMap"), DefaultMap, GEngineIni)
		|| DefaultMap.IsEmpty())
	{
		AddError(TEXT("[IronField Soak] Could not read GameDefaultMap from Engine ini."));
		return false;
	}

	// Strip trailing object suffix (e.g. ".MainLevel") for AutomationOpenMap package loading.
	FString MapPackage = DefaultMap;
	int32 DotIndex = INDEX_NONE;
	if (MapPackage.FindLastChar(TEXT('.'), DotIndex))
	{
		MapPackage.LeftInline(DotIndex);
	}

	AddInfo(FString::Printf(TEXT("[IronField Soak] Opening GameDefaultMap: %s (duration %.0fs)"), *MapPackage, IFAIMatchSoakInternal::SoakDurationSeconds));
	if (!AutomationOpenMap(MapPackage))
	{
		AddError(FString::Printf(TEXT("[IronField Soak] AutomationOpenMap failed for %s"), *MapPackage));
		return false;
	}

	TSharedPtr<IFAIMatchSoakInternal::FSoakState> State = MakeShared<IFAIMatchSoakInternal::FSoakState>();
	ADD_LATENT_AUTOMATION_COMMAND(IFAIMatchSoakInternal::FWaitAndRunSoakCommand(this, State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FIFMarqueeMathTest,
	"IronField.Tactical.MarqueeMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FIFMarqueeMathTest::RunTest(const FString& Parameters)
{
	const FVector2D StartPixel(200.0, 150.0);
	const FVector2D EndPixel(650.0, 450.0);
	const float Scales[] = { 1.0f, 1.25f, 1.5f };

	for (const float Scale : Scales)
	{
		const FVector2D LocalStart = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(StartPixel, Scale);
		const FVector2D LocalEnd = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(EndPixel, Scale);

		const FVector2D ExpectedStart = StartPixel / Scale;
		const FVector2D ExpectedEnd = EndPixel / Scale;
		TestTrue(
			FString::Printf(TEXT("Scale %.2fx start local matches expected"), Scale),
			LocalStart.Equals(ExpectedStart, 0.01));
		TestTrue(
			FString::Printf(TEXT("Scale %.2fx end local matches expected"), Scale),
			LocalEnd.Equals(ExpectedEnd, 0.01));

		const FVector2D RevStart = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(EndPixel, Scale);
		const FVector2D RevEnd = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(StartPixel, Scale);
		const float MinX = FMath::Min(RevStart.X, RevEnd.X);
		const float MinY = FMath::Min(RevStart.Y, RevEnd.Y);
		const float Width = FMath::Abs(RevEnd.X - RevStart.X);
		const float Height = FMath::Abs(RevEnd.Y - RevStart.Y);

		TestEqual(FString::Printf(TEXT("Scale %.2fx MinX"), Scale), MinX, static_cast<float>(ExpectedStart.X), 0.01f);
		TestEqual(FString::Printf(TEXT("Scale %.2fx MinY"), Scale), MinY, static_cast<float>(ExpectedStart.Y), 0.01f);
		TestEqual(FString::Printf(TEXT("Scale %.2fx Width"), Scale), Width, static_cast<float>(ExpectedEnd.X - ExpectedStart.X), 0.01f);
		TestEqual(FString::Printf(TEXT("Scale %.2fx Height"), Scale), Height, static_cast<float>(ExpectedEnd.Y - ExpectedStart.Y), 0.01f);
	}

	// Verify degenerate viewport scale clamps safely without NaN/Inf
	const FVector2D ClampedZero = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(StartPixel, 0.0f);
	const FVector2D ClampedNeg = UIFTacticalHUDWidget::ViewportPixelToWidgetLocal(StartPixel, -2.0f);
	TestTrue(TEXT("Zero scale clamps to 0.01f"), ClampedZero.Equals(StartPixel / 0.01, 0.01));
	TestTrue(TEXT("Negative scale clamps to 0.01f"), ClampedNeg.Equals(StartPixel / 0.01, 0.01));

	AddInfo(TEXT("[IronField Soak][MarqueeMath] Verified viewport-pixel-to-local DPI scaling across 1.0x, 1.25x, 1.5x, and clamped edge cases."));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
