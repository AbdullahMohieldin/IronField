#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "IFSoldierAIController.generated.h"

class AActor;
class AIFSoldierCharacter;

/**
 * Thin movement-execution controller for one soldier.
 * All squad formation, targeting, separation, and combat decisions live centrally in UIFSquadSubsystem
 * so soldiers run with zero Behavior Tree, Blackboard, Perception, or per-soldier decision tick overhead.
 */
UCLASS()
class IRONFIELD_API AIFSoldierAIController : public AAIController
{
	GENERATED_BODY()

public:
	AIFSoldierAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	AIFSoldierCharacter* GetSoldier() const;

	EPathFollowingRequestResult::Type CommandMoveToLocation(
		const FVector& Destination,
		float AcceptanceRadius = 25.f,
		bool bAllowPartialPath = false);

	EPathFollowingRequestResult::Type CommandMoveToActor(
		AActor* GoalActor,
		float AcceptanceRadius = 60.f,
		bool bAllowPartialPath = true);

	void CommandStopMovement();

	void SetDesiredFacingYaw(float YawDegrees);
	void RestoreMovementFacing();

	virtual ETeamAttitude::Type GetTeamAttitudeTowards(const AActor& Other) const override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
};
