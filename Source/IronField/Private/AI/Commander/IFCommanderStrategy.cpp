#include "AI/Commander/IFCommanderStrategy.h"

#include "AI/Commander/IFCommanderPersonalityDataAsset.h"

FIFCommanderStrategyConfig FIFCommanderStrategyConfig::FromPersonality(const UIFCommanderPersonalityDataAsset* Personality)
{
	FIFCommanderStrategyConfig Config;
	if (!IsValid(Personality))
	{
		return Config;
	}

	Config.PersonalityPreset = Personality->PersonalityPreset;
	Config.PersonalityLabel = Personality->GetPresetLabel();
	Config.ExpandWeight = Personality->ExpandWeight;
	Config.FortifyWeight = Personality->FortifyWeight;
	Config.RecruitWeight = Personality->RecruitWeight;
	Config.DefendWeight = Personality->DefendWeight;
	Config.EscortWeight = Personality->EscortWeight;
	Config.AssaultWeight = Personality->AssaultWeight;

	Config.MaxArmySize = Personality->MaxArmySize;
	Config.TargetArmySize = Personality->TargetArmySize;
	Config.MinEscortArmySize = Personality->MinEscortArmySize;
	Config.MinAssaultArmySize = Personality->MinAssaultArmySize;
	Config.MaxSimultaneousRecruitQueue = Personality->MaxSimultaneousRecruitQueue;
	Config.TargetEconomyStructureCount = Personality->TargetEconomyStructureCount;
	Config.TargetDefenseStructureCount = Personality->TargetDefenseStructureCount;
	Config.MaxBarracksCount = Personality->MaxBarracksCount;
	Config.FortressTemplates = Personality->FortressTemplates;

	Config.SuppliesReserve = Personality->SuppliesReserve;
	Config.PowerReserve = Personality->PowerReserve;

	Config.DecisionIntervalSeconds = Personality->DecisionIntervalSeconds;
	Config.MinHoldSeconds = Personality->MinHoldSeconds;
	Config.CommitmentDurationSeconds = Personality->CommitmentDurationSeconds;
	Config.UrgentOverrideMultiplier = Personality->UrgentOverrideMultiplier;
	Config.UrgentOverrideDelta = Personality->UrgentOverrideDelta;
	Config.StructureDamageCooldownSeconds = Personality->StructureDamageCooldownSeconds;

	Config.LocalThreatRadiusCm = Personality->LocalThreatRadiusCm;
	Config.CriticalStructureHealthThreshold = Personality->CriticalStructureHealthThreshold;
	Config.RapidDamageWindowSeconds = Personality->RapidDamageWindowSeconds;
	Config.RapidDamageThresholdRatio = Personality->RapidDamageThresholdRatio;

	Config.ScoreRandomJitter = Personality->ScoreRandomJitter;
	Config.bUseFixedRandomSeed = Personality->bUseFixedRandomSeed;
	Config.RandomSeed = Personality->RandomSeed;

	Config.EscortUnitCount = Personality->EscortUnitCount;
	Config.PreferredMainFormation = Personality->PreferredMainFormation;
	Config.PreferredEscortFormation = Personality->PreferredEscortFormation;
	Config.RetreatHealthPercent = Personality->RetreatHealthPercent;
	Config.ResumeHealthPercent = Personality->ResumeHealthPercent;
	Config.EmergencyRetreatHealthPercent = Personality->EmergencyRetreatHealthPercent;
	Config.FinishableTargetHealthPercent = Personality->FinishableTargetHealthPercent;
	Config.RetreatCooldownSeconds = Personality->RetreatCooldownSeconds;
	Config.RecentDamageWindowSeconds = Personality->RecentDamageWindowSeconds;
	Config.LastStandKeepHealthPercent = Personality->LastStandKeepHealthPercent;
	Config.HeroEngageRadiusCm = Personality->HeroEngageRadiusCm;
	Config.HeroCombatTickIntervalSeconds = Personality->HeroCombatTickIntervalSeconds;
	Config.SoldierTargetRatio = Personality->SoldierTargetRatio;
	Config.BruteTargetRatio = Personality->BruteTargetRatio;
	Config.MarksmanTargetRatio = Personality->MarksmanTargetRatio;
	Config.SiegeTargetRatio = Personality->SiegeTargetRatio;
	Config.SiegeLineFormationTemplate = Personality->SiegeLineFormationTemplate;
	Config.VanguardPushFormationTemplate = Personality->VanguardPushFormationTemplate;
	Config.DefensiveHoldFormationTemplate = Personality->DefensiveHoldFormationTemplate;
	return Config;
}

