#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "IFEconomySubsystem.generated.h"

class AIFStructure;
class UIFEconomyConfig;
class UIFStructureDataAsset;
enum class EIFPlacementInvalidReason : uint8;
enum class EIFStructureType : uint8;

/**
 * World-owned per-team economy ledger, Keep base income cycle timer, and event-driven balance delegates.
 * Zero tick; all periodic income runs on one economy cycle timer stopped on EndMatch and Deinitialize.
 */
UCLASS()
class IRONFIELD_API UIFEconomySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Events")
	FOnTeamResourceBalanceChanged OnResourceBalanceChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Events")
	FOnTeamResourceNetChanged OnResourceNetChanged;

	UPROPERTY(BlueprintAssignable, Category = "IronField|Economy|Events")
	FOnTeamStarvationChanged OnTeamStarvationChanged;

	// Called by AIFGameMode::BeginPlay. Safe defaults from UIFEconomyConfig CDO are used if InConfig is null.
	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	void InitializeConfig(const UIFEconomyConfig* InConfig);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	void StopEconomyCycle();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	const UIFEconomyConfig* GetEconomyConfig() const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	bool CanAfford(uint8 TeamId, EIFResourceType ResourceType, int32 Amount) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	bool CanAffordBundle(uint8 TeamId, const FIFResourceBundle& Cost) const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	bool Spend(uint8 TeamId, EIFResourceType ResourceType, int32 Amount);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	bool SpendBundle(uint8 TeamId, const FIFResourceBundle& Cost);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	void Add(uint8 TeamId, EIFResourceType ResourceType, int32 Amount);

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	void AddBundle(uint8 TeamId, const FIFResourceBundle& Amount);

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	int32 GetBalance(uint8 TeamId, EIFResourceType ResourceType) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	FIFResourceBundle GetTeamBalances(uint8 TeamId) const;

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	int32 GetNetPerCycle(uint8 TeamId, EIFResourceType ResourceType) const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy")
	void SetTeamStarving(uint8 TeamId, bool bStarving);

	UFUNCTION(BlueprintPure, Category = "IronField|Economy")
	bool IsTeamStarving(uint8 TeamId) const;

	// Records worker deposits so net-per-cycle reflects both Keep base income and active gathering.
	void RecordGatherDeposit(uint8 TeamId, EIFResourceType ResourceType, int32 Amount);

	FIFResourceBundle ResolveStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData = nullptr) const;
	FIFResourceBundle ComputeDemolishRefund(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData = nullptr) const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Build")
	AIFStructure* TryPlaceStructureForTeam(
		uint8 TeamId,
		UIFStructureDataAsset* StructureData,
		const FVector& Location,
		float YawDegrees,
		EIFPlacementInvalidReason& OutInvalidReason);

	int32 GetCompletedCycleCount() const { return CompletedCycleCount; }

private:
	void EnsureTeamInitialized(uint8 TeamId);
	void StartEconomyCycleTimer();
	void ExecuteEconomyCycle();
	void UpdateNetPerCycleForTeam(uint8 TeamId, const FIFResourceBundle& NewNet);
	int32 CountStandingKeepsForTeam(uint8 TeamId) const;

	UPROPERTY(Transient)
	TObjectPtr<const UIFEconomyConfig> ActiveConfig;

	TMap<uint8, FIFResourceBundle> TeamBalances;
	TMap<uint8, FIFResourceBundle> TeamNetPerCycle;
	TMap<uint8, FIFResourceBundle> CurrentCycleGatherDeposits;
	TSet<uint8> StarvingTeams;

	FTimerHandle EconomyCycleTimerHandle;
	int32 CompletedCycleCount = 0;
	bool bConfigInitialized = false;
	bool bLoggedMissingConfig = false;
};
