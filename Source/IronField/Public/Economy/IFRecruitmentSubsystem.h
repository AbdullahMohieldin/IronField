#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomyTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "IFRecruitmentSubsystem.generated.h"

class AActor;
class AIFBaseCharacter;
class AIFStructure;
class AIFUnitCharacter;
class UCapsuleComponent;

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFRecruitQueueEntry
{
	GENERATED_BODY()

	// Stable for the lifetime of the entry, even as earlier entries finish or are cancelled.
	UPROPERTY(BlueprintReadOnly, Category = "IronField|Recruitment")
	int32 EntryId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	FName UnitId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	EIFRecruitUnitType UnitType = EIFRecruitUnitType::CombatUnit;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	TWeakObjectPtr<AIFStructure> ProducerStructure;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	FIFResourceBundle PaidCost;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	float DurationSeconds = 5.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Recruitment")
	float ElapsedSeconds = 0.f;
};

struct FIFProducerQueueState
{
	uint8 TeamId = 255;
	TArray<FIFRecruitQueueEntry> Entries;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRecruitmentQueueChanged, uint8, TeamId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnRecruitmentProgressUpdated,
	AIFStructure*,
	Producer,
	uint8,
	TeamId,
	float,
	Progress);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnUnitRecruited,
	uint8,
	TeamId,
	EIFRecruitUnitType,
	UnitType,
	AIFBaseCharacter*,
	SpawnedUnit);

/**
 * Shared authoritative recruitment subsystem for every active faction.
 * Supports independent per-producer queues (Barracks for Military units),
 * data-driven unit production definitions extensible to future unit types,
 * safe NavMesh spawning outside producer footprints, and full refund on destruction or spawn failure.
 * Zero Actor Tick; runs a single 0.25s timer only while at least one producer queue is active.
 */
UCLASS()
class IRONFIELD_API UIFRecruitmentSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Recruitment|Events")
	FOnRecruitmentQueueChanged OnRecruitmentQueueChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Recruitment|Events")
	FOnRecruitmentProgressUpdated OnRecruitmentProgressUpdated;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Recruitment|Events")
	FOnUnitRecruited OnUnitRecruited;

	// Primary data-driven API (supports CombatUnit and any future unit definitions).
	UFUNCTION(BlueprintCallable, Category = "IronField|Recruitment")
	bool RequestRecruitById(uint8 TeamId, FName UnitId, AIFStructure* OptionalProducer = nullptr);

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	bool CanRecruitById(uint8 TeamId, FName UnitId, AIFStructure* OptionalProducer = nullptr) const;

	bool CancelActiveRecruitment(uint8 TeamId, AIFStructure* Producer);
	void CancelAllQueuesForTeam(uint8 TeamId);

	UFUNCTION(BlueprintCallable, Category = "IronField|Recruitment")
	bool CancelRecruitment(uint8 TeamId, AIFStructure* Producer, int32 EntryId);

	// Convenience overloads for existing CombatUnit callers.
	UFUNCTION(BlueprintCallable, Category = "IronField|Recruitment")
	bool RequestRecruit(uint8 TeamId, EIFRecruitUnitType UnitType, AIFStructure* OptionalProducer = nullptr);

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	bool CanRecruit(uint8 TeamId, EIFRecruitUnitType UnitType, AIFStructure* OptionalProducer = nullptr) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	bool ResolveUnitDefinition(FName UnitId, FIFUnitProductionDefinition& OutDefinition) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	void GetAvailableDefinitionsForProducer(const AIFStructure* Producer, TArray<FIFUnitProductionDefinition>& OutDefinitions) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	FIFResourceBundle GetRecruitCostById(FName UnitId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	FIFResourceBundle GetRecruitCost(EIFRecruitUnitType UnitType) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	float GetRecruitDurationSeconds() const;

	// Per-producer queue queries (used by UI and AI).
	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	int32 GetProducerQueuedCount(const AIFStructure* Producer) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	bool GetProducerActiveProduction(const AIFStructure* Producer, FName& OutUnitId, float& OutProgress) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	void GetProducerQueue(const AIFStructure* Producer, TArray<FIFRecruitQueueEntry>& OutEntries) const;

	// Per-team aggregate queue queries (across all producers owned by TeamId).
	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	int32 GetQueuedCountById(uint8 TeamId, FName UnitId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	int32 GetQueuedCount(uint8 TeamId, EIFRecruitUnitType UnitType) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	int32 GetTotalQueuedCount(uint8 TeamId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	float GetActiveProductionProgress(uint8 TeamId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Recruitment")
	bool HasActiveProduction(uint8 TeamId, EIFRecruitUnitType& OutUnitType, float& OutProgress) const;

	// Producer discovery helpers.
	void FindValidProducersForTeam(uint8 TeamId, EIFProductionCapability Capability, TArray<AIFStructure*>& OutProducers) const;
	AIFStructure* FindBestProducerForTeam(uint8 TeamId, EIFProductionCapability Capability) const;

	// Spawns configured starting builder Workers outside a pre-placed active faction Keep.
	int32 SpawnStartingWorkersForKeep(AIFStructure* KeepStructure);

	static constexpr int32 MaxQueueSizePerProducer = 20;

private:
	UFUNCTION()
	void HandleProducerDestroyed(AIFStructure* DestroyedStructure, AActor* KillerActor);

	void EnsureProductionTimerRunning();
	void StopProductionTimer();
	void TickProduction();

	TSubclassOf<AIFBaseCharacter> ResolveUnitClass(uint8 TeamId, const FIFUnitProductionDefinition& Def) const;
	bool IsValidProducerForCapability(const AIFStructure* Producer, uint8 TeamId, EIFProductionCapability Capability) const;
	AIFStructure* ResolveProducerForRequest(uint8 TeamId, EIFProductionCapability Capability, AIFStructure* OptionalProducer) const;
	bool ComputeSafeSpawnTransform(const AIFStructure& Producer, const FIFUnitProductionDefinition& Def,
		const UCapsuleComponent& Capsule, FTransform& OutTransform) const;
	bool ComputeNonOverlappingRallyPoint(const AIFStructure& Producer, const AIFUnitCharacter& Unit,
		int32 SlotIndex, FVector& OutRallyLocation, float& OutFacingYaw) const;
	AIFBaseCharacter* SpawnRecruitedUnit(UClass* UnitClass, uint8 TeamId, const FIFUnitProductionDefinition& Def,
		const AIFStructure& Producer, const FTransform& SpawnTransform);
	void RefundBundle(uint8 TeamId, const FIFResourceBundle& Bundle);
	void CancelAndRefundProducerQueue(AIFStructure* Producer);
	bool HasAnyQueuedEntries() const;

	TMap<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState> ProducerQueues;
	int32 NextEntryId = 1;
	TMap<TObjectKey<const AIFStructure>, int32> ProducerRallyCounters;
	TSet<TWeakObjectPtr<AIFStructure>> BoundProducers;
	FTimerHandle ProductionTimerHandle;

	static constexpr float ProductionTickIntervalSeconds = 0.25f;
};
