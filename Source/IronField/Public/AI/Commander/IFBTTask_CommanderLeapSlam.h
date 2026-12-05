#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "IFBTTask_CommanderLeapSlam.generated.h"

struct FIFCommanderLeapSlamMemory
{
	float TimeoutAtTime = 0.f;
};

/**
 * Triggers the Dusk Commander's LeapSlam via UIFPlayerCombatComponent toward CombatTarget
 * and completes when the LeapSlam montage finishes.
 */
UCLASS()
class IRONFIELD_API UIFBTTask_CommanderLeapSlam : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UIFBTTask_CommanderLeapSlam();

	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FIFCommanderLeapSlamMemory); }
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

protected:
	UPROPERTY(EditAnywhere, Category = "Blackboard")
	FBlackboardKeySelector TargetKey;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "0.5"))
	float MaxExecutionSeconds = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "40.0"))
	float LeapStopDistanceCm = 110.f;
};
