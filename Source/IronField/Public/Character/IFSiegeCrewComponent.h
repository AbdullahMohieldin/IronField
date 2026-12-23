#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "IFSiegeCrewComponent.generated.h"

class AIFUnitCharacter;

/**
 * Reusable crew-pushing component for mobile siege engines (Battering Ram now, Siege Tower in Pass D).
 * Zero actor/component tick; strictly timer-driven only while at least one crew unit is assigned.
 */
UCLASS(ClassGroup = (IronField), meta = (BlueprintSpawnableComponent))
class IRONFIELD_API UIFSiegeCrewComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UIFSiegeCrewComponent();

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Crew")
	bool AssignCrewUnit(AIFUnitCharacter* Unit);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Crew")
	void RemoveCrewUnit(AIFUnitCharacter* Unit);

	UFUNCTION(BlueprintCallable, Category = "IronField|Siege|Crew")
	void ReleaseAllCrew();

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	int32 GetAssignedCrewCount() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	int32 GetActivePushingCrewCount() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	bool CanOperate() const { return GetActivePushingCrewCount() >= MinCrewToOperate; }

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	float GetCrewSpeedMultiplier() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	bool HasOpenSlot() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Siege|Crew")
	int32 GetMaxCrewSlots() const { return LocalCrewSlotOffsets.Num(); }

	bool IsUnitAssigned(const AIFUnitCharacter* Unit) const;

	/** Minimum actively pushing crew units required before the siege engine can move or attack. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|SiegeCrew", meta = (ClampMin = "1"))
	int32 MinCrewToOperate = 2;

	/** Local push-slot offsets relative to the siege engine root (in open air behind the rear push-bar). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|SiegeCrew")
	TArray<FVector> LocalCrewSlotOffsets;

	/** Distance from the assigned world-space slot within which a crew unit counts as actively pushing (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|SiegeCrew", meta = (ClampMin = "40.0"))
	float SlotReachCm = 145.f;

	/** Distance from the siege engine or open slot at which an assigned Melee unit snaps/teleports into its slot (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|SiegeCrew", meta = (ClampMin = "80.0"))
	float BoardSnapDistanceCm = 280.f;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FCrewSlotAssignment
	{
		TWeakObjectPtr<AIFUnitCharacter> Unit;
		int32 SlotIndex = INDEX_NONE;
		FVector LastOrderedGoal = FVector::ZeroVector;
		bool bHasOrderedGoal = false;
		bool bIsBoarded = false;
	};

	bool IsEligibleCrewUnit(const AIFUnitCharacter* Unit) const;
	int32 FindFirstOpenSlotIndex() const;
	FVector GetWorldSlotLocation(int32 SlotIndex) const;
	void BoardUnitIntoSlot(FCrewSlotAssignment& Entry);
	void DetachUnitFromSlot(AIFUnitCharacter* Unit, bool bWasBoarded) const;
	void UpdateCrewSteering();
	void StartCrewTimer();
	void StopCrewTimer();
	void PruneInvalidCrew();

	TArray<FCrewSlotAssignment> AssignedCrew;
	FTimerHandle CrewUpdateTimerHandle;

	static constexpr float CrewUpdateIntervalSeconds = 0.25f;
};
