#include "AI/Commander/IFCommanderStrategy.h"

#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"

namespace
{
	FVector ComputeKeepRallyPoint(const FIFCommanderBattlefieldSnapshot& Snapshot)
	{
		const AIFTerritory* const FriendlyHome = Snapshot.PrimaryFriendlyKeepTerritory.Get();
		const AIFStructure* const FriendlyKeep = Snapshot.PrimaryFriendlyKeep.Get();

		const FVector Anchor = IsValid(FriendlyKeep)
			? FriendlyKeep->GetActorLocation()
			: (IsValid(FriendlyHome) ? FriendlyHome->GetActorLocation() : Snapshot.ArmyCentroid);

		FVector ForwardDir = (FVector::ZeroVector - Anchor).GetSafeNormal2D();
		if (ForwardDir.IsNearlyZero())
		{
			ForwardDir = FVector(-1.f, 0.f, 0.f);
		}
		return Anchor + ForwardDir * 440.f;
	}

	bool TryBuildCandidate(
		EIFCommanderStrategicPlan PlanType,
		const FIFCommanderBattlefieldSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		FIFCommanderStrategicPlan& OutPlan)
	{
		OutPlan.Reset();
		OutPlan.Type = PlanType;

		switch (PlanType)
		{
		case EIFCommanderStrategicPlan::DefendKeep:
		{
			AIFTerritory* const Terr = Snapshot.ThreatenedKeepTerritory.Get();
			if (!IsValid(Terr))
			{
				return false;
			}
			const bool bActiveThreat = Snapshot.bKeepRecentlyDamaged
				|| Snapshot.bKeepFlagThreatened
				|| Snapshot.KeepInvaderCount > 0;
			if (!bActiveThreat)
			{
				return false;
			}

			OutPlan.TargetTerritory = Terr;
			if (AIFBaseCharacter* const Invader = Snapshot.NearestKeepInvader.Get(); IsValid(Invader) && Invader->IsAlive())
			{
				OutPlan.TargetActor = Invader;
				OutPlan.ObjectiveLocation = Invader->GetActorLocation();
			}
			else
			{
				OutPlan.ObjectiveLocation = ComputeKeepRallyPoint(Snapshot);
			}

			OutPlan.Score = 2.0f
				+ (Snapshot.bKeepRecentlyDamaged ? 0.35f : 0.f)
				+ (Snapshot.bKeepFlagThreatened ? 0.25f : 0.f)
				+ static_cast<float>(FMath::Min(Snapshot.KeepInvaderCount, 6)) * 0.05f;
			return true;
		}

		case EIFCommanderStrategicPlan::DefendTerritory:
		{
			AIFTerritory* const Terr = Snapshot.ThreatenedNonKeepTerritory.Get();
			if (!IsValid(Terr))
			{
				return false;
			}
			if (!Snapshot.bNonKeepFlagThreatened && Snapshot.TerritoryInvaderCount <= 0)
			{
				return false;
			}

			OutPlan.TargetTerritory = Terr;
			if (AIFBaseCharacter* const Invader = Snapshot.NearestTerritoryInvader.Get(); IsValid(Invader) && Invader->IsAlive())
			{
				OutPlan.TargetActor = Invader;
				OutPlan.ObjectiveLocation = Invader->GetActorLocation();
			}
			else
			{
				OutPlan.ObjectiveLocation = Terr->GetFlagWorldLocation();
			}

			OutPlan.Score = 1.45f
				+ (Snapshot.bNonKeepFlagThreatened ? 0.30f : 0.f)
				+ static_cast<float>(FMath::Min(Snapshot.TerritoryInvaderCount, 6)) * 0.04f;
			return true;
		}

		case EIFCommanderStrategicPlan::Regroup:
		{
			if (Snapshot.bInOpeningPhase)
			{
				OutPlan.TargetTerritory = Snapshot.PrimaryFriendlyKeepTerritory;
				OutPlan.ObjectiveLocation = ComputeKeepRallyPoint(Snapshot);
				OutPlan.Score = 1.10f;
				return true;
			}

			const int32 FriendlyCount = Snapshot.AliveFriendlyUnits.Num();
			const int32 EnemyCount = Snapshot.AliveEnemyCombatants.Num();
			const bool bScattered = Snapshot.LocalEnemyThreatCount == 0
				&& FriendlyCount >= 2
				&& Snapshot.ArmyAverageSpreadCm > Config.RegroupSpreadThresholdCm;
			const bool bOutnumbered = Snapshot.LocalEnemyThreatCount == 0
				&& Snapshot.PrimaryFriendlyKeepTerritory.IsValid()
				&& EnemyCount > 0
				&& static_cast<float>(FriendlyCount) < static_cast<float>(EnemyCount) * Config.OutnumberedRegroupRatio;

			if (!bScattered && !bOutnumbered)
			{
				return false;
			}

			if (bOutnumbered)
			{
				OutPlan.TargetTerritory = Snapshot.PrimaryFriendlyKeepTerritory;
				OutPlan.ObjectiveLocation = ComputeKeepRallyPoint(Snapshot);
				OutPlan.Score = 0.72f;
			}
			else
			{
				OutPlan.ObjectiveLocation = Snapshot.ArmyCentroid;
				OutPlan.Score = 0.78f;
			}
			return true;
		}

		case EIFCommanderStrategicPlan::CaptureTerritory:
		{
			AIFTerritory* TargetTerr = Snapshot.BestNeutralTerritory.Get();
			float DistCm = Snapshot.BestNeutralDistCm;
			float BaseScore = 0.90f;

			if (!IsValid(TargetTerr))
			{
				TargetTerr = Snapshot.BestUnfortifiedEnemyTerritory.Get();
				DistCm = Snapshot.BestUnfortifiedEnemyDistCm;
				BaseScore = 0.84f;
			}

			if (!IsValid(TargetTerr))
			{
				return false;
			}

			OutPlan.TargetTerritory = TargetTerr;
			OutPlan.ObjectiveLocation = TargetTerr->GetFlagWorldLocation();
			const float DistPenalty = FMath::Clamp(DistCm / 12000.f, 0.f, 0.20f);
			OutPlan.Score = BaseScore - DistPenalty + FMath::Clamp(Snapshot.EconomicExpansionBonus, 0.f, 0.20f);
			return true;
		}

		case EIFCommanderStrategicPlan::EngageArmy:
		{
			AIFBaseCharacter* const Threat = Snapshot.NearestLocalEnemyThreat.Get();
			if (!IsValid(Threat) || !Threat->IsAlive())
			{
				return false;
			}

			const float SafeRadius = FMath::Max(Config.ThreatEngageRadiusCm, 100.f);
			const float ProximityAlpha = FMath::Clamp(1.f - (Snapshot.NearestLocalEnemyThreatDistCm / SafeRadius), 0.f, 1.f);
			const float ForceRatio = (Snapshot.LocalEnemyThreatCount > 0)
				? static_cast<float>(Snapshot.AliveFriendlyUnits.Num()) / static_cast<float>(Snapshot.LocalEnemyThreatCount)
				: 1.5f;
			const float ForceBonus = FMath::Clamp((ForceRatio - 1.f) * 0.15f, -0.15f, 0.15f);

			OutPlan.TargetActor = Threat;
			OutPlan.ObjectiveLocation = Threat->GetActorLocation();
			OutPlan.Score = 0.78f + (ProximityAlpha * 0.25f) + ForceBonus;
			return true;
		}

		case EIFCommanderStrategicPlan::AttackKeep:
		{
			AIFTerritory* const EnemyTerr = Snapshot.BestEnemyKeepTerritory.Get();
			AIFStructure* const EnemyKeep = Snapshot.BestEnemyKeep.Get();
			if (!IsValid(EnemyTerr) || !IsValid(EnemyKeep) || !EnemyKeep->IsStructureAlive())
			{
				return false;
			}

			const bool bNeutralRemaining = Snapshot.BestNeutralTerritory.IsValid();
			if (bNeutralRemaining
				&& (Snapshot.BestEnemyKeepDistCm > Config.SiegeKeepOpportunityRadiusCm || Snapshot.LocalEnemyThreatCount > 0))
			{
				return false;
			}

			OutPlan.TargetTerritory = EnemyTerr;
			OutPlan.TargetActor = EnemyKeep;
			OutPlan.ObjectiveLocation = EnemyKeep->GetActorLocation();
			const float DistPenalty = FMath::Clamp(Snapshot.BestEnemyKeepDistCm / 15000.f, 0.f, 0.15f);
			OutPlan.Score = (bNeutralRemaining ? 0.70f : 0.86f) - DistPenalty;
			return true;
		}

		default:
			return false;
		}
	}
}