FIFCommanderStrategyConfig FIFCommanderStrategyConfig::FromPreset(EIFCommanderPersonalityPreset Preset)
{
	FIFCommanderStrategyConfig Config;
	Config.PersonalityPreset = Preset;
	switch (Preset)
	{
	case EIFCommanderPersonalityPreset::Aggressive:
		Config.PersonalityLabel = TEXT("Aggressive");
		Config.ExpandWeight = 0.90f;
		Config.FortifyWeight = 0.60f;
		Config.RecruitWeight = 1.25f;
		Config.DefendWeight = 1.05f;
		Config.EscortWeight = 0.95f;
		Config.AssaultWeight = 1.35f;
		Config.MaxArmySize = 40;
		Config.TargetArmySize = 14;
		Config.MinAssaultArmySize = 6;
		Config.TargetDefenseStructureCount = 15;
		Config.MaxBarracksCount = 2;
		Config.SuppliesReserve = 15;
		Config.PowerReserve = 10;
		Config.EscortUnitCount = 3;
		Config.PreferredMainFormation = EIFTacticalFormationType::Line;
		Config.PreferredEscortFormation = EIFTacticalFormationType::Line;
		Config.RetreatHealthPercent = 0.22f;
		Config.ResumeHealthPercent = 0.60f;
		Config.LastStandKeepHealthPercent = 0.35f;
		Config.HeroEngageRadiusCm = 1050.f;
		break;

	case EIFCommanderPersonalityPreset::Defensive:
		Config.PersonalityLabel = TEXT("Defensive");
		Config.ExpandWeight = 1.05f;
		Config.FortifyWeight = 1.30f;
		Config.RecruitWeight = 1.05f;
		Config.DefendWeight = 1.40f;
		Config.EscortWeight = 0.90f;
		Config.AssaultWeight = 0.75f;
		Config.MaxArmySize = 40;
		Config.TargetArmySize = 14;
		Config.MinAssaultArmySize = 8;
		Config.TargetDefenseStructureCount = 40;
		Config.MaxBarracksCount = 2;
		Config.SuppliesReserve = 25;
		Config.PowerReserve = 20;
		Config.EscortUnitCount = 2;
		Config.PreferredMainFormation = EIFTacticalFormationType::Square;
		Config.PreferredEscortFormation = EIFTacticalFormationType::Square;
		Config.RetreatHealthPercent = 0.38f;
		Config.ResumeHealthPercent = 0.78f;
		Config.LastStandKeepHealthPercent = 0.40f;
		Config.HeroEngageRadiusCm = 800.f;
		break;

	case EIFCommanderPersonalityPreset::Balanced:
	default:
		break;
	}
	return Config;
}

float FIFCommanderStrategyConfig::GetWeightForIntent(EIFCommanderIntent Intent) const
{
	switch (Intent)
	{
	case EIFCommanderIntent::Expand:  return ExpandWeight;
	case EIFCommanderIntent::Fortify: return FortifyWeight;
	case EIFCommanderIntent::Recruit: return RecruitWeight;
	case EIFCommanderIntent::Defend:  return DefendWeight;
	case EIFCommanderIntent::Escort:  return EscortWeight;
	case EIFCommanderIntent::Assault: return AssaultWeight;
	default:                          return 0.f;
	}
}

