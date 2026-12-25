#pragma once

#include "CoreMinimal.h"
#include "AI/Commander/IFBasePlacementPlanner.h"
#include "AI/Commander/IFCommanderSnapshot.h"
#include "AI/Commander/IFCommanderUtilityBrain.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"

class AIFStructure;
class AIFTerritory;
class UWorld;

/**
 * 4-Tier independent economy & construction ledger executed every macro tick:
 *  Tier 0: Food Upkeep Guard (ProjectedNetFood < 6 or starving -> pin Farm, pause non-emergency recruiting)
 *  Tier 1: Single active Build Goal with 15s Virtual Resource Escrow + backoff release
 *  Tier 2: Role-deficit recruitment via UIFRecruitmentSubsystem::RequestRecruitById
 *  Tier 3: Reactive StartRepair() on highest-priority damaged structure out of active combat
 */
class IRONFIELD_API FIFCommanderEconomyPlanner
{
public:
	static constexpr double EscrowTimeoutSeconds = 15.0;
	static constexpr int32 MinProjectedNetFood = 6;

	void Reset();

	void ExecuteMacroTick(
		UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const FIFCommanderPresetProfile& Preset,
		EIFCommanderIntent ActiveIntent);

	bool HasActiveBuildGoal() const { return bHasActiveBuildGoal; }
	EIFStructureType GetActiveBuildGoalType() const { return ActiveBuildGoalType; }
	FString GetActiveBuildGoalSummary(double NowSeconds) const;
	FIFResourceBundle GetActiveEscrowCost() const { return bHasActiveBuildGoal ? ActiveEscrowCost : FIFResourceBundle(); }
	bool IsFoodGuardActive() const { return bFoodGuardActive; }

private:
	bool PinBuildGoal(
		const UWorld* World,
		EIFStructureType GoalType,
		double NowSeconds,
		AIFTerritory* PreferredTerritory = nullptr);
	void ClearBuildGoal();

	bool SelectNextBuildGoal(
		const UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const FIFCommanderPresetProfile& Preset,
		EIFCommanderIntent ActiveIntent,
		EIFStructureType& OutGoalType,
		AIFTerritory*& OutPreferredTerritory) const;

	void ExecuteTier2Recruitment(
		UWorld* World,
		const FIFCommanderSnapshot& Snapshot,
		const FIFCommanderPresetProfile& Preset,
		bool bEmergencyOnly);

	void ExecuteTier3ReactiveRepair(
		UWorld* World,
		const FIFCommanderSnapshot& Snapshot) const;

	FIFBasePlacementPlanner PlacementPlanner;

	bool bHasActiveBuildGoal = false;
	bool bFoodGuardActive = false;
	EIFStructureType ActiveBuildGoalType = EIFStructureType::Barracks;
	TWeakObjectPtr<AIFTerritory> ActiveBuildGoalTerritory;
	FIFResourceBundle ActiveEscrowCost;
	double EscrowStartTimeSeconds = -1000.0;
};
