#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSquadCommandSubsystem.generated.h"

class AActor;
class AIFUnitCharacter;
class UIFArmyFormationTemplateDataAsset;
enum class EIFArmyFormationArchetype : uint8;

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

	/**
	 * Non-drag player Move / Attack-Move that preserves current single-group or multi-group arrangement
	 * (within MaxCohesiveSpreadCm) and marches at the slowest unit's speed so the formation stays intact.
	 */
	bool IssuePreservedMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FVector& Destination,
		bool bAttackMove,
		EIFTacticalFormationType FallbackFormation = EIFTacticalFormationType::Line,
		float FallbackSpacing = 100.f);

	/**
	 * Role-banded formation order used by Enemy Commander AI army formation templates
	 * (SiegeLine, VanguardPush, DefensiveHold). Never alters player squad ordering.
	 */
	bool IssueTemplatedFormationOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FVector& Destination,
		float FacingYaw,
		const UIFArmyFormationTemplateDataAsset* TemplateAsset,
		EIFArmyFormationArchetype FallbackArchetype,
		bool bAttackMove);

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
