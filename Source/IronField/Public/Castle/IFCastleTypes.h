#pragma once

#include "CoreMinimal.h"
#include "IFCastleTypes.generated.h"

class AActor;
class AIFStructure;
class AIFTerritory;

UENUM(BlueprintType)
enum class EIFStructureType : uint8
{
	Keep,
	GuardTower,
	WallSegment,
	WallCorner,
	Gate,
	GateDoor,
	WoodWalkway,
	CornerWalkway,
	WallStairs,
	Farm,
	GoldMine,
	Barracks
};

UENUM(BlueprintType)
enum class EIFProductionCapability : uint8
{
	None,
	Civilian,
	Military
};

UENUM(BlueprintType)
enum class EIFStructureState : uint8
{
	Active,
	Destroyed
};

UENUM(BlueprintType)
enum class EIFTerritoryCaptureState : uint8
{
	Idle,
	Capturing,
	Contested,
	Decaying
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnStructureDestroyed,
	AIFStructure*,
	Structure,
	AActor*,
	KillerActor);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnTerritoryOwnershipChanged,
	AIFTerritory*,
	Territory,
	uint8,
	PreviousTeamId,
	uint8,
	NewTeamId);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(
	FOnTerritoryCaptureProgressChanged,
	AIFTerritory*,
	Territory,
	EIFTerritoryCaptureState,
	CaptureState,
	uint8,
	CapturingTeamId,
	float,
	Progress);
