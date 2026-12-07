#pragma once

#include "CoreMinimal.h"
#include "IFEconomyTypes.generated.h"

UENUM(BlueprintType)
enum class EIFResourceType : uint8
{
	Wood,
	Stone,
	Gold,
	Food
};

UENUM(BlueprintType)
enum class EIFWorkerState : uint8
{
	Idle,
	MoveToNode,
	Gathering,
	MoveToKeep,
	Depositing,
	ManualMove,
	HoldIdle
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFResourceBundle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Wood = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Stone = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Gold = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Food = 0;

	int32 GetAmount(EIFResourceType ResourceType) const
	{
		switch (ResourceType)
		{
		case EIFResourceType::Wood:  return Wood;
		case EIFResourceType::Stone: return Stone;
		case EIFResourceType::Gold:  return Gold;
		case EIFResourceType::Food:  return Food;
		default:                     return 0;
		}
	}

	void SetAmount(EIFResourceType ResourceType, int32 Value)
	{
		switch (ResourceType)
		{
		case EIFResourceType::Wood:  Wood = Value; break;
		case EIFResourceType::Stone: Stone = Value; break;
		case EIFResourceType::Gold:  Gold = Value; break;
		case EIFResourceType::Food:  Food = Value; break;
		default: break;
		}
	}

	void AddAmount(EIFResourceType ResourceType, int32 Delta)
	{
		SetAmount(ResourceType, GetAmount(ResourceType) + Delta);
	}

	bool IsZero() const
	{
		return Wood == 0 && Stone == 0 && Gold == 0 && Food == 0;
	}

	bool operator==(const FIFResourceBundle& Other) const
	{
		return Wood == Other.Wood && Stone == Other.Stone && Gold == Other.Gold && Food == Other.Food;
	}

	bool operator!=(const FIFResourceBundle& Other) const
	{
		return !(*this == Other);
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(
	FOnTeamResourceBalanceChanged,
	uint8,
	TeamId,
	EIFResourceType,
	ResourceType,
	int32,
	NewBalance,
	int32,
	Delta);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnTeamResourceNetChanged,
	uint8,
	TeamId,
	EIFResourceType,
	ResourceType,
	int32,
	NetPerCycle);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnTeamStarvationChanged,
	uint8,
	TeamId,
	bool,
	bIsStarving);
