#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "GameFramework/Actor.h"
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
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|BonusZone")
	TObjectPtr<UBoxComponent> ZoneBounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Economy|BonusZone|Visuals")
	TObjectPtr<UStaticMeshComponent> PadVisualMesh;

	/** Resource type boosted when a matching economy structure is placed on this pad. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Bonus Pad")
	EIFResourceType ResourceType = EIFResourceType::Power;

	/** Yield multiplier applied to a matching Supply Bay or Power Extractor built on this pad (e.g., 1.75 = +75%). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy|Bonus Pad", meta = (ClampMin = "1.0", DisplayName = "Yield Multiplier"))
	float Multiplier = 1.75f;

	/** Optional Supplies pad mesh override (hard reference); leave unset when PadVisualMesh is authored directly in the Blueprint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Economy|Bonus Pad|Visuals")
	TObjectPtr<UStaticMesh> SuppliesPadMeshHard;

	/** Optional Power pad mesh override (hard reference); leave unset when PadVisualMesh is authored directly in the Blueprint. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Economy|Bonus Pad|Visuals")
	TObjectPtr<UStaticMesh> PowerPadMeshHard;

	/** Saved Material Instance applied to the PadGlow slot when ResourceType is Supplies. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Bonus Pad|Visuals")
	TObjectPtr<UMaterialInterface> SuppliesPadGlowMaterialHard;

	/** Saved Material Instance applied to the PadGlow slot when ResourceType is Power. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Economy|Bonus Pad|Visuals")
	TObjectPtr<UMaterialInterface> PowerPadGlowMaterialHard;

	/** Base emissive strength for the pad glow material (scaled up during build-mode highlight). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, AdvancedDisplay, Category = "IronField|Economy|Bonus Pad|Visuals", meta = (ClampMin = "0.0"))
	float PadEmissiveIntensity = 3.0f;

private:
	void ApplyPadVisuals();
	void RefreshHighlightVisual();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PadGlowMID;

	EIFBonusPadHighlightState HighlightState = EIFBonusPadHighlightState::Normal;
};
