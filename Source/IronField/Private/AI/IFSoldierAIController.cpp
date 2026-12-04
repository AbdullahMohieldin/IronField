#include "AI/IFSoldierAIController.h"

#include "Character/IFSoldierCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFLog.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"

AIFSoldierAIController::AIFSoldierAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

AIFSoldierCharacter* AIFSoldierAIController::GetSoldier() const
{
	return Cast<AIFSoldierCharacter>(GetPawn());
}

void AIFSoldierAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(InPawn);
	if (!IsValid(Soldier))
	{
		UE_LOG(LogIronField, Warning,
			TEXT("[IF-AI] %s possessed %s, which is not an AIFSoldierCharacter."),
			*GetNameSafe(this), *GetNameSafe(InPawn));
		return;
	}

	SetGenericTeamId(Soldier->GetGenericTeamId());
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}
	RestoreMovementFacing();
}

void AIFSoldierAIController::OnUnPossess()
{
	if (AIFSoldierCharacter* const Soldier = GetSoldier(); IsValid(Soldier) && !Soldier->IsDead())
	{
		RestoreMovementFacing();
	}

	StopMovement();
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}

	Super::OnUnPossess();
}

ETeamAttitude::Type AIFSoldierAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

EPathFollowingRequestResult::Type AIFSoldierAIController::CommandMoveToLocation(
	const FVector& Destination,
	float AcceptanceRadius,
	bool bAllowPartialPath)
{
	if (!IsValid(GetPawn()))
	{
		return EPathFollowingRequestResult::Failed;
	}

	FAIMoveRequest MoveReq(Destination);
	MoveReq.SetAcceptanceRadius(FMath::Max(AcceptanceRadius, 5.f));
	MoveReq.SetUsePathfinding(true);
	MoveReq.SetAllowPartialPath(bAllowPartialPath);
	MoveReq.SetProjectGoalLocation(true);
	MoveReq.SetCanStrafe(false);
	MoveReq.SetReachTestIncludesAgentRadius(false);
	MoveReq.SetReachTestIncludesGoalRadius(false);

	return MoveTo(MoveReq).Code;
}

EPathFollowingRequestResult::Type AIFSoldierAIController::CommandMoveToActor(
	AActor* GoalActor,
	float AcceptanceRadius,
	bool bAllowPartialPath)
{
	if (!IsValid(GetPawn()) || !IsValid(GoalActor))
	{
		return EPathFollowingRequestResult::Failed;
	}

	FAIMoveRequest MoveReq(GoalActor);
	MoveReq.SetAcceptanceRadius(FMath::Max(AcceptanceRadius, 10.f));
	MoveReq.SetUsePathfinding(true);
	MoveReq.SetAllowPartialPath(bAllowPartialPath);
	MoveReq.SetCanStrafe(false);
	// Combat effective range already includes both capsule radii, so disable double-counting.
	MoveReq.SetReachTestIncludesAgentRadius(false);
	MoveReq.SetReachTestIncludesGoalRadius(false);

	return MoveTo(MoveReq).Code;
}

void AIFSoldierAIController::CommandStopMovement()
{
	StopMovement();
}

void AIFSoldierAIController::SetDesiredFacingYaw(float YawDegrees)
{
	AIFSoldierCharacter* const Soldier = GetSoldier();
	if (!IsValid(Soldier) || Soldier->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Soldier->GetCharacterMovement())
	{
		// PhysicsRotation prioritizes bOrientRotationToMovement over bUseControllerDesiredRotation.
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
	}

	SetControlRotation(FRotator(0.f, FRotator::NormalizeAxis(YawDegrees), 0.f));
}

void AIFSoldierAIController::RestoreMovementFacing()
{
	AIFSoldierCharacter* const Soldier = GetSoldier();
	if (!IsValid(Soldier) || Soldier->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Soldier->GetCharacterMovement())
	{
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
	}
}
