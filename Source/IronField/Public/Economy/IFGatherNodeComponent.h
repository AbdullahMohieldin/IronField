#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Economy/IFEconomyTypes.h"
#include "IFGatherNodeComponent.generated.h"

class AIFWorker;

/**
 * Shared zero-tick gather node component attached to both map resource nodes (AIFResourceNode)
 * and buildable economy structures (Farm, GoldMine) so UIFWorkerSubsystem talks to one component.
 */
UCLASS(ClassGroup = (IronField), meta = (BlueprintSpawnableComponent))
class IRONFIELD_API UIFGatherNodeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UIFGatherNodeComponent();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	EIFResourceType GetResourceType() const { return ResourceType; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Gather")
	void SetResourceType(EIFResourceType InResourceType) { ResourceType = InResourceType; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetMaxWorkers() const { return MaxWorkers; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	float GetGatherDurationSeconds() const { return GatherDurationSeconds; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetYieldPerTrip() const { return YieldPerTrip; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	float GetBonusMultiplier() const { return BonusMultiplier; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Gather")
	void SetBonusMultiplier(float InMultiplier) { BonusMultiplier = FMath::Max(1.f, InMultiplier); }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetEffectiveYieldPerTrip() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	float GetGatherInteractRadius() const { return GatherInteractRadius; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetAssignedWorkerCount() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	bool HasFreeSlot() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	bool IsWorkerAssigned(const AIFWorker* Worker) const;

	bool TryAssignWorker(AIFWorker* Worker);
	void ReleaseWorker(AIFWorker* Worker);
	void ReleaseAllWorkers();
	void PruneInvalidWorkers();

	bool IsAvailableForTeam(uint8 TeamId) const;
	FVector GetGatherApproachLocation(const FVector& FromLocation) const;
	const TArray<TWeakObjectPtr<AIFWorker>>& GetAssignedWorkers() const { return AssignedWorkers; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	bool IsDepletable() const { return bIsDepletable; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	bool IsDepleted() const { return bIsDepletable && RemainingResourceAmount <= 0; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetRemainingResourceAmount() const { return RemainingResourceAmount; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Gather")
	int32 GetMaxResourceAmount() const { return MaxResourceAmount; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Gather")
	int32 ConsumeResource(int32 RequestedAmount);

	void SetDepletableConfig(bool bInDepletable, int32 InMaxAmount);
	void TriggerGatherHitFeedback(const FVector& HitLocation);
	void ApplyConfigDefaults();
	void ConfigureDefaults(EIFResourceType InType, int32 InYieldPerTrip, int32 InMaxWorkers = 3, float InDurationSeconds = 4.f);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather")
	EIFResourceType ResourceType = EIFResourceType::Wood;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "1"))
	int32 MaxWorkers = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "0.5"))
	float GatherDurationSeconds = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "1"))
	int32 YieldPerTrip = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "1.0"))
	float BonusMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "50.0"))
	float GatherInteractRadius = 95.f;

	// When true, pulls duration/yield/max-workers from UIFEconomyConfig on BeginPlay unless overridden.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather")
	bool bApplyEconomyConfigDefaults = true;

	// True for harvestable map Trees and Rocks; false for infinite economy structures (Farm, GoldMine).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather")
	bool bIsDepletable = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Gather", meta = (ClampMin = "1", EditCondition = "bIsDepletable"))
	int32 MaxResourceAmount = 100;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "IronField|Economy|Gather")
	int32 RemainingResourceAmount = 100;

private:
	TArray<TWeakObjectPtr<AIFWorker>> AssignedWorkers;
};
