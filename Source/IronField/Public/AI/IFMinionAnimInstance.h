#pragma once

#include "CoreMinimal.h"
#include "Animation/IFBaseAnimInstance.h"
#include "IFMinionAnimInstance.generated.h"

/**
 * Lightweight native AnimInstance for minion soldiers.
 * Inherits shared thread-safe locomotion/death updates from UIFBaseAnimInstance
 * with zero per-frame Blueprint VM overhead across large soldier counts.
 */
UCLASS()
class IRONFIELD_API UIFMinionAnimInstance : public UIFBaseAnimInstance
{
	GENERATED_BODY()
};
