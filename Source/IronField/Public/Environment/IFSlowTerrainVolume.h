#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IFSlowTerrainVolume.generated.h"

class UBoxComponent;
class UPrimitiveComponent;
class AIFBaseCharacter;

/**
 * Zero-Idle-Tick overlap volume (e.g., mud ford, marsh) that applies a movement speed multiplier
 * to overlapping AIFBaseCharacter actors, including MOVE_NavWalking AI units.
 */
UCLASS()
class IRONFIELD_API AIFSlowTerrainVolume : public AActor
{
	GENERATED_BODY()

public:
	AIFSlowTerrainVolume();

	UFUNCTION(BlueprintPure, Category = "IronField|Terrain")
	float GetSpeedMultiplier() const { return SpeedMultiplier; }

	UFUNCTION(BlueprintPure, Category = "IronField|Terrain")
	UBoxComponent* GetSlowVolumeBox() const { return SlowVolumeBox; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Terrain|Components")
	TObjectPtr<UBoxComponent> SlowVolumeBox;

	/** Movement speed multiplier applied while inside this volume (0.50 = half speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Terrain", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float SpeedMultiplier = 0.50f;

private:
	void ConfigureOverlapCollision();

	UFUNCTION()
	void HandleVolumeBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleVolumeEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	TSet<TWeakObjectPtr<AIFBaseCharacter>> TrackedCharacters;
};
