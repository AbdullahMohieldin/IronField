#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "IFBarracksStructure.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * Dedicated military production structure (Barracks).
 * Recruits Soldiers and future military unit types via UIFRecruitmentSubsystem.
 * Zero tick; uses swappable placeholder mesh and inherits standard AIFStructure bounds/health/team rules.
 */
UCLASS()
class IRONFIELD_API AIFBarracksStructure : public AIFStructure
{
	GENERATED_BODY()

public:
	AIFBarracksStructure();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::Barracks; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Structure|Barracks")
	TObjectPtr<UStaticMeshComponent> PlaceholderMeshComponent;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Barracks")
	TObjectPtr<UStaticMesh> PlaceholderMesh;
};
