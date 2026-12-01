#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "IFBaseAnimInstance.generated.h"

class AIFBaseCharacter;

/**
 * Shared thread-safe native AnimInstance base for IronField characters.
 * Gathers POD actor state on the Game Thread in NativeUpdateAnimation and
 * computes read-only AnimGraph properties on worker threads in NativeThreadSafeUpdateAnimation.
 */
UCLASS()
class IRONFIELD_API UIFBaseAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UIFBaseAnimInstance();

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	AIFBaseCharacter* ResolveCachedOwner();

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	float Speed = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Animation")
	bool bIsDead = false;

	FVector CachedVelocity = FVector::ZeroVector;
	bool bCachedIsDead = false;

private:
	TWeakObjectPtr<AIFBaseCharacter> CachedOwner;
};