const TCHAR* FIFCommanderStrategicEvaluator::IntentToString(EIFCommanderIntent Intent)
{
	switch (Intent)
	{
	case EIFCommanderIntent::Expand:  return TEXT("Expand");
	case EIFCommanderIntent::Fortify: return TEXT("Fortify");
	case EIFCommanderIntent::Recruit: return TEXT("Recruit");
	case EIFCommanderIntent::Defend:  return TEXT("Defend");
	case EIFCommanderIntent::Escort:  return TEXT("Escort");
	case EIFCommanderIntent::Assault: return TEXT("Assault");
	default:                          return TEXT("None");
	}
}

FIFCommanderIntentScore FIFCommanderStrategicEvaluator::ScoreIntent(
	EIFCommanderIntent Intent,
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderStrategyConfig& Config,
	FRandomStream& RandStream)
{
	FIFCommanderIntentScore Result;
	Result.Intent = Intent;

	const int32 EffectiveArmy = Snapshot.FriendlyCombatUnits + Snapshot.QueuedCombatUnits;
	const int32 TotalEcoStructures = Snapshot.FriendlySupplyBayCount + Snapshot.FriendlyPowerExtractorCount;
	const bool bCanAffordRecruitWithReserves =
		(Snapshot.Supplies - Snapshot.CombatUnitRecruitCost.Supplies >= Config.SuppliesReserve)
		&& (Snapshot.Power - Snapshot.CombatUnitRecruitCost.Power >= Config.PowerReserve);
	const bool bHasResourceSurplus =
		(Snapshot.Supplies >= Config.SuppliesReserve + 40)
		&& (Snapshot.Power >= Config.PowerReserve + 25);

	switch (Intent)
	{
	case EIFCommanderIntent::Expand:
	{
		float Score = 0.18f;
		const int32 DesiredEcoCount = Config.TargetEconomyStructureCount + (Snapshot.bHasCapturedMidTerritory ? 2 : 0);
		if (Snapshot.FriendlyBarracksCount == 0)
		{
			Score += 0.48f;
			Result.Reason = TEXT("NoBarracks");
		}
		else if (Snapshot.bHasCapturedMidTerritoryNeedingKeep)
		{
			Score += 0.56f;
			Result.Reason = TEXT("BuildMidfieldKeep");
		}
		else if (TotalEcoStructures < DesiredEcoCount)
		{
			const float EcoDeficit = static_cast<float>(DesiredEcoCount - TotalEcoStructures)
				/ static_cast<float>(FMath::Max(1, DesiredEcoCount));
			Score += 0.42f * EcoDeficit;
			Result.Reason = Snapshot.bHasCapturedMidTerritory ? TEXT("ExpandMidfield") : TEXT("GrowEconomy");
		}
		else if (Snapshot.NeutralTerritoryCount > 0)
		{
			Score += 0.24f;
			Result.Reason = TEXT("ClaimTerritory");
		}
		else
		{
			Result.Reason = TEXT("EcoBaseline");
		}

		const bool bBehindInUnits = (Snapshot.EnemyCombatants >= Snapshot.FriendlyCombatUnits + 5)
			&& (Snapshot.QueuedCombatUnits >= 2);
		const bool bNeedForwardBarracks = Snapshot.bHasCapturedMidTerritory
			&& !Snapshot.bHasCapturedMidTerritoryNeedingKeep
			&& Snapshot.FriendlyMidBarracksCount == 0
			&& !Snapshot.bIsTeamStarving
			&& Snapshot.Supplies >= 180;
		if ((bBehindInUnits || bNeedForwardBarracks)
			&& Snapshot.Supplies >= 180
			&& Snapshot.FriendlyBarracksCount < Config.MaxBarracksCount)
		{
			Score += bNeedForwardBarracks ? 0.24f : 0.16f;
			if (bNeedForwardBarracks)
			{
				Result.Reason = TEXT("ForwardBarracks");
			}
		}
		if (Snapshot.bHasAvailableEconomyPad)
		{
			Score += Snapshot.bIsTeamStarving ? 0.34f : 0.18f;
		}
		if (Snapshot.bIsTeamStarving)
		{
			Score += 0.45f;
			Result.Reason = TEXT("RecoverSupplies");
		}
		else if (Snapshot.NetSuppliesPerCycle <= 3 || Snapshot.NetPowerPerCycle < 8)
		{
			Score += 0.28f;
		}
		if (Snapshot.bExpandOnBackoff)
		{
			Score *= 0.20f;
			Result.Reason = TEXT("ExpandBackoff");
		}
		Result.RawScore = FMath::Clamp(Score, 0.f, 1.15f);
		break;
	}

	case EIFCommanderIntent::Fortify:
	{
		if (Snapshot.FriendlyKeepCount <= 0)
		{
			Result.RawScore = 0.f;
			Result.Reason = TEXT("NoKeep");
			break;
		}

		float Score = 0.14f;
		if (Snapshot.FriendlyDefenseStructureCount < Config.TargetDefenseStructureCount)
		{
			const float DefDeficit = static_cast<float>(Config.TargetDefenseStructureCount - Snapshot.FriendlyDefenseStructureCount)
				/ static_cast<float>(FMath::Max(1, Config.TargetDefenseStructureCount));
			const bool bBaseEconomyStarted = (Snapshot.FriendlyBarracksCount >= 1) && (TotalEcoStructures >= 1);
			Score = (bBaseEconomyStarted ? 0.34f : 0.18f) + (0.44f * DefDeficit);
			Result.Reason = Snapshot.bHasCapturedMidTerritory ? TEXT("FortifyMidAndHome") : TEXT("BuildDefenses");
		}
		else
		{
			Result.Reason = TEXT("DefensesReady");
		}

		if (bHasResourceSurplus)
		{
			Score += 0.18f;
		}
		if (Snapshot.FriendlyKeepHealthPercent < 0.95f)
		{
			Score += 0.12f;
		}
		if (Snapshot.FriendlyCombatUnits >= Snapshot.AdaptiveTargetArmySize && Snapshot.FriendlyDefenseStructureCount >= 6)
		{
			Score *= 0.72f;
		}
		if (Snapshot.bHasCapturedMidTerritoryNeedingKeep && Snapshot.FriendlyDefenseStructureCount >= 3 && Snapshot.Supplies < 260)
		{
			Score *= 0.20f;
			Result.Reason = TEXT("SavingForMidKeep");
		}
		if (Snapshot.bFortifyOnBackoff)
		{
			Score *= 0.20f;
			Result.Reason = TEXT("FortifyBackoff");
		}
		Result.RawScore = FMath::Clamp(Score, 0.f, 1.05f);
		break;
	}

	case EIFCommanderIntent::Recruit:
	{
		if (Snapshot.FriendlyBarracksCount <= 0)
		{
			Result.RawScore = 0.f;
			Result.Reason = TEXT("NoBarracks");
			break;
		}

		if (EffectiveArmy >= Config.MaxArmySize || Snapshot.bIsTeamStarving)
		{
			Result.RawScore = Snapshot.bIsTeamStarving ? 0.02f : 0.05f;
			Result.Reason = Snapshot.bIsTeamStarving ? TEXT("Starving") : TEXT("ArmyAtCap");
			break;
		}

		const int32 MinAssaultReq = FMath::Max(Config.MinAssaultArmySize, Snapshot.EffectiveMinAssaultArmySize);
		const float SoftGoal = static_cast<float>(FMath::Max(MinAssaultReq, Snapshot.AdaptiveTargetArmySize));
		float Score = 0.f;
		if (EffectiveArmy < MinAssaultReq)
		{
			// Depleted army or rebuilding larger siege force after repelled assault.
			const float Deficit = (static_cast<float>(MinAssaultReq - EffectiveArmy))
				/ static_cast<float>(FMath::Max(1, MinAssaultReq));
			Score = 0.62f + (0.42f * Deficit);
			if (Snapshot.ConsecutiveFailedAssaults > 0)
			{
				Score += 0.10f;
			}
			if (bCanAffordRecruitWithReserves)
			{
				Score += (Snapshot.Supplies > 300) ? 0.24f : 0.18f;
				Result.Reason = (Snapshot.ConsecutiveFailedAssaults > 0) ? TEXT("RebuildStrongerSiege") : TEXT("BuildArmy");
			}
			else
			{
				Score *= 0.55f;
				Result.Reason = TEXT("SavingReserves");
			}
		}
		else if (EffectiveArmy < FMath::RoundToInt(SoftGoal))
		{
			const float Range = FMath::Max(1.f, SoftGoal - static_cast<float>(MinAssaultReq));
			const float MidDeficit = (SoftGoal - static_cast<float>(EffectiveArmy)) / Range;
			Score = 0.34f + (0.26f * MidDeficit);
			if (bCanAffordRecruitWithReserves)
			{
				Score += 0.08f;
				Result.Reason = TEXT("BuildArmy");
			}
			else
			{
				Score *= 0.55f;
				Result.Reason = TEXT("SavingReserves");
			}
		}
		else
		{
			Score = bCanAffordRecruitWithReserves ? 0.22f : 0.12f;
			Result.Reason = TEXT("MaintainArmy");
		}

		const int32 UpkeepPerUnit = FMath::Max(0, Snapshot.UnitSuppliesUpkeepPerCycle);
		const int32 ProjectedNetAfterOne = Snapshot.NetSuppliesPerCycle - ((Snapshot.QueuedCombatUnits + 1) * UpkeepPerUnit);
		if (ProjectedNetAfterOne < 0)
		{
			const int32 WarChestThreshold = FMath::Abs(ProjectedNetAfterOne) * 7 + Snapshot.CombatUnitRecruitCost.Supplies + Config.SuppliesReserve;
			if (Snapshot.Supplies < WarChestThreshold)
			{
				Score *= 0.30f;
				Result.Reason = TEXT("UpkeepTight");
			}
		}

		const int32 MaxQueueTotal = Config.MaxSimultaneousRecruitQueue * FMath::Max(1, Snapshot.FriendlyActiveBarracksCount);
		if (Snapshot.QueuedCombatUnits >= MaxQueueTotal)
		{
			Score *= 0.45f;
			Result.Reason = TEXT("QueueFull");
		}

		Result.RawScore = FMath::Clamp(Score, 0.f, 1.25f);
		break;
	}

	case EIFCommanderIntent::Defend:
	{
		const bool bAttackersExceedDefenders = (Snapshot.LocalAttackerCount > 0)
			&& (Snapshot.LocalAttackerCount > Snapshot.LocalDefenderCount);
		const bool bCriticalLowHp =
			(Snapshot.FriendlyKeepHealthPercent < Config.CriticalStructureHealthThreshold)
			|| (Snapshot.LowestCriticalStructureHealthPercent < Config.CriticalStructureHealthThreshold);
		const bool bRapidCriticalDamage =
			Snapshot.CriticalStructureRecentDamageRatio >= Config.RapidDamageThresholdRatio;
		const bool bGenuineThreat = bAttackersExceedDefenders
			|| bCriticalLowHp
			|| bRapidCriticalDamage
			|| Snapshot.bAnyFriendlyTerritoryContested;

		if (!bGenuineThreat)
		{
			// Filter out fake-poke distractions: healthy structures + defenders >= attackers.
			Result.RawScore = (Snapshot.LocalAttackerCount > 0) ? 0.08f : 0.f;
			Result.Reason = (Snapshot.LocalAttackerCount > 0) ? TEXT("MinorPokeFiltered") : TEXT("NoThreat");
			break;
		}

		float Score = 0.85f;
		if (bAttackersExceedDefenders)
		{
			const int32 ExcessAttackers = Snapshot.LocalAttackerCount - Snapshot.LocalDefenderCount;
			Score += FMath::Clamp(static_cast<float>(ExcessAttackers) * 0.12f, 0.10f, 0.45f);
			Result.Reason = TEXT("OutnumberedAtBase");
		}
		if (bCriticalLowHp)
		{
			const float WorstHp = FMath::Min(Snapshot.FriendlyKeepHealthPercent, Snapshot.LowestCriticalStructureHealthPercent);
			const float Severity = FMath::Clamp(Config.CriticalStructureHealthThreshold - WorstHp, 0.f, 0.8f);
			Score += 0.22f + (Severity * 0.60f);
			Result.Reason = TEXT("CriticalStructureDamaged");
		}
		if (bRapidCriticalDamage)
		{
			Score += FMath::Clamp(Snapshot.CriticalStructureRecentDamageRatio * 1.4f, 0.15f, 0.45f);
			Result.Reason = TEXT("RapidSiegeDamage");
		}
		if (Snapshot.bAnyFriendlyTerritoryContested)
		{
			Score += 0.25f;
			if (Result.Reason.IsEmpty())
			{
				Result.Reason = TEXT("TerritoryContested");
			}
		}

		Result.RawScore = FMath::Clamp(Score, 0.f, 1.80f);
		break;
	}

	case EIFCommanderIntent::Escort:
	{
		if (!Snapshot.bCommanderAlive || Snapshot.FriendlyCombatUnits < Config.MinEscortArmySize)
		{
			Result.RawScore = 0.05f;
			Result.Reason = TEXT("ArmyTooSmall");
			break;
		}

		const float ArmyReadiness = FMath::Clamp(
			static_cast<float>(Snapshot.FriendlyCombatUnits) / static_cast<float>(FMath::Max(1, Snapshot.AdaptiveTargetArmySize)),
			0.f,
			1.f);
		float Score = 0.30f + (0.35f * ArmyReadiness);
		if (Snapshot.NeutralTerritoryCount > 0 && Snapshot.FriendlyBarracksCount > 0)
		{
			// Early-mid game priority: escort Commander into the neutral territory to claim it before sieging enemy Keep.
			Score += (Snapshot.FriendlyCombatUnits >= 5) ? 0.42f : 0.20f;
			Result.Reason = TEXT("CaptureNaturalTerritory");
		}
		else if (Snapshot.bHasCapturedMidTerritory && Snapshot.bMidTerritoryNeedsBuildOrFortify && !Snapshot.bHasFriendlyPresenceInMidTerritory)
		{
			Score += 0.32f;
			Result.Reason = TEXT("HoldNaturalTerritory");
		}
		else if (Snapshot.FriendlyCombatUnits < Snapshot.EffectiveMinAssaultArmySize)
		{
			Score += 0.12f;
			Result.Reason = TEXT("RallyBeforePush");
		}
		else
		{
			Result.Reason = TEXT("EscortForce");
		}

		Result.RawScore = FMath::Clamp(Score, 0.f, 1.10f);
		break;
	}

	case EIFCommanderIntent::Assault:
	{
		const int32 MinRequired = (Snapshot.NeutralTerritoryCount > 0)
			? FMath::Max(Config.MinAssaultArmySize, 5)
			: FMath::Max(Config.MinAssaultArmySize, Snapshot.EffectiveMinAssaultArmySize);

		if (Snapshot.FriendlyCombatUnits < MinRequired)
		{
			Result.RawScore = 0.f;
			Result.Reason = TEXT("BelowAssaultThreshold");
			break;
		}

		if (!Snapshot.bHasEnemyKeep && Snapshot.EnemyCombatants <= 0)
		{
			Result.RawScore = 0.f;
			Result.Reason = TEXT("NoEnemyTarget");
			break;
		}

		// When a neutral territory still stands unclaimed, prefer Escort/CaptureNaturalTerritory unless force is overwhelming.
		if (Snapshot.NeutralTerritoryCount > 0 && Snapshot.bCommanderAlive && Snapshot.FriendlyCombatUnits < Config.TargetArmySize)
		{
			Result.RawScore = 0.42f;
			Result.Reason = TEXT("SecureNaturalFirst");
			break;
		}

		const float FriendlyStrength = static_cast<float>(Snapshot.FriendlyCombatUnits) + (Snapshot.bCommanderAlive ? 2.0f : 0.f);
		const float EnemyStrength = static_cast<float>(FMath::Max(1, Snapshot.EnemyCombatants))
			+ (Snapshot.bEnemyPerimeterFortified ? 4.0f : 0.f);
		const float ForceRatio = FriendlyStrength / EnemyStrength;

		float Score = 0.56f + FMath::Clamp((ForceRatio - 0.85f) * 0.45f, -0.14f, 0.55f);
		if (Snapshot.FriendlyCombatUnits >= Snapshot.AdaptiveTargetArmySize)
		{
			Score += 0.24f;
		}
		if (Snapshot.ConsecutiveFailedAssaults > 0 && Snapshot.FriendlyCombatUnits < Snapshot.AdaptiveTargetArmySize)
		{
			// After repelled waves, hold off Assault escalation until full siege army finishes assembling.
			Score *= 0.72f;
		}
		if (Snapshot.bIsTeamStarving && Snapshot.FriendlyCombatUnits >= 3)
		{
			Score += 0.38f;
			Result.Reason = TEXT("StarvationPush");
		}
		else
		{
			Result.Reason = (ForceRatio >= 1.15f) ? TEXT("ForceAdvantage") : TEXT("ReadyToPush");
		}
		Result.RawScore = FMath::Clamp(Score, 0.f, 1.45f);
		break;
	}

	default:
		Result.RawScore = 0.f;
		Result.Reason = TEXT("None");
		break;
	}

	if (Result.RawScore > KINDA_SMALL_NUMBER)
	{
		const float Weight = Config.GetWeightForIntent(Intent);
		const float Jitter = (Config.ScoreRandomJitter > 0.f)
			? RandStream.FRandRange(0.f, Config.ScoreRandomJitter)
			: 0.f;
		Result.WeightedScore = FMath::Max(0.f, (Result.RawScore * Weight) + Jitter);
	}
	else
	{
		Result.WeightedScore = 0.f;
	}

	return Result;
}

