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

protected:
	virtual EIFStructureType GetDefaultStructureType() const override { return EIFStructureType::Barracks; }
};
