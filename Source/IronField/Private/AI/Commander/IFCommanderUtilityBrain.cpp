#include "AI/Commander/IFCommanderUtilityBrain.h"

namespace
{
	constexpr int32 IntentToIndex(EIFCommanderIntent Intent)
	{
		switch (Intent)
		{
		case EIFCommanderIntent::Expand:       return 0;
		case EIFCommanderIntent::Defend:       return 1;
		case EIFCommanderIntent::Assault:      return 2;
		case EIFCommanderIntent::Siege:        return 3;
		case EIFCommanderIntent::SmartRetreat: return 4;
		default:                               return 0;
		}
	}

	constexpr EIFCommanderIntent AllMilitaryIntents[5] = {
		EIFCommanderIntent::Expand,
		EIFCommanderIntent::Defend,
		EIFCommanderIntent::Assault,
		EIFCommanderIntent::Siege,
		EIFCommanderIntent::SmartRetreat
	};

	bool IsUrgentIntent(EIFCommanderIntent Intent)
	{
		return Intent == EIFCommanderIntent::Defend || Intent == EIFCommanderIntent::SmartRetreat;
	}
}

const TCHAR* FIFCommanderUtilityBrain::IntentToString(EIFCommanderIntent Intent)
{
	switch (Intent)
	{
	case EIFCommanderIntent::Expand:       return TEXT("Expand");
	case EIFCommanderIntent::Defend:       return TEXT("Defend");
	case EIFCommanderIntent::Assault:      return TEXT("Assault");
	case EIFCommanderIntent::Siege:        return TEXT("Siege");
	case EIFCommanderIntent::SmartRetreat: return TEXT("SmartRetreat");
	default:                               return TEXT("None");
	}
}

FIFCommanderPresetProfile FIFCommanderUtilityBrain::GetPresetProfile(EIFCommanderPersonalityPreset Preset)
{
	FIFCommanderPresetProfile Profile;
	Profile.Preset = Preset;

	switch (Preset)
	{
	case EIFCommanderPersonalityPreset::Aggressive:
		Profile.Label = TEXT("Aggressive");
		Profile.ExpandWeight = 1.05f;
		Profile.DefendWeight = 1.00f;
		Profile.AssaultWeight = 1.25f;
		Profile.SiegeWeight = 1.20f;
		Profile.SmartRetreatWeight = 0.80f;
		Profile.TargetArmySize = 16;
		Profile.MinAssaultArmySize = 5;
		Profile.MaxArmySize = 40;
		Profile.MaxBarracksCount = 2;
		Profile.TargetEconomyStructureCount = 4;
		Profile.TargetDefenseStructureCount = 8;
		Profile.MaxActiveSiegeEngines = 2;
		Profile.MeleeRatio = 0.40f;
		Profile.BruteRatio = 0.25f;
		Profile.MarksmanRatio = 0.20f;
		Profile.SiegeRatio = 0.15f;
		break;

	case EIFCommanderPersonalityPreset::Defensive:
		Profile.Label = TEXT("Defensive");
		Profile.ExpandWeight = 0.90f;
		Profile.DefendWeight = 1.30f;
		Profile.AssaultWeight = 0.85f;
		Profile.SiegeWeight = 0.95f;
		Profile.SmartRetreatWeight = 1.15f;
		Profile.TargetArmySize = 14;
		Profile.MinAssaultArmySize = 8;
		Profile.MaxArmySize = 34;
		Profile.MaxBarracksCount = 2;
		Profile.TargetEconomyStructureCount = 6;
		Profile.TargetDefenseStructureCount = 16;
		Profile.MaxActiveSiegeEngines = 2;
		Profile.MeleeRatio = 0.30f;
		Profile.BruteRatio = 0.15f;
		Profile.MarksmanRatio = 0.40f;
		Profile.SiegeRatio = 0.15f;
		break;

	case EIFCommanderPersonalityPreset::Balanced:
	default:
		Profile.Label = TEXT("Balanced");
		break;
	}

	return Profile;
}

