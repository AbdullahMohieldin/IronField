#pragma once

#include "CoreMinimal.h"
#include "AI/Navigation/NavigationTypes.h"
#include "GenericTeamAgentInterface.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tactical/IFTacticalTypes.h"
#include "IFSquadCommandSubsystem.generated.h"

class AActor;
class AIFUnitCharacter;
class UIFArmyFormationTemplateDataAsset;
struct FIFArmyFormationRoleBand;
enum class EIFArmyFormationArchetype : uint8;

/**
 * Builds and commits the same capsule-sized formation plans for the tactical cursor and Commander AI.
 */
UCLASS()
class IRONFIELD_API UIFSquadCommandSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	static FVector SnapshotFormationMembers(
		FGenericTeamId TeamId,
		TConstArrayView<AIFUnitCharacter*> Units,
		TArray<FIFFormationMember>& OutMembers);
	bool BuildFormationPlan(
		const FIFFormationPlacementRequest& Request,
		TConstArrayView<FIFFormationMember> Members,
		FIFFormationPlan& OutPlan);
	bool CommitFormationPlan(FGenericTeamId TeamId, const FIFFormationPlan& Plan) const;

	bool IssueMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FIFFormationPlacementRequest& Request,
		FVector* OutCenter = nullptr);

	bool IssueMoveOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		const FVector& Location,
		float FacingYaw,
		EIFTacticalFormationType Formation,
		float Spacing = 100.f);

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
		EIFArmyFormationArchetype FallbackArchetype);

	bool IssueFollowOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		AActor* TargetActor,
		EIFTacticalFormationType Formation,
		float Spacing = 100.f);

	bool IssueAttackTargetOrder(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		AActor* TargetActor,
		bool bSpreadAcrossCluster = true);

private:
	static void GatherValidTeamUnits(
		FGenericTeamId TeamId,
		const TArray<AIFUnitCharacter*>& Units,
		TArray<AIFUnitCharacter*>& OutUnits);

	bool BuildFormationPlan(
		const FIFFormationPlacementRequest& Request,
		TConstArrayView<FIFFormationMember> Members,
		TConstArrayView<FIFArmyFormationRoleBand> Bands,
		FIFFormationPlan& OutPlan);

	TArray<FNavigationProjectionWork> ProjectionWork;
	TArray<FNavigationRaycastWork> RaycastWork;
};
