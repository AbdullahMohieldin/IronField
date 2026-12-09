#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSquadCommandSubsystem.generated.h"

class AActor;
class AIFUnitCharacter;

/**
 * Team-agnostic, zero-tick squad command API shared by player tactical commands and Commander AI.
 * Computes Bannerlord-style wall-safe formation slots, assigns units optimally, and issues
 * clean orders to AIFUnitAIController.
 */
UCLASS()
class IRONFIELD_API UIFSquadCommandSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	bool ComputeFormationSlots(
		const FIFFormationPlacementRequest& Request,
		TArray<FIFFormationSlot>& OutSlots,
		FVector& OutCenter,
		float& OutFacingYaw) const;

	bool ComputeFormationSlots(
		const FVector& Center,
		float FacingYaw,
		int32 Count,
		EIFTacticalFormationType FormationType,
		float Spacing,
		TArray<FIFFormationSlot>& OutSlots) const;

	bool IssueMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FIFFormationPlacementRequest& Request);

	bool IssueMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FVector& Location,
		float FacingYaw,
		EIFTacticalFormationType Formation,
		float Spacing = 100.f);

	bool IssueAttackMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FIFFormationPlacementRequest& Request);

	bool IssueAttackMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FVector& Location,
		float FacingYaw,
		EIFTacticalFormationType Formation,
		float Spacing = 100.f);

	bool IssueHoldOrder(FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units);

	bool IssueFollowOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		AActor* TargetActor,
		EIFTacticalFormationType Formation,
		float Spacing = 100.f);

	bool IssueAttackTargetOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		AActor* TargetActor);

private:
	static void GatherValidTeamUnits(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		TArray<AIFUnitCharacter*>& OutUnits);

	static void AssignUnitsToSlots(
		const TArray<AIFUnitCharacter*>& Units,
		const TArray<FIFFormationSlot>& Slots,
		const FVector& Center,
		float FacingYaw,
		EIFTacticalFormationType Formation,
		TArray<int32>& OutSlotIndicesForUnits);
};
