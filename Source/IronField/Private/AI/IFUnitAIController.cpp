#include "AI/IFUnitAIController.h"

#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFLog.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"

AIFUnitAIController::AIFUnitAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

AIFUnitCharacter* AIFUnitAIController::GetUnit() const
{
	return Cast<AIFUnitCharacter>(GetPawn());
}

void AIFUnitAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(InPawn);
	if (!IsValid(Unit))
	{
		UE_LOG(LogIronField, Warning,
			TEXT("[IF-AI] %s possessed %s, which is not an AIFUnitCharacter."),
			*GetNameSafe(this), *GetNameSafe(InPawn));
		return;
	}

	SetGenericTeamId(Unit->GetGenericTeamId());
	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}
	RestoreMovementFacing();
}

void AIFUnitAIController::OnUnPossess()
{
	if (AIFUnitCharacter* const Unit = GetUnit(); IsValid(Unit) && !Unit->IsDead())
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

ETeamAttitude::Type AIFUnitAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

EPathFollowingRequestResult::Type AIFUnitAIController::CommandMoveToLocation(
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

EPathFollowingRequestResult::Type AIFUnitAIController::CommandMoveToActor(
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

void AIFUnitAIController::CommandStopMovement()
{
	StopMovement();
}

void AIFUnitAIController::SetDesiredFacingYaw(float YawDegrees)
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
	{
		// PhysicsRotation prioritizes bOrientRotationToMovement over bUseControllerDesiredRotation.
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = true;
	}

	SetControlRotation(FRotator(0.f, FRotator::NormalizeAxis(YawDegrees), 0.f));
}

void AIFUnitAIController::RestoreMovementFacing()
{
	AIFUnitCharacter* const Unit = GetUnit();
	if (!IsValid(Unit) || Unit->IsDead())
	{
		return;
	}

	if (UCharacterMovementComponent* const Movement = Unit->GetCharacterMovement())
	{
		Movement->bUseControllerDesiredRotation = false;
		Movement->bOrientRotationToMovement = true;
	}
}
