#include "Animation/IFSiegeAnimInstance.h"

#include "Character/IFUnitCharacter.h"

void UIFSiegeAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const AIFUnitCharacter* const UnitOwner = Cast<AIFUnitCharacter>(ResolveCachedOwner());
	const bool bNearlyStationary = IsValid(UnitOwner) && UnitOwner->GetVelocity().SizeSquared2D() < FMath::Square(15.f);
	bCachedIsPlanted = IsValid(UnitOwner) && !bCachedIsDead && UnitOwner->IsPlanted() && bNearlyStationary;
}

void UIFSiegeAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	bIsPlanted = bCachedIsPlanted;
}
