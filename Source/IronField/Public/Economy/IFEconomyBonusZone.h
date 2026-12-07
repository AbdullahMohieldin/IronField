#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "GameFramework/Actor.h"
#include "IFEconomyBonusZone.generated.h"

class UBoxComponent;

/**
 * Territory bonus volume (e.g., fertile soil for Farms, rich vein for Gold Mines).
 * Zero tick; queried by AIFEconomyStructure on placement and relocation.
 */
UCLASS()
class IRONFIELD_API AIFEconomyBonusZone : public AActor
{
	GENERATED_BODY()

public:
	AIFEconomyBonusZone();

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	EIFResourceType GetResourceType() const { return ResourceType; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|BonusZone")
	void SetResourceType(EIFResourceType InType) { ResourceType = InType; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	float GetBonusMultiplier() const { return Multiplier; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|BonusZone")
	void SetBonusMultiplier(float InMultiplier) { Multiplier = FMath::Max(1.f, InMultiplier); }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	UBoxComponent* GetZoneBounds() const { return ZoneBounds; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	bool ContainsPoint2D(const FVector& WorldLocation) const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|BonusZone")
	TObjectPtr<UBoxComponent> ZoneBounds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|BonusZone")
	EIFResourceType ResourceType = EIFResourceType::Food;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|BonusZone", meta = (ClampMin = "1.0"))
	float Multiplier = 1.5f;
};
