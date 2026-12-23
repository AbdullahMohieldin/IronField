#pragma once

#include "CoreMinimal.h"
#include "IFCastleTypes.generated.h"

class AActor;
class AIFStructure;
class AIFTerritory;

UENUM(BlueprintType)
enum class EIFStructureType : uint8
{
	Keep        UMETA(DisplayName = "Keep"),
	GuardTower  UMETA(DisplayName = "Guard Tower"),
	WallSegment UMETA(DisplayName = "Wall Segment"),
	WallCorner  UMETA(DisplayName = "Bastion Corner"),
	Gate        UMETA(DisplayName = "Gate"),
	GoldMine    UMETA(DisplayName = "Gold Mine"),
	PowerExtractor UMETA(DisplayName = "Power Extractor"),
	Barracks    UMETA(DisplayName = "Barracks"),
	WallStairs   UMETA(DisplayName = "Wall Stairs"),
	Farm         UMETA(DisplayName = "Farm"),
	BatteringRam UMETA(DisplayName = "Battering Ram"),
	SiegeTower   UMETA(DisplayName = "Siege Tower")
};

UENUM(BlueprintType)
enum class EIFWallRuinType : uint8
{
	Isolated  UMETA(DisplayName = "Isolated"),
	RunStart  UMETA(DisplayName = "Run Start"),
	RunMiddle UMETA(DisplayName = "Run Middle"),
	RunEnd    UMETA(DisplayName = "Run End")
};

UENUM(BlueprintType)
enum class EIFProductionCapability : uint8
{
	None,
	Military,
	Worker
};

UENUM(BlueprintType)
enum class EIFStructureState : uint8
{
	Active,
	Destroyed,
	UnderConstruction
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
