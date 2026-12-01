#pragma once

#include "CoreMinimal.h"
#include "Animation/IFBaseAnimInstance.h"
#include "IFPlayerAnimInstance.generated.h"

/**
 * Thread-safe native AnimInstance for the Player character.
 * Drives 2D directional locomotion, airborne state, and upper-body shield blocking
 * with zero Blueprint EventGraph overhead.
 */
UCLASS()
class IRONFIELD_API UIFPlayerAnimInstance : public UIFBaseAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	float Direction = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	bool bIsFalling = false;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	bool bIsBlocking = false;

	// Smoothly blends between full-body UpperBody slot output (0.0 when stationary) and
	// upper-body layered blend over locomotion legs (1.0 when moving or blocking).
	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	float UpperBodyMaskAlpha = 0.f;

private:
	FRotator CachedActorRotation = FRotator::ZeroRotator;
	bool bCachedIsFalling = false;
	bool bCachedIsBlocking = false;
	bool bCachedUpperBodyMontageActive = false;
};
