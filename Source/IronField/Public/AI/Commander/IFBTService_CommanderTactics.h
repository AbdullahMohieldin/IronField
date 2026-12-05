#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTService.h"
#include "IFBTService_CommanderTactics.generated.h"

class AAIController;
class AIFDuskCommanderCharacter;
class AIFStructure;

struct FIFCommanderTacticsMemory
{
	FVector LastSampleLocation = FVector::ZeroVector;
	float StallElapsedSeconds = 0.f;
	bool bHasSampleLocation = false;
	bool bLowHpDecisionMade = false;
	bool bInRetreatMode = false;
};

/**
 * 0.25s zero-actor-tick tactical evaluation service for the Dusk Commander Behavior Tree.
 * Populates retreat state, nearest hostile target, blocking enemy structure (with NavMesh path
 * and stall detection, open-gate exclusion, and elevated-walkway host redirection), and combat windows.
 */
UCLASS()
class IRONFIELD_API UIFBTService_CommanderTactics : public UBTService
{
	GENERATED_BODY()

public:
	UIFBTService_CommanderTactics();

	virtual uint16 GetInstanceMemorySize() const override { return sizeof(FIFCommanderTacticsMemory); }

protected:
	virtual void InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const override;
	virtual void OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "200.0"))
	float CombatDetectRadiusCm = 1400.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "80.0"))
	float MeleeEngageRangeCm = 185.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "150.0"))
	float LeapSlamMinRangeCm = 200.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "200.0"))
	float LeapSlamMaxRangeCm = 380.f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "0.05", ClampMax = "0.6"))
	float RetreatHealthPercent = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "0.3", ClampMax = "0.95"))
	float RetreatRecoveryHealthPercent = 0.60f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RetreatChance = 0.65f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "0.1"))
	float StallDetectSeconds = 0.75f;

	UPROPERTY(EditAnywhere, Category = "Commander|Tactics", meta = (ClampMin = "5.0"))
	float StallDistanceThresholdCm = 25.f;
};
