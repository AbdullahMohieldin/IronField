#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "IFEconomyStructure.generated.h"

class UIFGatherNodeComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Base class for buildable economy structures (Farm, GoldMine) sharing UIFGatherNodeComponent,
 * swappable placeholder mesh, AIFEconomyBonusZone multiplier detection, and worker release on destruction.
 */
UCLASS()
class IRONFIELD_API AIFEconomyStructure : public AIFStructure
{
	GENERATED_BODY()

public:
	AIFEconomyStructure();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Structure")
	UIFGatherNodeComponent* GetGatherNodeComponent() const { return GatherNodeComponent; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|Structure")
	void RefreshBonusZoneMultiplier();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnStructureRelocated() override;
	virtual void OnStructureDestroyedFeedback() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Structure")
	TObjectPtr<UIFGatherNodeComponent> GatherNodeComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Structure")
	TObjectPtr<UStaticMeshComponent> PlaceholderMeshComponent;

	// Swappable placeholder mesh so art can be imported later without code changes.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Structure")
	TObjectPtr<UStaticMesh> PlaceholderMesh;
};

UCLASS()
class IRONFIELD_API AIFFarmStructure : public AIFEconomyStructure
{
	GENERATED_BODY()

public:
	AIFFarmStructure();

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::Farm; }
};

UCLASS()
class IRONFIELD_API AIFGoldMineStructure : public AIFEconomyStructure
{
	GENERATED_BODY()

public:
	AIFGoldMineStructure();

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::GoldMine; }
};
