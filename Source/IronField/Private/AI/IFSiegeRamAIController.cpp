#include "AI/IFSiegeRamAIController.h"

#include "Castle/IFStructure.h"
#include "Character/IFBatteringRam.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr float RamActivePollSeconds = 0.25f;
	constexpr float RamMoveArrivalToleranceCm = 135.f;
	constexpr float RamApproachAcceptanceCm = 75.f;
	constexpr int32 RamMaxStuckPolls = 6;
}

AIFSiegeRamAIController::AIFSiegeRamAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AIFSiegeRamAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const IGenericTeamAgentInterface* const TeamAgent = Cast<IGenericTeamAgentInterface>(InPawn))
	{
		SetGenericTeamId(TeamAgent->GetGenericTeamId());
	}

	RamState = EIFSiegeRamAIState::Idle;
	StopStateTimer();
}

void AIFSiegeRamAIController::OnUnPossess()
{
	StopStateTimer();
	AssignedTarget.Reset();
	RamState = EIFSiegeRamAIState::Idle;
	Super::OnUnPossess();
}

void AIFSiegeRamAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStateTimer();
	AssignedTarget.Reset();
	Super::EndPlay(EndPlayReason);
}

void AIFSiegeRamAIController::HandleRamDied()
{
	StopStateTimer();
	StopMovement();
	AssignedTarget.Reset();
	RamState = EIFSiegeRamAIState::Idle;
}

void AIFSiegeRamAIController::OrderMoveToLocation(const FVector& Destination)
{
	AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(GetPawn());
	if (!IsValid(Ram) || !Ram->IsAlive())
	{
		return;
	}

	AssignedTarget.Reset();
	PendingMoveDestination = Destination;
	StuckPollCount = 0;
	SetRamState(EIFSiegeRamAIState::MovingToPoint);

	const UIFSiegeCrewComponent* const Crew = Ram->GetSiegeCrewComponent();
	if (IsValid(Crew) && Crew->CanOperate())
	{
		bPausedForNoCrew = false;
		Ram->NotifyMovementActive();
		MoveToLocation(Destination, RamApproachAcceptanceCm, false, true, true, false);
	}
	else
	{
		bPausedForNoCrew = true;
		StopMovement();
	}
}

void AIFSiegeRamAIController::OrderSiegeStructure(AIFStructure* TargetStructure)
{
	AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(GetPawn());
	if (!IsValid(Ram) || !Ram->IsAlive() || !IsValid(TargetStructure)
		|| !TargetStructure->IsStructureAlive()
		|| !IFTeamUtils::AreHostile(Ram, TargetStructure))
	{
		AssignedTarget.Reset();
		SetRamState(EIFSiegeRamAIState::Idle);
		return;
	}

	AssignedTarget = TargetStructure;
	if (IsWithinRamReach(*TargetStructure, *Ram))
	{
		StopMovement();
		FaceStructure(*TargetStructure, *Ram);
		SetRamState(EIFSiegeRamAIState::RammingStructure);
		return;
	}

	SetRamState(EIFSiegeRamAIState::ApproachingStructure);
	StuckPollCount = 0;
	const UIFSiegeCrewComponent* const Crew = Ram->GetSiegeCrewComponent();
	if (IsValid(Crew) && Crew->CanOperate())
	{
		bPausedForNoCrew = false;
		Ram->NotifyMovementActive();
		const FVector ApproachPt = ComputeStructureApproachPoint(*TargetStructure, *Ram);
		MoveToLocation(ApproachPt, RamApproachAcceptanceCm, false, true, true, false);
	}
	else
	{
		bPausedForNoCrew = true;
		StopMovement();
	}
}

void AIFSiegeRamAIController::SetRamState(EIFSiegeRamAIState NewState)
{
	RamState = NewState;
	if (NewState == EIFSiegeRamAIState::Idle)
	{
		StopStateTimer();
	}
	else
	{
		StartStateTimer();
	}
}

void AIFSiegeRamAIController::StartStateTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(StateTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		StateTimerHandle,
		this,
		&AIFSiegeRamAIController::HandleStateTick,
		RamActivePollSeconds,
		true,
		RamActivePollSeconds);
}

void AIFSiegeRamAIController::StopStateTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StateTimerHandle);
	}
}

