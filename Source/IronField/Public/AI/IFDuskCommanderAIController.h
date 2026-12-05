#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFDuskCommanderAIController.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFSoldierCharacter;
class AIFStructure;
class AIFTerritory;
class UBehaviorTree;
class UIFFormationSubsystem;

enum class EIFCommanderGroupIntent : uint8
{
	None,
	DefendKeep,
	EngageEnemy,
	EscortCommander,
	CaptureFlag,
	BreachStructure,
	SiegeKeep,
	AdvanceObjective
};

struct FIFCommanderGroupOrderState
{
	int32 GroupId = INDEX_NONE;
	EIFCommanderGroupIntent LastIntent = EIFCommanderGroupIntent::None;
	TWeakObjectPtr<AActor> LastTargetActor;
	FVector LastMoveLocation = FVector::ZeroVector;
	EIFTacticalFormationType LastFormation = EIFTacticalFormationType::Line;
	int32 LastMemberCount = 0;

	void Reset()
	{
		GroupId = INDEX_NONE;
		LastIntent = EIFCommanderGroupIntent::None;
		LastTargetActor.Reset();
		LastMoveLocation = FVector::ZeroVector;
		LastFormation = EIFTacticalFormationType::Line;
		LastMemberCount = 0;
	}
};

/**
 * Hybrid AI controller for the Dusk Enemy Commander:
 * - Personal combat runs through a standard UE Behavior Tree (BT_DuskCommander + BB_DuskCommander)
 *   driven by UIFBTService_CommanderTactics (0.25s) and lean C++ UBTTaskNodes.
 * - Strategic macro command runs on a zero-actor-tick 2.0s timer issuing dynamic single- or two-group
 *   formation orders (Defend Keep, Engage Dawn Army/Hero, Escort Commander, Split Capture Detachment,
 *   Breach Blocking Structures, Siege Dawn Keep) via UIFFormationSubsystem with anti-spam hysteresis.
 */
UCLASS()
class IRONFIELD_API AIFDuskCommanderAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFDuskCommanderAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	void HandleCommanderDied();
	void HandleCommanderRespawned();

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Commander|AI")
	TObjectPtr<UBehaviorTree> CommanderBehaviorTree;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|AI", meta = (ClampMin = "0.5"))
	float StrategicDecisionIntervalSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "4"))
	int32 MinSoldiersForSplit = 8;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "0.4", ClampMax = "0.85"))
	float MainForceSplitRatio = 0.65f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "400.0"))
	float ThreatEngageRadiusCm = 1600.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "250.0"))
	float EscortRallyDistanceCm = 650.f;

	UPROPERTY(EditDefaultsOnly, Category = "IronField|Commander|Strategy", meta = (ClampMin = "400.0"))
	float KeepDefenseAlertRadiusCm = 1200.f;

private:
	void StartCommanderBehaviorTree();
	void StopCommanderBehaviorTree(const FString& Reason);
	void ClearTransientBlackboardKeys();

	void StartStrategicTimer();
	void StopStrategicTimer();
	void TickStrategicDecision();

	void GatherAliveUnits(TArray<AIFSoldierCharacter*>& OutDuskSoldiers, TArray<AIFBaseCharacter*>& OutDawnUnits) const;
	FVector ComputeCentroid(const TArray<AIFSoldierCharacter*>& Soldiers) const;
	AIFTerritory* SelectStrategicObjective(const FVector& CommanderLoc, bool& bOutDefendingOwnKeep) const;
	AIFTerritory* FindUnownedCaptureTerritory(const FVector& ReferenceLoc) const;
	AIFBaseCharacter* FindNearestDawnThreat(const TArray<AIFBaseCharacter*>& DawnUnits, const FVector& ReferenceLoc, float MaxRadiusCm) const;
	AIFStructure* FindBlockingStructureForGroup(
		const FVector& GroupCentroid,
		const FVector& GoalLocation,
		AIFStructure* CurrentBreachTarget,
		const AIFStructure* ExcludedStructure = nullptr) const;

	bool EnsureGroupMembership(
		UIFFormationSubsystem& FormationSubsystem,
		FIFCommanderGroupOrderState& GroupState,
		const TArray<AIFSoldierCharacter*>& DesiredMembers,
		EIFTacticalFormationType DefaultFormation);

	void IssueGroupAttackWithHysteresis(
		UIFFormationSubsystem& FormationSubsystem,
		FIFCommanderGroupOrderState& GroupState,
		const TArray<AIFSoldierCharacter*>& Members,
		EIFCommanderGroupIntent Intent,
		AActor* TargetActor,
		EIFTacticalFormationType Formation,
		const TCHAR* GroupLabel);

	void IssueGroupMoveWithHysteresis(
		UIFFormationSubsystem& FormationSubsystem,
		FIFCommanderGroupOrderState& GroupState,
		const TArray<AIFSoldierCharacter*>& Members,
		EIFCommanderGroupIntent Intent,
		const FVector& Destination,
		const FVector& ForwardDir,
		EIFTacticalFormationType Formation,
		const TCHAR* GroupLabel);

	void IssueGroupEscortWithHysteresis(
		UIFFormationSubsystem& FormationSubsystem,
		FIFCommanderGroupOrderState& GroupState,
		const TArray<AIFSoldierCharacter*>& Members,
		AActor* EscortTarget,
		const TCHAR* GroupLabel);

	FTimerHandle StrategicDecisionTimerHandle;
	FIFCommanderGroupOrderState MainGroupState;
	FIFCommanderGroupOrderState DetachmentGroupState;
	bool bWasSplitLastTick = false;
};
