#pragma once

#include "CoreMinimal.h"

class AAIController;
class AIFStructure;
class APawn;
class UWorld;

/**
 * Shared utility-scored breach target selector used by both AIFDuskCommanderAIController (troop macro orders)
 * and UIFBTService_CommanderTactics (Commander personal BT) so soldiers and Commander pick consistent,
 * sticky, nearby breach points instead of flapping when enemies shift behind walls.
 */
namespace IFCommanderBreach
{
	constexpr float MaxSearchRadiusCm = 1100.f;
	constexpr float CurrentTargetKeepRadiusCm = 1350.f;
	constexpr float ElevatedStructureRedirectZCm = 130.f;
	constexpr float PathEndGapBlockedThresholdCm = 220.f;

	// Scoring weights (higher score = better breach target).
	constexpr float HpNormalizationReference = 1500.f;
	constexpr float MaxHpEfficiencyScore = 100.f;
	constexpr float DamageProgressWeight = 35.f;
	constexpr float ClosedGateBonus = 20.f;
	constexpr float ContinuityBaseBonus = 45.f;
	constexpr float ContinuityDamageBonus = 55.f;
	constexpr float DirectSweepBonus = 15.f;
	constexpr float ProximityPenaltyPerCm = 0.06f;
	constexpr float DetourPenaltyPerCm = 0.05f;

	AIFStructure* ResolveValidEnemyStructure(
		const APawn& QueryPawn,
		const FVector& ReferenceLoc,
		AIFStructure* Candidate,
		const AIFStructure* ExcludedStructure = nullptr);

	FVector ComputeStructureApproachLocation(
		UWorld& World,
		const FVector& FromLocation,
		const AIFStructure& Structure,
		float StandOffCm = 36.f);

	AIFStructure* SelectBestBlockingStructure(
		UWorld& World,
		const APawn& QueryPawn,
		const AAIController& AIController,
		const FVector& OriginLocation,
		const FVector& GoalLocation,
		AIFStructure* CurrentBreachTarget = nullptr,
		bool bForceSearchWhenStalled = false,
		const AIFStructure* ExcludedStructure = nullptr);
}
