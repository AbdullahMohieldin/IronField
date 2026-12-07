#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IFResourceNode.generated.h"

class UGeometryCollection;
class UGeometryCollectionComponent;
class UIFGatherNodeComponent;
class UParticleSystem;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Depletable map resource node (Tree for Wood, Rock for Stone) with swappable mesh,
 * gather impact VFX, and Chaos Geometry Collection fracture on depletion.
 * Zero tick; delegates gathering slots and remaining capacity to UIFGatherNodeComponent.
 */
UCLASS()
class IRONFIELD_API AIFResourceNode : public AActor
{
	GENERATED_BODY()

public:
	AIFResourceNode();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Node")
	UIFGatherNodeComponent* GetGatherNodeComponent() const { return GatherNodeComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Node")
	UStaticMeshComponent* GetNodeMeshComponent() const { return NodeMeshComponent; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|Node")
	bool IsNodeDepleted() const { return bHasDepleted; }

	void PlayGatherHitVFX(const FVector& HitLocation);
	void HandleDepleted();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node")
	TObjectPtr<UStaticMeshComponent> NodeMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node")
	TObjectPtr<UIFGatherNodeComponent> GatherNodeComponent;

	// Swappable mesh so tree/rock art can be changed per instance or Blueprint.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node")
	TObjectPtr<UStaticMesh> PlaceholderMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node|VFX")
	TSoftObjectPtr<UParticleSystem> GatherHitVFX;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node|VFX", meta = (ClampMin = "0.1"))
	float GatherHitVFXScale = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node|Destruction")
	TSoftObjectPtr<UGeometryCollection> FracturedGeometryCollection;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node|Destruction", meta = (ClampMin = "0.5"))
	float DestructionLifeSpanSeconds = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Economy|Node|Destruction", meta = (ClampMin = "0.0"))
	float FractureImpulseStrength = 350.f;

private:
	UPROPERTY(Transient)
	TObjectPtr<UGeometryCollectionComponent> SpawnedFractureComponent;

	bool bHasDepleted = false;
};