FIFCommanderIntentScoreboard FIFCommanderUtilityBrain::ScoreAllIntents(
	const FIFCommanderSnapshot& Snapshot,
	const FIFCommanderPresetProfile& Preset,
	TStaticArray<FString, 5>* OutReasonTags)
{
	FIFCommanderIntentScoreboard Board;
	const int32 FriendlyUnits = Snapshot.FriendlyCombatUnits;
	const int32 MinAssault = FMath::Max(1, Preset.MinAssaultArmySize);
	const int32 TargetArmy = FMath::Max(MinAssault, Preset.TargetArmySize);

	// 1. Expand: capture neutral territories when garrisons are beatable and home isn't burning.
	{
		float Raw = 0.f;
		FString Reason = TEXT("NoNeutralTerritories");
		if (!Snapshot.NeutralTerritories.IsEmpty())
		{
			const FIFCommanderTerritoryInfo& NearestNeutral = Snapshot.NeutralTerritories[0];
			const int32 RequiredForce = FMath::Max(2, NearestNeutral.NeutralGarrisonStrength + NearestNeutral.EnemyDefenderCount + 1);
			const float Readiness = FMath::Clamp(static_cast<float>(FriendlyUnits + (Snapshot.bHeroAlive ? 2 : 0)) / static_cast<float>(RequiredForce), 0.f, 1.f);
			const float EarlyBonus = (Snapshot.OwnedTerritories.Num() <= 1) ? 0.20f : 0.05f;
			const float ThreatPenalty = Snapshot.LocalThreatHeat * 0.55f;
			Raw = FMath::Clamp((0.45f * Readiness + EarlyBonus) - ThreatPenalty, 0.f, 1.f);
			Reason = FString::Printf(TEXT("NeutralAvail(Gar=%d,Units=%d)"), NearestNeutral.NeutralGarrisonStrength, FriendlyUnits);
		}
		else if (Snapshot.bHasCapturedTerritoryNeedingKeep)
		{
			Raw = FMath::Clamp(0.35f - Snapshot.LocalThreatHeat * 0.4f, 0.f, 1.f);
			Reason = TEXT("SecureNewTerritory");
		}
		Board.Expand = FMath::Clamp(Raw * Preset.ExpandWeight, 0.f, 1.f);
		if (OutReasonTags)
		{
			(*OutReasonTags)[IntentToIndex(EIFCommanderIntent::Expand)] = MoveTemp(Reason);
		}
	}

	// 2. Defend: respond to local attackers, contested territories, and Keep/critical structure damage.
	{
		float Raw = 0.08f; // Baseline garrison posture when no better objective exists
		FString Reason = TEXT("BaselineWatch");

		if (Snapshot.LocalAttackerCount > 0 || Snapshot.bAnyOwnedTerritoryContested || Snapshot.RecentCriticalDamageRatio > 0.05f)
		{
			const float AttackerFactor = FMath::Clamp(static_cast<float>(Snapshot.LocalAttackerCount) / 5.f, 0.f, 1.f);
			const float KeepUrgency = (Snapshot.KeepCount > 0 && Snapshot.FriendlyKeepHealthPercent < 0.75f)
				? FMath::Clamp((0.75f - Snapshot.FriendlyKeepHealthPercent) * 1.2f, 0.f, 0.5f)
				: 0.f;
			const float ContestBonus = Snapshot.bAnyOwnedTerritoryContested ? 0.25f : 0.f;
			const float DamageBonus = FMath::Clamp(Snapshot.RecentCriticalDamageRatio * 2.5f, 0.f, 0.4f);

			Raw = FMath::Clamp(0.35f + 0.45f * AttackerFactor + KeepUrgency + ContestBonus + DamageBonus, 0.f, 1.f);
			Reason = FString::Printf(TEXT("BaseThreat(Atk=%d,Heat=%.2f,Keep=%.0f%%)"),
				Snapshot.LocalAttackerCount,
				Snapshot.LocalThreatHeat,
				Snapshot.FriendlyKeepHealthPercent * 100.f);
		}
		else if (FriendlyUnits < MinAssault && Snapshot.NeutralTerritories.IsEmpty())
		{
			Raw = 0.35f;
			Reason = TEXT("RallyHomeArmy");
		}

		Board.Defend = FMath::Clamp(Raw * Preset.DefendWeight, 0.f, 1.f);
		if (OutReasonTags)
		{
			(*OutReasonTags)[IntentToIndex(EIFCommanderIntent::Defend)] = MoveTemp(Reason);
		}
	}

	// 3. Assault: direct offensive push against an unwalled/breached enemy base.
	{
		float Raw = 0.f;
		FString Reason = TEXT("NoOpenAssaultTarget");
		if (Snapshot.bHasEnemyBase && FriendlyUnits >= MinAssault)
		{
			const float ArmyRatio = FMath::Clamp(static_cast<float>(FriendlyUnits) / static_cast<float>(TargetArmy), 0.f, 1.f);
			const float ForceAdvantage = (Snapshot.EnemyCombatUnits > 0)
				? FMath::Clamp(static_cast<float>(FriendlyUnits) / static_cast<float>(Snapshot.EnemyCombatUnits), 0.3f, 1.5f) / 1.5f
				: 1.f;
			const float WalledPenalty = Snapshot.bNearestEnemyBaseWalled ? 0.35f : 0.f;
			const float StarvePenalty = Snapshot.bIsTeamStarving ? 0.25f : 0.f;
			const float ThreatPenalty = Snapshot.LocalThreatHeat * 0.45f;

			Raw = FMath::Clamp((0.40f + 0.35f * ArmyRatio + 0.20f * ForceAdvantage) - WalledPenalty - StarvePenalty - ThreatPenalty, 0.f, 1.f);
			Reason = FString::Printf(TEXT("OpenPush(Units=%d/%d,Walled=%d)"), FriendlyUnits, TargetArmy, Snapshot.bNearestEnemyBaseWalled ? 1 : 0);
		}
		Board.Assault = FMath::Clamp(Raw * Preset.AssaultWeight, 0.f, 1.f);
		if (OutReasonTags)
		{
			(*OutReasonTags)[IntentToIndex(EIFCommanderIntent::Assault)] = MoveTemp(Reason);
		}
	}

	// 4. Siege: coordinated breach/escalade against a walled enemy base with rams, siege towers, and artillery.
	{
		float Raw = 0.f;
		FString Reason = TEXT("EnemyNotWalled");
		if (Snapshot.bHasEnemyBase && Snapshot.bNearestEnemyBaseWalled && FriendlyUnits >= MinAssault)
		{
			const float ArmyRatio = FMath::Clamp(static_cast<float>(FriendlyUnits) / static_cast<float>(TargetArmy), 0.f, 1.f);
			const bool bHasSiegeHardware = (Snapshot.ActiveRamCount > 0 || Snapshot.ActiveSiegeTowerCount > 0 || Snapshot.FriendlySiegeUnits > 0);
			const float HardwareBonus = bHasSiegeHardware ? 0.22f : 0.08f;
			const float StarvePenalty = Snapshot.bIsTeamStarving ? 0.20f : 0.f;
			const float ThreatPenalty = Snapshot.LocalThreatHeat * 0.45f;

			Raw = FMath::Clamp((0.38f + 0.32f * ArmyRatio + HardwareBonus) - StarvePenalty - ThreatPenalty, 0.f, 1.f);
			Reason = FString::Printf(TEXT("WalledSiege(Def=%d,Ram=%d,Twr=%d)"),
				Snapshot.NearestEnemyDefenseCount,
				Snapshot.ActiveRamCount,
				Snapshot.ActiveSiegeTowerCount);
		}
		Board.Siege = FMath::Clamp(Raw * Preset.SiegeWeight, 0.f, 1.f);
		if (OutReasonTags)
		{
			(*OutReasonTags)[IntentToIndex(EIFCommanderIntent::Siege)] = MoveTemp(Reason);
		}
	}

	// 5. SmartRetreat: regroup to home base when depleted, starving, or outmatched (disabled during Keep Last Stand).
	{
		float Raw = 0.f;
		FString Reason = TEXT("ForceHealthy");
		const bool bKeepLastStand = (Snapshot.KeepCount == 0 || Snapshot.FriendlyKeepHealthPercent < 0.35f);
		if (!bKeepLastStand)
		{
			const bool bHeavilyOutnumbered = (Snapshot.EnemyCombatUnits >= 5 && FriendlyUnits * 2 < Snapshot.EnemyCombatUnits);
			const bool bHeroCritical = (Snapshot.bHeroAlive && Snapshot.HeroHealthPercent <= 0.25f && FriendlyUnits < MinAssault);

			if (Snapshot.bIsTeamStarving && FriendlyUnits < MinAssault)
			{
				Raw = 0.72f;
				Reason = TEXT("StarvingRegroup");
			}
			else if (bHeavilyOutnumbered && Snapshot.LocalAttackerCount == 0)
			{
				Raw = FMath::Clamp(0.55f + 0.25f * (1.f - FMath::Clamp(static_cast<float>(FriendlyUnits) / static_cast<float>(MinAssault), 0.f, 1.f)), 0.f, 1.f);
				Reason = FString::Printf(TEXT("Outnumbered(%dvs%d)"), FriendlyUnits, Snapshot.EnemyCombatUnits);
			}
			else if (bHeroCritical && Snapshot.LocalAttackerCount == 0)
			{
				Raw = 0.62f;
				Reason = TEXT("HeroLowHPRegroup");
			}
		}
		Board.SmartRetreat = FMath::Clamp(Raw * Preset.SmartRetreatWeight, 0.f, 1.f);
		if (OutReasonTags)
		{
			(*OutReasonTags)[IntentToIndex(EIFCommanderIntent::SmartRetreat)] = MoveTemp(Reason);
		}
	}

	return Board;
}

