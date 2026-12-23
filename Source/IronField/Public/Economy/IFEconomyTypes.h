#pragma once

#include "CoreMinimal.h"
#include "IFEconomyTypes.generated.h"

UENUM(BlueprintType)
enum class EIFResourceType : uint8
{
	Supplies,
	Power,
	Food
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFResourceBundle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Supplies = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Power = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "IronField|Economy", meta = (ClampMin = "0"))
	int32 Food = 0;

	int32 GetAmount(EIFResourceType ResourceType) const
	{
		switch (ResourceType)
		{
		case EIFResourceType::Supplies: return Supplies;
		case EIFResourceType::Power:    return Power;
		case EIFResourceType::Food:     return Food;
		default:                        return 0;
		}
	}

	void SetAmount(EIFResourceType ResourceType, int32 Value)
	{
		switch (ResourceType)
		{
		case EIFResourceType::Supplies: Supplies = Value; break;
		case EIFResourceType::Power:    Power = Value; break;
		case EIFResourceType::Food:     Food = Value; break;
		default: break;
		}
	}

	void AddAmount(EIFResourceType ResourceType, int32 Delta)
	{
		SetAmount(ResourceType, GetAmount(ResourceType) + Delta);
	}

	bool IsZero() const
	{
		return Supplies == 0 && Power == 0 && Food == 0;
	}

	bool operator==(const FIFResourceBundle& Other) const
	{
		return Supplies == Other.Supplies && Power == Other.Power && Food == Other.Food;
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
