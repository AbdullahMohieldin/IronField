#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFFormationTypes.generated.h"

class AActor;
class AIFSoldierCharacter;

UENUM(BlueprintType)
enum class EIFFormationOrderType : uint8
{
	Hold,
	Move,
	AttackGroup,
	AttackTarget,
	AttackStructure,
	Follow
};

UENUM(BlueprintType)
enum class EIFFormationMarchState : uint8
{
	IdleHolding,
	Marching,
	PassingChokepoint,
	Engaged,
	Blocked
};

UENUM(BlueprintType)
enum class EIFSoldierUnitState : uint8
{
	Settled,
	MovingToSlot,
	ApproachingTarget,
	Attacking
};

/** One slot in an order group's local anchor frame (+X = group forward, +Y = group right). */
struct FIFFormationLocalSlot
{
	FVector2D LocalOffset = FVector2D::ZeroVector;
	float LocalFacingOffsetDeg = 0.f;
	int32 RankIndex = 0;
	int32 ColumnIndex = 0;
};

/** Per-member runtime state managed centrally by UIFFormationSubsystem (zero per-soldier tick). */
struct FIFOrderGroupMember
{
	TWeakObjectPtr<AIFSoldierCharacter> Soldier;
	int32 SlotIndex = INDEX_NONE;
	EIFSoldierUnitState UnitState = EIFSoldierUnitState::Settled;
	TWeakObjectPtr<AActor> CombatTarget;
	float TargetLockedUntilTime = 0.f;
	float NextAttackAllowedTime = 0.f;
	float StrideSpeedScale = 1.f;
	FVector LastIssuedMoveGoal = FVector::ZeroVector;
	FVector LastProgressLocation = FVector::ZeroVector;
	float StallElapsedSeconds = 0.f;
	bool bHasIssuedMoveGoal = false;
	bool bMovingToActor = false;
};

/** Temporary selection-driven formation group owning anchor, facing, slots, path, cohesion, and members. */
struct FIFOrderGroup
{
	int32 GroupId = INDEX_NONE;
	FGenericTeamId TeamId = FGenericTeamId::NoTeam;
	EIFTacticalFormationType FormationType = EIFTacticalFormationType::Line;
	EIFFormationOrderType OrderType = EIFFormationOrderType::Hold;
	EIFFormationMarchState MarchState = EIFFormationMarchState::IdleHolding;

	FVector AnchorLocation = FVector::ZeroVector;
	float AnchorFacingYaw = 0.f;

	FVector DestinationLocation = FVector::ZeroVector;
	float DestinationFacingYaw = 0.f;

	bool bUseCustomDragWidth = false;
	float CustomDragWidth = 0.f;
	float CustomShapeRadius = 0.f;

	TWeakObjectPtr<AActor> OrderTargetActor;
	int32 OrderTargetGroupId = INDEX_NONE;
	float FollowDistance = 260.f;

	/** Smoothly compressed toward column width through gates, stairs, and narrow walkways (1.0 = full formation). */
	float CurrentWidthScale = 1.f;
	/** True when narrowing to single-file on stairs/walkways vs 2-abreast column through gates. */
	bool bUseSingleFileColumn = false;
	/** Live cohesion throttle (0.30..1.0) shown in debug HUD. */
	float CurrentCohesionScale = 1.f;

	TArray<FIFFormationLocalSlot> LocalSlots;
	/** World-projected slots used at final destination arrival or structure-face attacks. */
	TArray<FIFFormationSlot> ResolvedWorldSlots;
	bool bUseResolvedWorldSlots = false;

	TArray<FIFOrderGroupMember> Members;
	TArray<FVector> PathPoints;
	int32 CurrentPathIndex = 0;

	int32 CountAliveMembers() const;
};
