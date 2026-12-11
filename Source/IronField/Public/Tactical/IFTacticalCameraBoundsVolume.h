#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "IFTacticalCameraBoundsVolume.generated.h"

class UBoxComponent;

/**
 * Placed level actor that defines the tactical camera pan bounds in world XY.
 * AIFTacticalCameraRig derives its clamp rectangle from the first placed volume
 * (its box component world transform); when none is placed the rig editable
 * defaults remain authoritative. Scale the BoundsBox component in the level
 * to size the playable frame.
 */
UCLASS()
class IRONFIELD_API AIFTacticalCameraBoundsVolume : public AActor
{
	GENERATED_BODY()

public:
	AIFTacticalCameraBoundsVolume();

	/** World-space XY rectangle covered by BoundsBox (min/max of the transformed box corners). */
	void GetWorldBoundsXY(FVector2D& OutMin, FVector2D& OutMax) const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Tactical|Camera|Bounds")
	TObjectPtr<UBoxComponent> BoundsBox;
};
