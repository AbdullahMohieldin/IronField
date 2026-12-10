#pragma once

#include "CoreMinimal.h"
#include "Animation/IFBaseAnimInstance.h"
#include "IFSiegeAnimInstance.generated.h"

/**
 * Thread-safe native AnimInstance for Siege units.
 * Exposes bIsPlanted so ABP_Unit_Siege can transition cleanly between mobile and planted firing states
 * with zero Blueprint EventGraph logic.
 */
UCLASS()
class IRONFIELD_API UIFSiegeAnimInstance : public UIFBaseAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	/** True while the Siege unit is planted in place to fire or hold position. */
	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation|Siege")
	bool bIsPlanted = false;

private:
	bool bCachedIsPlanted = false;
};
