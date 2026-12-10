#pragma once

#include "CoreMinimal.h"
#include "IFTacticalTypes.generated.h"

UENUM(BlueprintType)
enum class EIFTacticalOrderType : uint8
{
	None,
	MoveTo,
	AttackTarget,
	FollowCommander,
	BuildStructure,
	RelocateStructure,
	DemolishStructure,
	RepairStructure,
	AttackMove,
	HoldPosition
};

UENUM(BlueprintType)
enum class EIFTacticalFormationType : uint8
{
	Line,
	Square,
	Circle
};

UENUM(BlueprintType)
enum class EIFTacticalRingMode : uint8
{
	None,
	SelectedAlly,
	HostileTarget
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFormationSlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	float FacingYaw = 0.f;
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFormationPlacementRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	FVector AnchorPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	FVector DragEndPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	FVector SquadCentroid = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	FVector FallbackForward = FVector::ForwardVector;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	EIFTacticalFormationType FormationType = EIFTacticalFormationType::Line;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	int32 UnitCount = 0;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	float LateralSpacing = 100.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	float RankSpacing = 108.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	bool bIsDrag = false;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	bool bOverrideFacingYaw = false;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	float OverrideFacingYaw = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalModeChanged, bool, bIsTacticalModeActive);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalSelectionChanged, int32, SelectedUnitCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTacticalOrderIssued, EIFTacticalOrderType, OrderType, FVector, TargetLocation);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalFormationChanged, EIFTacticalFormationType, NewFormationType);
