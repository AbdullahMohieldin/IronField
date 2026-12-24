#pragma once

#include "CoreMinimal.h"
#include "Economy/IFEconomyTypes.h"
#include "IFBuildingTypes.generated.h"

class AIFStructure;
class UIFStructureDataAsset;

UENUM(BlueprintType)
enum class EIFPlacementSnapState : uint8
{
	Free,
	SnappedToWall,
	SnappedToCorner,
	SnappedToBonusPad
};

UENUM(BlueprintType)
enum class EIFPlacementInvalidReason : uint8
{
	None,
	OutsideOwnedTerritory,
	NoStandingKeep,
	HeroNotInTerritory,
	KeepAlreadyExists,
	TooCloseToFlag,
	SlopeTooSteep,
	BlockedByObstacle,
	BlockedByUnit,
	InsufficientResources,
	InvalidLocation
};

UENUM(BlueprintType)
enum class EIFConnectorChannel : uint8
{
	PerimeterWall,
	StairDock
};

UENUM(BlueprintType)
enum class EIFCollisionRole : uint8
{
	SolidUnwalkable,
	GateDoorway,
	WalkableDeck,
	WalkableRamp
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnBuildPlacementModeChanged,
	bool,
	bIsPlacementActive,
	UIFStructureDataAsset*,
	ActiveStructureData);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnBuildPlacementValidityChanged,
	bool,
	bIsValid,
	EIFPlacementInvalidReason,
	InvalidReason);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FOnBuildPlacementRejected,
	EIFPlacementInvalidReason,
	InvalidReason);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FOnSelectedStructureChanged,
	AIFStructure*,
	SelectedStructure);

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFCollisionBox
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	FVector LocalCenter = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	FVector HalfExtent = FVector(100.f, 100.f, 100.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	FRotator LocalRotation = FRotator::ZeroRotator;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Footprint")
	EIFCollisionRole Role = EIFCollisionRole::SolidUnwalkable;
};

USTRUCT(BlueprintType)
struct IRONFIELD_API FIFModularConnector
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	EIFConnectorChannel Channel = EIFConnectorChannel::PerimeterWall;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	FVector2D LocalPosition = FVector2D::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	FVector2D LocalOutwardNormal = FVector2D(1.f, 0.f);
};

struct IRONFIELD_API FIFWorldCollisionBox
{
	FVector WorldCenter = FVector::ZeroVector;
	FVector HalfExtent = FVector::ZeroVector;
	FRotator WorldRotation = FRotator::ZeroRotator;
	float WorldMinZ = 0.f;
	float WorldMaxZ = 0.f;
	EIFCollisionRole Role = EIFCollisionRole::SolidUnwalkable;
};

struct IRONFIELD_API FIFWorldConnector
{
	EIFConnectorChannel Channel = EIFConnectorChannel::PerimeterWall;
	FVector2D WorldPosition = FVector2D::ZeroVector;
	FVector2D WorldOutwardNormal = FVector2D(1.f, 0.f);
};

struct FIFSnapResult
{
	bool bSnapped = false;
	FVector Location = FVector::ZeroVector;
	float YawDegrees = 0.f;
	TWeakObjectPtr<AIFStructure> HostStructure;
	EIFPlacementSnapState SnapState = EIFPlacementSnapState::Free;
	bool bSnappedToBonusPad = false;
	float BonusPadMultiplier = 1.f;
	EIFResourceType BonusPadResourceType = EIFResourceType::Supplies;
	bool bWallToGateSwap = false;
	TWeakObjectPtr<AIFStructure> SwappedWallStructure;
};

namespace IFStructureTags
{
	inline const FName GateDoorway(TEXT("GateDoorway"));
	inline const FName WalkableDeck(TEXT("WalkableDeck"));
	inline const FName WalkableRamp(TEXT("WalkableRamp"));
}
