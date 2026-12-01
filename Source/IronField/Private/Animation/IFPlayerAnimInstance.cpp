#include "Animation/IFPlayerAnimInstance.h"

#include "Character/IFBaseCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

void UIFPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	static const FName UpperBodySlotName(TEXT("UpperBody"));
	bCachedUpperBodyMontageActive = GetSlotMontageLocalWeight(UpperBodySlotName) > 0.f;

	if (AIFBaseCharacter* const Owner = ResolveCachedOwner())
	{
		CachedActorRotation = Owner->GetActorRotation();

		const UCharacterMovementComponent* const Movement = Owner->GetCharacterMovement();
		bCachedIsFalling = IsValid(Movement) && Movement->IsFalling();

		const UIFCombatComponent* const Combat = Owner->GetCombatComponent();
		bCachedIsBlocking = IsValid(Combat) && Combat->IsBlocking();
	}
	else
	{
		CachedActorRotation = FRotator::ZeroRotator;
		bCachedIsFalling = false;
		bCachedIsBlocking = false;
		bCachedUpperBodyMontageActive = false;
	}
}

void UIFPlayerAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	bIsFalling = bCachedIsFalling;
	bIsBlocking = bCachedIsBlocking;

	// Hold the last valid movement direction while nearly stationary so deceleration
	// noise does not snap the 2D locomotion BlendSpace back to 0 degrees mid-stop.
	constexpr float MinDirectionSpeed = 10.f;
	if (Speed > MinDirectionSpeed)
	{
		const FVector LocalVelocity = CachedActorRotation.UnrotateVector(
			FVector(CachedVelocity.X, CachedVelocity.Y, 0.f));
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}

	// Only isolate upper body when blocking or moving during an UpperBody montage,
	// so normal locomotion bypasses LayeredBoneBlend completely.
	constexpr float UpperBodyIsolateSpeedThreshold = 15.f;
	constexpr float UpperBodyMaskInterpSpeed = 10.f;
	const bool bShouldIsolateUpperBody = bIsBlocking || (Speed > UpperBodyIsolateSpeedThreshold && bCachedUpperBodyMontageActive);
	const float TargetUpperBodyMaskAlpha = bShouldIsolateUpperBody ? 1.f : 0.f;
	UpperBodyMaskAlpha = FMath::FInterpTo(UpperBodyMaskAlpha, TargetUpperBodyMaskAlpha, DeltaSeconds, UpperBodyMaskInterpSpeed);
}