FIFCommanderBrainDecision FIFCommanderUtilityBrain::Evaluate(
	const FIFCommanderSnapshot& Snapshot,
	const FIFCommanderBrainDecision& PreviousDecision,
	const FIFCommanderPresetProfile& Preset,
	const FIFCommanderHysteresisConfig& Hysteresis,
	bool bEventTriggered)
{
	TStaticArray<FString, 5> Reasons;
	const FIFCommanderIntentScoreboard Scoreboard = ScoreAllIntents(Snapshot, Preset, &Reasons);

	FIFCommanderBrainDecision Out;
	Out.Scoreboard = Scoreboard;

	const double Now = Snapshot.WorldTimeSeconds;
	const bool bHasPrevious = PreviousDecision.IsValid();
	const float HoldElapsed = bHasPrevious
		? static_cast<float>(FMath::Max(0.0, Now - PreviousDecision.StartedTimeSeconds))
		: 0.f;

	// Layer 1: Inertia bonus applied to current active intent when comparing candidates.
	EIFCommanderIntent BestWithInertia = EIFCommanderIntent::Defend;
	float BestEffectiveScore = -1.f;
	EIFCommanderIntent BestUrgent = EIFCommanderIntent::None;
	float BestUrgentRawScore = -1.f;

	for (const EIFCommanderIntent Candidate : AllMilitaryIntents)
	{
		const float RawScore = Scoreboard.GetScore(Candidate);
		const float EffectiveScore = (bHasPrevious && Candidate == PreviousDecision.ActiveIntent)
			? (RawScore + Hysteresis.IntentInertiaBonus)
			: RawScore;

		if (EffectiveScore > BestEffectiveScore)
		{
			BestEffectiveScore = EffectiveScore;
			BestWithInertia = Candidate;
		}

		if (IsUrgentIntent(Candidate) && RawScore > BestUrgentRawScore)
		{
			BestUrgentRawScore = RawScore;
			BestUrgent = Candidate;
		}
	}

	// First decision of the match: commit directly without hold lock.
	if (!bHasPrevious)
	{
		Out.ActiveIntent = BestWithInertia;
		Out.WinningScore = Scoreboard.GetScore(BestWithInertia);
		Out.StartedTimeSeconds = Now;
		Out.HoldElapsedSeconds = 0.f;
		Out.ReasonTag = Reasons[IntentToIndex(BestWithInertia)];
		Out.bIntentChanged = true;
		Out.bWasUrgentOverride = false;
		return Out;
	}

	const float CurrentRawScore = Scoreboard.GetScore(PreviousDecision.ActiveIntent);

	// Layer 2 & Layer 3: Minimum intent hold timer with UrgentOverrideMargin for Defend / SmartRetreat.
	if (HoldElapsed < Hysteresis.MinIntentHoldSeconds)
	{
		const bool bCanUrgentOverride = (BestUrgent != EIFCommanderIntent::None)
			&& (BestUrgent != PreviousDecision.ActiveIntent)
			&& ((BestUrgentRawScore - CurrentRawScore) >= Hysteresis.UrgentOverrideMargin);

		if (bCanUrgentOverride)
		{
			Out.ActiveIntent = BestUrgent;
			Out.WinningScore = BestUrgentRawScore;
			Out.StartedTimeSeconds = Now;
			Out.HoldElapsedSeconds = 0.f;
			Out.ReasonTag = FString::Printf(TEXT("UrgentOverride:%s"), *Reasons[IntentToIndex(BestUrgent)]);
			Out.bIntentChanged = true;
			Out.bWasUrgentOverride = true;
			return Out;
		}

		// Hold current intent
		Out.ActiveIntent = PreviousDecision.ActiveIntent;
		Out.WinningScore = CurrentRawScore;
		Out.StartedTimeSeconds = PreviousDecision.StartedTimeSeconds;
		Out.HoldElapsedSeconds = HoldElapsed;
		Out.ReasonTag = FString::Printf(TEXT("Hold(%.1fs):%s"), HoldElapsed, *Reasons[IntentToIndex(PreviousDecision.ActiveIntent)]);
		Out.bIntentChanged = false;
		Out.bWasUrgentOverride = false;
		return Out;
	}

	// Past hold window: switch if another intent beat current + inertia (or event-triggered urgent override).
	EIFCommanderIntent ChosenIntent = BestWithInertia;
	bool bUrgent = false;
	if (bEventTriggered && BestUrgent != EIFCommanderIntent::None && BestUrgent != PreviousDecision.ActiveIntent
		&& (BestUrgentRawScore - CurrentRawScore) >= Hysteresis.UrgentOverrideMargin)
	{
		ChosenIntent = BestUrgent;
		bUrgent = true;
	}

	Out.ActiveIntent = ChosenIntent;
	Out.WinningScore = Scoreboard.GetScore(ChosenIntent);
	Out.bIntentChanged = (ChosenIntent != PreviousDecision.ActiveIntent);
	Out.bWasUrgentOverride = bUrgent;
	Out.StartedTimeSeconds = Out.bIntentChanged ? Now : PreviousDecision.StartedTimeSeconds;
	Out.HoldElapsedSeconds = Out.bIntentChanged ? 0.f : HoldElapsed;
	Out.ReasonTag = bUrgent
		? FString::Printf(TEXT("Urgent:%s"), *Reasons[IntentToIndex(ChosenIntent)])
		: Reasons[IntentToIndex(ChosenIntent)];
	return Out;
}