void AIFSiegeRamAIController::HandleStateTick()
{
	AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(GetPawn());
	if (!IsValid(Ram) || !Ram->IsAlive())
	{
		HandleRamDied();
		return;
	}

	const UIFSiegeCrewComponent* const Crew = Ram->GetSiegeCrewComponent();
	const bool bCanOperate = IsValid(Crew) && Crew->CanOperate();
	if (UFloatingPawnMovement* const MoveComp = Ram->GetSiegeMovementComponent())
	{
		MoveComp->MaxSpeed = IsValid(Crew) ? (Ram->GetDefaultMoveSpeed() * Crew->GetCrewSpeedMultiplier()) : 0.f;
	}

	if (!bCanOperate)
	{
		bPausedForNoCrew = true;
		StopMovement();
		return;
	}

	const bool bJustResumedFromCrew = bPausedForNoCrew;
	bPausedForNoCrew = false;

	switch (RamState)
	{
	case EIFSiegeRamAIState::Idle:
		StopStateTimer();
		break;

	case EIFSiegeRamAIState::MovingToPoint:
		if (bJustResumedFromCrew)
		{
			StuckPollCount = 0;
			Ram->NotifyMovementActive();
			MoveToLocation(PendingMoveDestination, RamApproachAcceptanceCm, false, true, true, false);
		}
		else if (FVector::Dist2D(Ram->GetActorLocation(), PendingMoveDestination) <= RamMoveArrivalToleranceCm)
		{
			StuckPollCount = 0;
			SetRamState(EIFSiegeRamAIState::Idle);
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			if (++StuckPollCount >= RamMaxStuckPolls)
			{
				StuckPollCount = 0;
				SetRamState(EIFSiegeRamAIState::Idle);
			}
			else
			{
				Ram->NotifyMovementActive();
				MoveToLocation(PendingMoveDestination, RamApproachAcceptanceCm, false, true, true, false);
			}
		}
		else
		{
			StuckPollCount = 0;
			Ram->NotifyMovementActive();
		}
		break;

	case EIFSiegeRamAIState::ApproachingStructure:
	{
		AIFStructure* const Target = AssignedTarget.Get();
		if (!IsValid(Target) || !Target->IsStructureAlive())
		{
			StopMovement();
			AssignedTarget.Reset();
			SetRamState(EIFSiegeRamAIState::Idle);
			return;
		}
		if (IsWithinRamReach(*Target, *Ram))
		{
			StopMovement();
			FaceStructure(*Target, *Ram);
			SetRamState(EIFSiegeRamAIState::RammingStructure);
		}
		else if (bJustResumedFromCrew || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			Ram->NotifyMovementActive();
			const FVector ApproachPt = ComputeStructureApproachPoint(*Target, *Ram);
			MoveToLocation(ApproachPt, RamApproachAcceptanceCm, false, true, true, false);
		}
		else
		{
			Ram->NotifyMovementActive();
		}
		break;
	}

	case EIFSiegeRamAIState::RammingStructure:
	{
		AIFStructure* const Target = AssignedTarget.Get();
		if (!IsValid(Target) || !Target->IsStructureAlive())
		{
			AssignedTarget.Reset();
			SetRamState(EIFSiegeRamAIState::Idle);
			return;
		}
		if (!IsWithinRamReach(*Target, *Ram))
		{
			SetRamState(EIFSiegeRamAIState::ApproachingStructure);
			Ram->NotifyMovementActive();
			const FVector ApproachPt = ComputeStructureApproachPoint(*Target, *Ram);
			MoveToLocation(ApproachPt, RamApproachAcceptanceCm, false, true, true, false);
			return;
		}
		FaceStructure(*Target, *Ram);
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (!Ram->IsStrikeInProgress() && Now >= NextStrikeAllowedTime)
		{
			if (Ram->StartRamStrike(Target))
			{
				NextStrikeAllowedTime = Now + static_cast<double>(Ram->GetStrikeIntervalSeconds());
			}
		}
		break;
	}
	}
}

FVector AIFSiegeRamAIController::ComputeStructureApproachPoint(const AIFStructure& Target, const AIFBatteringRam& Ram) const
{
	const FVector RamLoc = Ram.GetActorLocation();
	const FVector Center = Target.GetActorLocation();
	const FVector Ext = Target.GetFootprintExtent();
	const FVector LocalPt = Target.GetActorTransform().InverseTransformPosition(RamLoc);

	const float HalfX = (Ext.X > 40.f) ? Ext.X : 200.f;
	const float HalfY = (Ext.Y > 40.f) ? Ext.Y : 200.f;
	const float NormX = FMath::Abs(LocalPt.X) / HalfX;
	const float NormY = FMath::Abs(LocalPt.Y) / HalfY;

	FVector OutwardDir = FVector::ForwardVector;
	float FaceHalfDepth = HalfY;
	if (NormY >= NormX)
	{
		const FVector Right = Target.GetActorRightVector().GetSafeNormal2D();
		OutwardDir = Right * ((LocalPt.Y >= 0.f) ? 1.f : -1.f);
		FaceHalfDepth = HalfY;
	}
	else
	{
		const FVector Forward = Target.GetActorForwardVector().GetSafeNormal2D();
		OutwardDir = Forward * ((LocalPt.X >= 0.f) ? 1.f : -1.f);
		FaceHalfDepth = HalfX;
	}

	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = FVector::ForwardVector;
	}
	return FVector(Center.X, Center.Y, RamLoc.Z) + OutwardDir * (FaceHalfDepth + Ram.GetRamStandoffOffsetCm());
}

bool AIFSiegeRamAIController::IsWithinRamReach(const AIFStructure& Target, const AIFBatteringRam& Ram) const
{
	return Target.GetHorizontalSurfaceDistance(Ram.GetActorLocation()) <= Ram.GetRamAttackReachCm();
}

void AIFSiegeRamAIController::FaceStructure(const AIFStructure& Target, AIFBatteringRam& Ram) const
{
	const FVector SurfacePt = Target.GetClosestSurfacePoint2D(Ram.GetActorLocation());
	const FVector ToTarget = (SurfacePt - Ram.GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		Ram.SetActorRotation(ToTarget.Rotation());
	}
}
