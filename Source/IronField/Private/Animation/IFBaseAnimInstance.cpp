#include "Animation/IFBaseAnimInstance.h"

#include "Character/IFBaseCharacter.h"

UIFBaseAnimInstance::UIFBaseAnimInstance()
{
	bUseMultiThreadedAnimationUpdate = true;
}

void UIFBaseAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	CachedOwner = Cast<AIFBaseCharacter>(TryGetPawnOwner());
}

AIFBaseCharacter* UIFBaseAnimInstance::ResolveCachedOwner()
{
	AIFBaseCharacter* Owner = CachedOwner.Get();
	if (!IsValid(Owner))
	{
		Owner = Cast<AIFBaseCharacter>(TryGetPawnOwner());
		CachedOwner = Owner;
	}
	return Owner;
}

void UIFBaseAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (AIFBaseCharacter* const Owner = ResolveCachedOwner())
	{
		CachedVelocity = Owner->GetVelocity();
		if (CachedVelocity.IsNearlyZero())
		{
			if (const AActor* const AttachParent = Owner->GetAttachParentActor(); IsValid(AttachParent))
			{
				CachedVelocity = AttachParent->GetVelocity();
			}
		}
		bCachedIsDead = Owner->IsDead();
	}
	else
	{
		CachedVelocity = FVector::ZeroVector;
		bCachedIsDead = false;
	}
}

void UIFBaseAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	Speed = CachedVelocity.Size2D();
	bIsDead = bCachedIsDead;
}
