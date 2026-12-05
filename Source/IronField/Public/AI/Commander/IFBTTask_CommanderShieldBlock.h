#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "IFBTTask_CommanderShieldBlock.generated.h"

struct FIFCommanderShieldBlockMemory
{
	float BlockEndTime = 0.f;
};

/**
 * Raises the Dusk Commander's directional shield block via UIFPlayerCombatComponent
 * for a defensive window while facing CombatTarget, and cleanly releases block on completion or abort.
 */
UCLASS()
class IRONFIELD_API UIFBTTask_CommanderShieldBlock : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UIFBTTask_CommanderShieldBlock();

	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FIFCommanderShieldBlockMemory); }
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

protected:
	UPROPERTY(EditAnywhere, Category = "Blackboard")
	FBlackboardKeySelector TargetKey;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "0.2"))
	float BlockDurationSeconds = 0.75f;
};
