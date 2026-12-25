#pragma once

#include "CoreMinimal.h"
#include "Tactical/IFTacticalTypes.h"
#include "UObject/Interface.h"
#include "IFOrderTypes.generated.h"

class AActor;

UENUM(BlueprintType)
enum class EIFOrderType : uint8
{
	None,
	MoveTo,
	AttackMove,
	AttackTarget,
	FollowActor,
	GuardAnchor,
	WorkStructure,
	DockWall,
	CrewSiegeEngine,
	Stop
};

UENUM(BlueprintType)
enum class EIFTacticalOrderSource : uint8
{
	PlayerInput,
	AICommander,
	NeutralGarrison,
	SystemAuto
};

/**
 * Unified order payload shared across Player input, Commander AI, neutral garrisons, and automated unit behavior.
 */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFTacticalOrder
{
	GENERATED_BODY()

	uint32 OrderId = 0;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	uint8 IssuingTeamId = 255;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	EIFTacticalOrderSource Source = EIFTacticalOrderSource::SystemAuto;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	EIFOrderType Type = EIFOrderType::None;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	EIFTacticalFormationType Formation = EIFTacticalFormationType::Line;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	FVector TargetLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	float FacingYaw = 0.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	float LeashRadiusCm = 0.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	float CohesiveMarchSpeed = 0.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|AI|Order")
	TWeakObjectPtr<AActor> TargetActor;
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFOrderDispatchResult
{
	GENERATED_BODY()

	uint32 OrderId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|AI|Order")
	int32 AcceptedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|AI|Order")
	int32 RejectedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|AI|Order")
	FVector ResolvedCenter = FVector::ZeroVector;
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UIFOrderableAgent : public UInterface
{
	GENERATED_BODY()
};

/**
 * Native interface implemented by controllers (or fallback actors) that accept unified FIFTacticalOrder commands.
 */
class IRONFIELD_API IIFOrderableAgent
{
	GENERATED_BODY()

public:
	virtual bool CanAcceptOrder(const FIFTacticalOrder& Order) const = 0;
	virtual void ReceiveOrder(const FIFTacticalOrder& Order) = 0;
	virtual const FIFTacticalOrder& GetActiveOrder() const = 0;
	virtual FName GetCurrentAIStateName() const = 0;
};
