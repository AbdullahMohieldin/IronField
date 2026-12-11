#pragma once

#include "CoreMinimal.h"
#include "Castle/IFStructure.h"
#include "IFBarracksStructure.generated.h"

/**
 * Dedicated military production structure (Barracks).
 * Recruits Units via UIFRecruitmentSubsystem.
 * Zero tick; uses AIFStructure data-driven mesh + TeamGlow and inherits standard bounds/health/team rules.
 */
UCLASS()
class IRONFIELD_API AIFBarracksStructure : public AIFStructure
{
	GENERATED_BODY()

public:
	AIFBarracksStructure();

	UFUNCTION(BlueprintPure, Category = "IronField|Barracks|Recruitment")
	bool HasRecruitSpawnPoint() const { return IsValid(RecruitSpawnPoint); }

	/** World transform of the courtyard recruit spawn point (falls back to actor transform). */
	UFUNCTION(BlueprintPure, Category = "IronField|Barracks|Recruitment")
	FTransform GetRecruitSpawnWorldTransform() const;

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::Barracks; }

	/** Recruit spawn point in the open front courtyard, just outside the archway, facing outward. Authored in BP_Structure_Barracks. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "IronField|Barracks|Components")
	TObjectPtr<USceneComponent> RecruitSpawnPoint;
};
