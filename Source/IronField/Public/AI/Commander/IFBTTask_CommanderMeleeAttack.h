#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "IFBTTask_CommanderMeleeAttack.generated.h"

struct FIFCommanderMeleeTaskMemory
{
	float NextComboInputTime = 0.f;
	bool bStartedAttack = false;
};

/**
 * Executes the Dusk Commander's 3-hit melee combo via UIFPlayerCombatComponent against CombatTarget.
 */
UCLASS()
class IRONFIELD_API UIFBTTask_CommanderMeleeAttack : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UIFBTTask_CommanderMeleeAttack();

	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FIFCommanderMeleeTaskMemory); }
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

protected:
	UPROPERTY(EditAnywhere, Category = "Blackboard")
	FBlackboardKeySelector TargetKey;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "80.0"))
	float MaxMeleeRangeCm = 210.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "0.1"))
	float ComboInputIntervalSeconds = 0.22f;
};
