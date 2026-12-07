#pragma once

#include "CoreMinimal.h"
#include "AI/IFFormationTypes.h"

class AActor;
class AIFBaseCharacter;
class AIFUnitCharacter;
class AIFStructure;
class AIFTerritory;

enum class EIFCommanderStrategicPlan : uint8
{
	None,
	DefendKeep,
	DefendTerritory,
	Regroup,
	CaptureTerritory,
	EngageArmy,
	AttackKeep
};

struct FIFCommanderStrategyConfig
{
	float OpeningDefensiveDurationSeconds = 30.f;
	float MinPlanCommitSeconds = 8.f;
	float SwitchHysteresisMargin = 0.15f;
	float ThreatEngageRadiusCm = 1600.f;
	float KeepDefenseAlertRadiusCm = 1200.f;
	float KeepRecentDamageWindowSeconds = 8.f;
	float RegroupSpreadThresholdCm = 750.f;
	float OutnumberedRegroupRatio = 0.60f;
	float SiegeKeepOpportunityRadiusCm = 2000.f;
};

struct FIFCommanderStrategicPlan
{
	EIFCommanderStrategicPlan Type = EIFCommanderStrategicPlan::None;
	TWeakObjectPtr<AIFTerritory> TargetTerritory;
	TWeakObjectPtr<AActor> TargetActor;
	FVector ObjectiveLocation = FVector::ZeroVector;
	float Score = 0.f;
	double StartedTimeSeconds = -1000.0;

	void Reset()
	{
		Type = EIFCommanderStrategicPlan::None;
		TargetTerritory.Reset();
		TargetActor.Reset();
		ObjectiveLocation = FVector::ZeroVector;
		Score = 0.f;
		StartedTimeSeconds = -1000.0;
	}

	bool IsValidPlan() const
	{
		return Type != EIFCommanderStrategicPlan::None;
	}

	bool MatchesObjective(const FIFCommanderStrategicPlan& Other) const
	{
		if (Type != Other.Type)
		{
			return false;
		}
		if (TargetTerritory.Get() != Other.TargetTerritory.Get())
		{
			return false;
		}
		if (Type == EIFCommanderStrategicPlan::EngageArmy || Type == EIFCommanderStrategicPlan::AttackKeep)
		{
			return TargetActor.Get() == Other.TargetActor.Get();
		}
		return true;
	}
};

struct FIFCommanderBattlefieldSnapshot
{
	double WorldTimeSeconds = 0.0;
	bool bInOpeningPhase = false;

	bool bCommanderAlive = false;
	bool bCommanderRetreating = false;
	FVector CommanderLocation = FVector::ZeroVector;

	TArray<AIFUnitCharacter*> AliveFriendlyUnits;
	TArray<AIFBaseCharacter*> AliveEnemyCombatants;
	FVector ArmyCentroid = FVector::ZeroVector;
	float ArmyAverageSpreadCm = 0.f;

	bool bHasMainGroup = false;
	EIFFormationMarchState MainGroupMarchState = EIFFormationMarchState::IdleHolding;
	EIFFormationOrderType MainGroupOrderType = EIFFormationOrderType::Hold;

	TWeakObjectPtr<AIFTerritory> PrimaryFriendlyKeepTerritory;
	TWeakObjectPtr<AIFStructure> PrimaryFriendlyKeep;
	float FriendlyKeepHealthPercent = 1.f;
	float SecondsSinceFriendlyKeepDamaged = TNumericLimits<float>::Max();

	TWeakObjectPtr<AIFTerritory> ThreatenedKeepTerritory;
	TWeakObjectPtr<AIFBaseCharacter> NearestKeepInvader;
	int32 KeepInvaderCount = 0;
	bool bKeepRecentlyDamaged = false;
	bool bKeepFlagThreatened = false;

	TWeakObjectPtr<AIFTerritory> ThreatenedNonKeepTerritory;
	TWeakObjectPtr<AIFBaseCharacter> NearestTerritoryInvader;
	int32 TerritoryInvaderCount = 0;
	bool bNonKeepFlagThreatened = false;

	TWeakObjectPtr<AIFTerritory> BestNeutralTerritory;
	float BestNeutralDistCm = 0.f;

	TWeakObjectPtr<AIFTerritory> BestUnfortifiedEnemyTerritory;
	float BestUnfortifiedEnemyDistCm = 0.f;

	TWeakObjectPtr<AIFTerritory> BestEnemyKeepTerritory;
	TWeakObjectPtr<AIFStructure> BestEnemyKeep;
	float BestEnemyKeepDistCm = 0.f;

	TWeakObjectPtr<AIFBaseCharacter> NearestLocalEnemyThreat;
	float NearestLocalEnemyThreatDistCm = 0.f;
	int32 LocalEnemyThreatCount = 0;

	float EconomicExpansionBonus = 0.f;
};

class IRONFIELD_API FIFCommanderStrategicEvaluator
{
public:
	static const TCHAR* PlanToString(EIFCommanderStrategicPlan PlanType);
	static bool IsEmergencyPlan(EIFCommanderStrategicPlan PlanType);

	static bool IsPlanStillValid(
		const FIFCommanderStrategicPlan& Plan,
		const FIFCommanderBattlefieldSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config);

	static FIFCommanderStrategicPlan Evaluate(
		const FIFCommanderBattlefieldSnapshot& Snapshot,
		const FIFCommanderStrategicPlan& CurrentPlan,
		const FIFCommanderStrategyConfig& Config,
		bool bEmergencyTriggered = false);
};
