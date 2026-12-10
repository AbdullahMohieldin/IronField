#pragma once

#include "CoreMinimal.h"
#include "Character/IFUnitCharacter.h"
#include "Engine/DataAsset.h"
#include "IFArmyFormationTemplateDataAsset.generated.h"

UENUM(BlueprintType)
enum class EIFArmyFormationArchetype : uint8
{
	SiegeLine     UMETA(DisplayName = "Siege Line"),
	VanguardPush  UMETA(DisplayName = "Vanguard Push"),
	DefensiveHold UMETA(DisplayName = "Defensive Hold")
};

/**
 * Spatial placement rule for one unit role band within an Enemy Commander army formation.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFArmyFormationRoleBand
{
	GENERATED_BODY()

	/** Unit role placed into this formation band. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation")
	EIFUnitRole Role = EIFUnitRole::Melee;

	/** Forward offset relative to formation center (+X = front, -X = rear, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (DisplayName = "Forward Offset (cm)"))
	float ForwardOffsetCm = 0.f;

	/** Lateral spacing between adjacent units in this band (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (ClampMin = "80.0", DisplayName = "Lateral Spacing (cm)"))
	float LateralSpacingCm = 110.f;

	/** Depth spacing between ranks when this band wraps into multiple rows (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (ClampMin = "80.0", DisplayName = "Rank Spacing (cm)"))
	float RankSpacingCm = 115.f;

	/** Maximum units placed side-by-side before wrapping into a second rank. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (ClampMin = "1", ClampMax = "16"))
	int32 MaxColumns = 8;

	/** When true, splits this band into left and right flanking wings outside WingCenterGapCm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation")
	bool bSplitWings = false;

	/** Half-width gap reserved at the center when bSplitWings is true (e.g., for Brute spearhead, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (ClampMin = "0.0", EditCondition = "bSplitWings", DisplayName = "Center Wing Gap (cm)"))
	float WingCenterGapCm = 160.f;
};

/**
 * Data-driven multi-role formation template used exclusively by Enemy Commander AI squads.
 * Keeps player formation control untouched while giving AI armies structured combined-arms shapes.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFArmyFormationTemplateDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UIFArmyFormationTemplateDataAsset();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	UFUNCTION(BlueprintCallable, Category = "IronField|Commander|Formation")
	void ApplyArchetypeDefaults(EIFArmyFormationArchetype InArchetype);

	/** High-level tactical archetype represented by this template. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation")
	EIFArmyFormationArchetype Archetype = EIFArmyFormationArchetype::SiegeLine;

	/** Ordered role-band layout rules evaluated when computing AI formation slots. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Commander|Formation", meta = (TitleProperty = "Role"))
	TArray<FIFArmyFormationRoleBand> RoleBands;

	static void BuildDefaultBandsForArchetype(EIFArmyFormationArchetype InArchetype, TArray<FIFArmyFormationRoleBand>& OutBands);
};
