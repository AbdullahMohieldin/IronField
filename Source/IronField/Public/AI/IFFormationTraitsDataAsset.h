#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFFormationTraitsDataAsset.generated.h"

/** Per-formation speed and directional damage multipliers (data-driven, zero hardcoded squad concepts). */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFormationTraitEntry
{
	GENERATED_BODY()

	/** Multiplier applied to base formation march speed (e.g., Line=1.0, Circle=0.85, Square=0.70). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits", meta = (ClampMin = "0.2", ClampMax = "2.0"))
	float SpeedMultiplier = 1.0f;

	/** Incoming damage multiplier when struck within the defender's front arc (+/- FrontArcHalfAngleDeg). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float FrontDamageMultiplier = 1.0f;

	/** Incoming damage multiplier when struck from the flank or rear (outside FrontArcHalfAngleDeg). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float FlankRearDamageMultiplier = 1.0f;

	/** Half-angle (degrees) around the defender's forward vector treated as frontal defense (default 60 deg = 120 deg front arc). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits", meta = (ClampMin = "15.0", ClampMax = "180.0"))
	float FrontArcHalfAngleDeg = 60.f;
};

/**
 * DataAsset defining speed and directional damage multipliers for each tactical formation shape.
 * Loaded once by UIFFormationSubsystem and queried in AIFBaseCharacter::TakeDamage and march pacing.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFFormationTraitsDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UIFFormationTraitsDataAsset();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits")
	FIFFormationTraitEntry LineTraits;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits")
	FIFFormationTraitEntry CircleTraits;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "FormationTraits")
	FIFFormationTraitEntry SquareTraits;

	UFUNCTION(BlueprintPure, Category = "IronField|Formation")
	const FIFFormationTraitEntry& GetTraits(EIFTacticalFormationType FormationType) const;
};