FIFCommanderDecision FIFCommanderStrategicEvaluator::Evaluate(
	const FIFCommanderBoardSnapshot& Snapshot,
	const FIFCommanderDecision& CurrentDecision,
	const FIFCommanderStrategyConfig& Config,
	FRandomStream& RandStream,
	bool bEventTriggered)
{
	constexpr EIFCommanderIntent AllIntents[] =
	{
		EIFCommanderIntent::Expand,
		EIFCommanderIntent::Fortify,
		EIFCommanderIntent::Recruit,
		EIFCommanderIntent::Defend,
		EIFCommanderIntent::Escort,
		EIFCommanderIntent::Assault
	};

	FIFCommanderIntentScore BestCandidate;
	BestCandidate.WeightedScore = -1.f;
	FIFCommanderIntentScore RefreshedCurrent;
	bool bHasRefreshedCurrent = false;

	for (const EIFCommanderIntent Intent : AllIntents)
	{
		const FIFCommanderIntentScore Scored = ScoreIntent(Intent, Snapshot, Config, RandStream);
		if (Scored.WeightedScore > BestCandidate.WeightedScore)
		{
			BestCandidate = Scored;
		}
		if (CurrentDecision.IsValid() && CurrentDecision.Intent == Intent)
		{
			RefreshedCurrent = Scored;
			bHasRefreshedCurrent = true;
		}
	}

	if (BestCandidate.Intent == EIFCommanderIntent::None)
	{
		return FIFCommanderDecision();
	}

	const double Now = Snapshot.WorldTimeSeconds;

	// First decision of the match.
	if (!CurrentDecision.IsValid())
	{
		FIFCommanderDecision Next;
		Next.Intent = BestCandidate.Intent;
		Next.Score = BestCandidate.WeightedScore;
		Next.StartedTimeSeconds = Now;
		Next.WindowStartTimeSeconds = Now;
		Next.Reason = FString::Printf(TEXT("%s (Initial)"), *BestCandidate.Reason);
		Next.bIntentChanged = true;
		Next.bWasUrgentOverride = false;
		return Next;
	}

	const float CurrentScore = bHasRefreshedCurrent ? RefreshedCurrent.WeightedScore : CurrentDecision.Score;
	const double WindowElapsed = Now - CurrentDecision.WindowStartTimeSeconds;

	// Urgent override can interrupt even inside MinHoldSeconds or mid-commitment window.
	// Never cancel Defend mid-fight while hostiles are still attacking TeamB's base or territory.
	const bool bDefendingActiveHostiles = (CurrentDecision.Intent == EIFCommanderIntent::Defend)
		&& (Snapshot.LocalAttackerCount > 0 || Snapshot.bAnyFriendlyTerritoryContested);

	if (!bDefendingActiveHostiles
		&& BestCandidate.Intent != CurrentDecision.Intent
		&& BestCandidate.WeightedScore > KINDA_SMALL_NUMBER)
	{
		const bool bEmergencyDefend = (BestCandidate.Intent == EIFCommanderIntent::Defend);
		if (bEmergencyDefend || WindowElapsed >= static_cast<double>(Config.MinHoldSeconds))
		{
			const bool bStrongRelativeBeat = (CurrentScore >= 0.25f)
				&& (BestCandidate.WeightedScore >= CurrentScore * Config.UrgentOverrideMultiplier);
			const bool bStrongDeltaBeat =
				(BestCandidate.WeightedScore >= CurrentScore + Config.UrgentOverrideDelta);

			if (bStrongRelativeBeat || bStrongDeltaBeat)
			{
				FIFCommanderDecision OverrideDecision;
				OverrideDecision.Intent = BestCandidate.Intent;
				OverrideDecision.Score = BestCandidate.WeightedScore;
				OverrideDecision.StartedTimeSeconds = Now;
				OverrideDecision.WindowStartTimeSeconds = Now;
				OverrideDecision.Reason = FString::Printf(
					TEXT("%s (%s)"),
					*BestCandidate.Reason,
					bEventTriggered ? TEXT("UrgentEventOverride") : TEXT("UrgentOverride"));
				OverrideDecision.bIntentChanged = true;
				OverrideDecision.bWasUrgentOverride = true;
				return OverrideDecision;
			}
		}
	}

	// Anti-jitter minimum hold window (also holds Defend while hostiles remain in base).
	if (bDefendingActiveHostiles || WindowElapsed < static_cast<double>(Config.MinHoldSeconds))
	{
		FIFCommanderDecision Held = CurrentDecision;
		Held.Score = FMath::Max(CurrentScore, bDefendingActiveHostiles ? 0.50f : 0.f);
		Held.bIntentChanged = false;
		Held.bWasUrgentOverride = false;
		return Held;
	}

	// Nominal commitment window: hold unless current intent became invalid/zero-score.
	if (WindowElapsed < static_cast<double>(Config.CommitmentDurationSeconds))
	{
		if (CurrentScore > KINDA_SMALL_NUMBER)
		{
			FIFCommanderDecision Held = CurrentDecision;
			Held.Score = CurrentScore;
			Held.bIntentChanged = false;
			Held.bWasUrgentOverride = false;
			return Held;
		}

		FIFCommanderDecision Next;
		Next.Intent = BestCandidate.Intent;
		Next.Score = BestCandidate.WeightedScore;
		Next.StartedTimeSeconds = Now;
		Next.WindowStartTimeSeconds = Now;
		Next.Reason = FString::Printf(TEXT("%s (CurrentCompleted)"), *BestCandidate.Reason);
		Next.bIntentChanged = (BestCandidate.Intent != CurrentDecision.Intent);
		Next.bWasUrgentOverride = false;
		return Next;
	}

	// Commitment window expired: natural continuation if same intent still wins, otherwise switch.
	if (BestCandidate.Intent == CurrentDecision.Intent)
	{
		FIFCommanderDecision Continued = CurrentDecision;
		Continued.Score = BestCandidate.WeightedScore;
		Continued.WindowStartTimeSeconds = Now;
		Continued.Reason = BestCandidate.Reason;
		Continued.bIntentChanged = false;
		Continued.bWasUrgentOverride = false;
		return Continued;
	}

	FIFCommanderDecision Switched;
	Switched.Intent = BestCandidate.Intent;
	Switched.Score = BestCandidate.WeightedScore;
	Switched.StartedTimeSeconds = Now;
	Switched.WindowStartTimeSeconds = Now;
	Switched.Reason = FString::Printf(TEXT("%s (WindowExpired)"), *BestCandidate.Reason);
	Switched.bIntentChanged = true;
	Switched.bWasUrgentOverride = false;
	return Switched;
}
