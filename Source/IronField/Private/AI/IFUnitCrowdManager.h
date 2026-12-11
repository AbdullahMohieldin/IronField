#pragma once

#include "Navigation/CrowdManager.h"
#include "IFUnitCrowdManager.generated.h"

UCLASS()
class UIFUnitCrowdManager final : public UCrowdManager
{
	GENERATED_BODY()

public:
	virtual void OnNavDataUnregistered(ANavigationData& NavData) override;
};