const TCHAR* FIFCommanderStrategicEvaluator::PlanToString(EIFCommanderStrategicPlan PlanType)
{
	switch (PlanType)
	{
	case EIFCommanderStrategicPlan::DefendKeep: return TEXT("DefendKeep");
	case EIFCommanderStrategicPlan::DefendTerritory: return TEXT("DefendTerritory");
	case EIFCommanderStrategicPlan::Regroup: return TEXT("Regroup");
	case EIFCommanderStrategicPlan::CaptureTerritory: return TEXT("CaptureTerritory");
	case EIFCommanderStrategicPlan::EngageArmy: return TEXT("EngageArmy");
	case EIFCommanderStrategicPlan::AttackKeep: return TEXT("AttackKeep");
	default: return TEXT("None");
	}
}

bool FIFCommanderStrategicEvaluator::IsEmergencyPlan(EIFCommanderStrategicPlan PlanType)
{
	return PlanType == EIFCommanderStrategicPlan::DefendKeep
		|| PlanType == EIFCommanderStrategicPlan::DefendTerritory;
}

bool FIFCommanderStrategicEvaluator::IsPlanStillValid(
	const FIFCommanderStrategicPlan& Plan,
	const FIFCommanderBattlefieldSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config)
{
	switch (Plan.Type)
	{
	case EIFCommanderStrategicPlan::DefendKeep:
	{
		const AIFTerritory* const Terr = Plan.TargetTerritory.Get();
		return IsValid(Terr)
			&& Terr->GetGenericTeamId().GetId() == IFTeamIds::TeamB
			&& Terr == Snapshot.ThreatenedKeepTerritory.Get()
			&& (Snapshot.bKeepRecentlyDamaged || Snapshot.bKeepFlagThreatened || Snapshot.KeepInvaderCount > 0);
	}
	case EIFCommanderStrategicPlan::DefendTerritory:
	{
		const AIFTerritory* const Terr = Plan.TargetTerritory.Get();
		return IsValid(Terr)
			&& Terr->GetGenericTeamId().GetId() == IFTeamIds::TeamB
			&& Terr == Snapshot.ThreatenedNonKeepTerritory.Get()
			&& (Snapshot.bNonKeepFlagThreatened || Snapshot.TerritoryInvaderCount > 0);
	}
	case EIFCommanderStrategicPlan::Regroup:
	{
		if (Snapshot.bInOpeningPhase)
		{
			return true;
		}
		if (Snapshot.LocalEnemyThreatCount > 0)
		{
			return false;
		}
		const bool bStillScattered = Snapshot.ArmyAverageSpreadCm > (Config.RegroupSpreadThresholdCm * 0.75f);
		const bool bStillOutnumbered = Snapshot.PrimaryFriendlyKeepTerritory.IsValid()
			&& Snapshot.AliveEnemyCombatants.Num() > 0
			&& static_cast<float>(Snapshot.AliveFriendlyUnits.Num())
				< static_cast<float>(Snapshot.AliveEnemyCombatants.Num()) * Config.OutnumberedRegroupRatio;
		return bStillScattered || bStillOutnumbered;
	}
	case EIFCommanderStrategicPlan::CaptureTerritory:
	{
		const AIFTerritory* const Terr = Plan.TargetTerritory.Get();
		if (!IsValid(Terr))
		{
			return false;
		}
		const uint8 OwnerId = Terr->GetGenericTeamId().GetId();
		if (OwnerId == IFTeamIds::TeamB)
		{
			return false;
		}
		if (OwnerId == IFTeamIds::TeamA && Terr->HasActiveKeep())
		{
			return false;
		}
		return true;
	}
	case EIFCommanderStrategicPlan::EngageArmy:
	{
		const AIFBaseCharacter* const Target = Cast<AIFBaseCharacter>(Plan.TargetActor.Get());
		if (!IsValid(Target) || !Target->IsAlive())
		{
			return false;
		}
		const float LeashRadius = Config.ThreatEngageRadiusCm * 1.35f;
		const float DistFromArmySq = FVector::DistSquared2D(Snapshot.ArmyCentroid, Target->GetActorLocation());
		const float DistFromCommanderSq = Snapshot.bCommanderAlive
			? FVector::DistSquared2D(Snapshot.CommanderLocation, Target->GetActorLocation())
			: TNumericLimits<float>::Max();
		return FMath::Min(DistFromArmySq, DistFromCommanderSq) <= FMath::Square(LeashRadius);
	}
	case EIFCommanderStrategicPlan::AttackKeep:
	{
		const AIFTerritory* const Terr = Plan.TargetTerritory.Get();
		const AIFStructure* const Keep = Cast<AIFStructure>(Plan.TargetActor.Get());
		return IsValid(Terr)
			&& Terr->GetGenericTeamId().GetId() == IFTeamIds::TeamA
			&& IsValid(Keep)
			&& Keep->IsStructureAlive();
	}
	default:
		return false;
	}
}

