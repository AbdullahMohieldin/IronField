#pragma once

#include "CoreMinimal.h"
#include "IFTacticalTypes.generated.h"

class AIFUnitCharacter;
enum class EIFUnitRole : uint8;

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
	RepairStructure
};

UENUM(BlueprintType)
enum class EIFTacticalFormationType : uint8
{
	Line,
	Square,
	Circle
};

/** Combat and mobility modifiers granted by a squad's active tactical formation. */
USTRUCT(BlueprintType)
struct IRONFIELD_API FIFFormationModifiers
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	float DamageDealtMultiplier = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	float DamageTakenMultiplier = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	float MoveSpeedMultiplier = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	FText BuffSummaryText;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	FText DebuffSummaryText;

	UPROPERTY(BlueprintReadOnly, Category = "IronField|Tactical|Formation")
	FText TooltipText;

	static FIFFormationModifiers GetForFormation(EIFTacticalFormationType FormationType);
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
	float LateralSpacing = 100.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	float RankSpacing = 108.f;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	bool bIsDrag = false;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation", meta = (ScriptName = "use_facing_yaw_override"))
	bool bOverrideFacingYaw = false;

	UPROPERTY(BlueprintReadWrite, Category = "IronField|Tactical|Formation")
	float OverrideFacingYaw = 0.f;
};

struct FIFFormationMember
{
	TWeakObjectPtr<AIFUnitCharacter> Unit;
	FVector Feet = FVector::ZeroVector;
	float Radius = 0.f;
	float HalfHeight = 0.f;
	EIFUnitRole Role{};
	uint32 Id = 0;
};

/** Members and slots share an index so the displayed placements are the committed goals. */
struct FIFFormationPlan
{
	TArray<FIFFormationSlot> Slots;
	TArray<FIFFormationMember> Members;
	FVector Center = FVector::ZeroVector;
	float MarchSpeed = 0.f;
	EIFTacticalFormationType FormationType = EIFTacticalFormationType::Line;

	void Reset()
	{
		Slots.Reset();
		Members.Reset();
		Center = FVector::ZeroVector;
		MarchSpeed = 0.f;
		FormationType = EIFTacticalFormationType::Line;
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalModeChanged, bool, bIsTacticalModeActive);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalSelectionChanged, int32, SelectedUnitCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTacticalOrderIssued, EIFTacticalOrderType, OrderType, FVector, TargetLocation);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTacticalFormationChanged, EIFTacticalFormationType, NewFormationType);
