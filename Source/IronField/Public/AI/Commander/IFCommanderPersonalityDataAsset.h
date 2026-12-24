#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "IFCommanderPersonalityDataAsset.generated.h"

UENUM(BlueprintType)
enum class EIFCommanderPersonalityPreset : uint8
{
	Balanced   UMETA(DisplayName = "Balanced"),
	Aggressive UMETA(DisplayName = "Aggressive"),
	Defensive  UMETA(DisplayName = "Defensive")
};

/** Minimal stub retained so legacy Commander Blueprints and DA_Personality_* assets load cleanly. */
UCLASS(BlueprintType)
class IRONFIELD_API UIFCommanderPersonalityDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()
};
