#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "IFUnitMovementComponent.generated.h"

UCLASS()
class UIFUnitMovementComponent final : public UCharacterMovementComponent
{
	GENERATED_BODY()

protected:
	virtual FRotator ComputeOrientToMovementRotation(
		const FRotator& CurrentRotation, float DeltaTime, FRotator& DeltaRotation) const override;
};
