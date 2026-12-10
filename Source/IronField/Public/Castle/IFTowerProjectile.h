#pragma once

#include "CoreMinimal.h"
#include "Combat/IFProjectile.h"
#include "IFTowerProjectile.generated.h"

class AIFStructure;

/**
 * Guard Tower energy bolt specialization of AIFProjectile.
 * Preserved as a thin subclass for existing Blueprint and C++ compatibility.
 */
UCLASS()
class IRONFIELD_API AIFTowerProjectile : public AIFProjectile
{
	GENERATED_BODY()

public:
	AIFTowerProjectile();

	void InitializeProjectile(
		AIFStructure* InOwningTower,
		FGenericTeamId InTeamID,
		float InDamage,
		const FVector& InLaunchDirection);
};
