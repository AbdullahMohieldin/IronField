#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "GameFramework/Actor.h"
#include "UObject/SoftObjectPtr.h"
#include "IFEconomyBonusZone.generated.h"

class AIFStructure;
class UBoxComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EIFBonusPadHighlightState : uint8
{
	Normal,
	Highlighted,
	Dimmed
};

/**
 * Territory resource pad / energy vent bonus volume (Supplies pad or Power vent).
 * Zero tick; displays a non-colliding ground pad visual and boosts matching AIFEconomyStructure yields.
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
	void SetResourceType(EIFResourceType InType);

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	float GetBonusMultiplier() const { return Multiplier; }

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|BonusZone")
	void SetBonusMultiplier(float InMultiplier) { Multiplier = FMath::Max(1.f, InMultiplier); }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	UBoxComponent* GetZoneBounds() const { return ZoneBounds; }

	UFUNCTION(BlueprintPure, Category = "IronField|Economy|BonusZone")
	bool ContainsPoint2D(const FVector& WorldLocation) const;

	bool IsOccupiedByEconomyStructure(const UWorld* World, const AIFStructure* IgnoredStructure = nullptr) const;

	UFUNCTION(BlueprintCallable, Category = "IronField|Economy|BonusZone|Visuals")
	void SetPlacementHighlightState(EIFBonusPadHighlightState NewState);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|BonusZone")
	TObjectPtr<UBoxComponent> ZoneBounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	TObjectPtr<UStaticMeshComponent> PadVisualMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|BonusZone")
	EIFResourceType ResourceType = EIFResourceType::Power;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|BonusZone", meta = (ClampMin = "1.0"))
	float Multiplier = 1.75f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	TSoftObjectPtr<UStaticMesh> SuppliesPadMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	TSoftObjectPtr<UStaticMesh> PowerPadMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	TSoftObjectPtr<UMaterialInterface> PadGlowMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	FLinearColor SuppliesPadColor = FLinearColor(0.95f, 0.62f, 0.10f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	FLinearColor PowerPadColor = FLinearColor(0.10f, 0.78f, 1.0f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals", meta = (ClampMin = "0.0"))
	float PadEmissiveIntensity = 3.0f;

private:
	void ApplyPadVisuals();
	void RefreshHighlightVisual();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PadGlowMID;

	EIFBonusPadHighlightState HighlightState = EIFBonusPadHighlightState::Normal;
};