FIFCommanderStrategicPlan FIFCommanderStrategicEvaluator::Evaluate(
	const FIFCommanderBattlefieldSnapshot& Snapshot,
	const FIFCommanderStrategicPlan& CurrentPlan,
	const FIFCommanderStrategyConfig& Config,
	bool bEmergencyTriggered)
{
	constexpr EIFCommanderStrategicPlan CandidateTypes[] =
	{
		EIFCommanderStrategicPlan::DefendKeep,
		EIFCommanderStrategicPlan::DefendTerritory,
		EIFCommanderStrategicPlan::Regroup,
		EIFCommanderStrategicPlan::CaptureTerritory,
		EIFCommanderStrategicPlan::EngageArmy,
		EIFCommanderStrategicPlan::AttackKeep
	};

	FIFCommanderStrategicPlan BestPlan;
	float BestScore = -TNumericLimits<float>::Max();
	FIFCommanderStrategicPlan RefreshedCurrent;
	bool bHasRefreshedCurrent = false;

	for (const EIFCommanderStrategicPlan CandidateType : CandidateTypes)
	{
		FIFCommanderStrategicPlan Candidate;
		if (!TryBuildCandidate(CandidateType, Snapshot, Config, Candidate))
		{
			continue;
		}

		if (Candidate.Score > BestScore)
		{
			BestScore = Candidate.Score;
			BestPlan = Candidate;
		}

		if (CurrentPlan.IsValidPlan() && CurrentPlan.Type == CandidateType)
		{
			RefreshedCurrent = Candidate;
			bHasRefreshedCurrent = true;
		}
	}

	if (!BestPlan.IsValidPlan())
	{
		return FIFCommanderStrategicPlan();
	}

	const bool bCurrentStillValid = CurrentPlan.IsValidPlan()
		&& IsPlanStillValid(CurrentPlan, Snapshot, Config);

	if (!bCurrentStillValid)
	{
		BestPlan.StartedTimeSeconds = Snapshot.WorldTimeSeconds;
		return BestPlan;
	}

	if (CurrentPlan.MatchesObjective(BestPlan))
	{
		BestPlan.StartedTimeSeconds = CurrentPlan.StartedTimeSeconds;
		return BestPlan;
	}

	const bool bBestIsEmergency = IsEmergencyPlan(BestPlan.Type);
	const bool bCurrentIsEmergency = IsEmergencyPlan(CurrentPlan.Type);
	if (bBestIsEmergency && (!bCurrentIsEmergency || BestPlan.Score > CurrentPlan.Score + 0.10f || bEmergencyTriggered))
	{
		BestPlan.StartedTimeSeconds = Snapshot.WorldTimeSeconds;
		return BestPlan;
	}

	const float CurrentScore = bHasRefreshedCurrent ? RefreshedCurrent.Score : CurrentPlan.Score;
	const bool bCommitted = (Snapshot.WorldTimeSeconds - CurrentPlan.StartedTimeSeconds) < static_cast<double>(Config.MinPlanCommitSeconds);
	const float RequiredMargin = bCommitted
		? (Config.SwitchHysteresisMargin * 1.5f)
		: Config.SwitchHysteresisMargin;

	if (BestPlan.Score >= CurrentScore + RequiredMargin)
	{
		BestPlan.StartedTimeSeconds = Snapshot.WorldTimeSeconds;
		return BestPlan;
	}

	FIFCommanderStrategicPlan KeptPlan = bHasRefreshedCurrent && CurrentPlan.MatchesObjective(RefreshedCurrent)
		? RefreshedCurrent
		: CurrentPlan;
	KeptPlan.StartedTimeSeconds = CurrentPlan.StartedTimeSeconds;
	return KeptPlan;
}
