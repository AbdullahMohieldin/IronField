#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTTaskNode.h"
#include "IFBTTask_CommanderBreakStructure.generated.h"

struct FIFCommanderBreakStructMemory
{
	float NextSwingTime = 0.f;
};

/**
 * Faces the nearest surface point of BlockingStructure and swings via UIFPlayerCombatComponent
 * until the structure is destroyed or the task is aborted.
 */
UCLASS()
class IRONFIELD_API UIFBTTask_CommanderBreakStructure : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UIFBTTask_CommanderBreakStructure();

	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FIFCommanderBreakStructMemory); }
	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

protected:
	UPROPERTY(EditAnywhere, Category = "Blackboard")
	FBlackboardKeySelector StructureKey;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "80.0"))
	float MaxStructureReachCm = 150.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Combat", meta = (ClampMin = "0.1"))
	float SwingInputIntervalSeconds = 0.24f;
};
