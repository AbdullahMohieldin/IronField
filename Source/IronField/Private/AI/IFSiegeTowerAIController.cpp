#include "AI/IFSiegeTowerAIController.h"

#include "Castle/IFStructure.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFSiegeTower.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr float TowerActivePollSeconds = 0.25f;
	constexpr float TowerMoveArrivalToleranceCm = 145.f;
	constexpr float TowerApproachAcceptanceCm = 80.f;
	constexpr int32 TowerMaxStuckPolls = 6;
}

AIFSiegeTowerAIController::AIFSiegeTowerAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

void AIFSiegeTowerAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const IGenericTeamAgentInterface* const TeamAgent = Cast<IGenericTeamAgentInterface>(InPawn))
	{
		SetGenericTeamId(TeamAgent->GetGenericTeamId());
	}

	TowerState = EIFSiegeTowerAIState::Idle;
	StopStateTimer();
}

void AIFSiegeTowerAIController::OnUnPossess()
{
	StopStateTimer();
	AssignedWall.Reset();
	TowerState = EIFSiegeTowerAIState::Idle;
	Super::OnUnPossess();
}

void AIFSiegeTowerAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStateTimer();
	AssignedWall.Reset();
	Super::EndPlay(EndPlayReason);
}

void AIFSiegeTowerAIController::HandleTowerDied()
{
	StopStateTimer();
	StopMovement();
	AssignedWall.Reset();
	TowerState = EIFSiegeTowerAIState::Idle;
}

void AIFSiegeTowerAIController::OrderMoveToLocation(const FVector& Destination)
{
	AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(GetPawn());
	if (!IsValid(Tower) || !Tower->IsAlive() || Tower->IsDocked())
	{
		return;
	}

	AssignedWall.Reset();
	PendingMoveDestination = Destination;
	StuckPollCount = 0;
	SetTowerState(EIFSiegeTowerAIState::MovingToPoint);

	const UIFSiegeCrewComponent* const Crew = Tower->GetSiegeCrewComponent();
	if (IsValid(Crew) && Crew->CanOperate())
	{
		bPausedForNoCrew = false;
		Tower->NotifyMovementActive();
		MoveToLocation(Destination, TowerApproachAcceptanceCm, false, true, true, false);
	}
	else
	{
		bPausedForNoCrew = true;
		StopMovement();
	}
}

void AIFSiegeTowerAIController::OrderDockWall(AIFStructure* TargetWall)
{
	AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(GetPawn());
	if (!IsValid(Tower) || !Tower->IsAlive() || Tower->IsDocked())
	{
		return;
	}
	if (!IsValid(TargetWall)
		|| !TargetWall->IsStructureAlive()
		|| TargetWall->GetStructureType() != EIFStructureType::WallSegment
		|| !IFTeamUtils::AreHostile(Tower, TargetWall))
	{
		return;
	}

	AssignedWall = TargetWall;
	if (IsWithinDockReach(*TargetWall, *Tower))
	{
		AlignAndDock(*TargetWall, *Tower);
		return;
	}

	SetTowerState(EIFSiegeTowerAIState::ApproachingWall);
	StuckPollCount = 0;
	const UIFSiegeCrewComponent* const Crew = Tower->GetSiegeCrewComponent();
	if (IsValid(Crew) && Crew->CanOperate())
	{
		bPausedForNoCrew = false;
		Tower->NotifyMovementActive();
		FVector FacingDir = FVector::ForwardVector;
		const FVector DockPt = ComputeWallDockPoint(*TargetWall, *Tower, FacingDir);
		MoveToLocation(DockPt, TowerApproachAcceptanceCm, false, true, true, false);
	}
	else
	{
		bPausedForNoCrew = true;
		StopMovement();
	}
}

void AIFSiegeTowerAIController::SetTowerState(EIFSiegeTowerAIState NewState)
{
	TowerState = NewState;
	if (NewState == EIFSiegeTowerAIState::Idle || NewState == EIFSiegeTowerAIState::Docked)
	{
		StopStateTimer();
	}
	else
	{
		StartStateTimer();
	}
}

void AIFSiegeTowerAIController::StartStateTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(StateTimerHandle))
	{
		return;
	}
	World->GetTimerManager().SetTimer(
		StateTimerHandle,
		this,
		&AIFSiegeTowerAIController::HandleStateTick,
		TowerActivePollSeconds,
		true,
		TowerActivePollSeconds);
}

void AIFSiegeTowerAIController::StopStateTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StateTimerHandle);
	}
}

void AIFSiegeTowerAIController::HandleStateTick()
{
	AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(GetPawn());
	if (!IsValid(Tower) || !Tower->IsAlive())
	{
		HandleTowerDied();
		return;
	}

	if (Tower->IsDocked())
	{
		SetTowerState(EIFSiegeTowerAIState::Docked);
		return;
	}

	const UIFSiegeCrewComponent* const Crew = Tower->GetSiegeCrewComponent();
	const bool bCanOperate = IsValid(Crew) && Crew->CanOperate();
	if (UFloatingPawnMovement* const MoveComp = Tower->GetSiegeMovementComponent())
	{
		MoveComp->MaxSpeed = IsValid(Crew) ? (Tower->GetDefaultMoveSpeed() * Crew->GetCrewSpeedMultiplier()) : 0.f;
	}

	if (!bCanOperate)
	{
		bPausedForNoCrew = true;
		StopMovement();
		return;
	}

	const bool bJustResumedFromCrew = bPausedForNoCrew;
	bPausedForNoCrew = false;

	switch (TowerState)
	{
	case EIFSiegeTowerAIState::Idle:
	case EIFSiegeTowerAIState::Docked:
		StopStateTimer();
		break;

	case EIFSiegeTowerAIState::MovingToPoint:
		if (bJustResumedFromCrew)
		{
			StuckPollCount = 0;
			Tower->NotifyMovementActive();
			MoveToLocation(PendingMoveDestination, TowerApproachAcceptanceCm, false, true, true, false);
		}
		else if (FVector::Dist2D(Tower->GetActorLocation(), PendingMoveDestination) <= TowerMoveArrivalToleranceCm)
		{
			StuckPollCount = 0;
			SetTowerState(EIFSiegeTowerAIState::Idle);
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			if (++StuckPollCount >= TowerMaxStuckPolls)
			{
				StuckPollCount = 0;
				SetTowerState(EIFSiegeTowerAIState::Idle);
			}
			else
			{
				Tower->NotifyMovementActive();
				MoveToLocation(PendingMoveDestination, TowerApproachAcceptanceCm, false, true, true, false);
			}
		}
		else
		{
			StuckPollCount = 0;
			Tower->NotifyMovementActive();
		}
		break;

	case EIFSiegeTowerAIState::ApproachingWall:
	{
		AIFStructure* const Wall = AssignedWall.Get();
		if (!IsValid(Wall) || !Wall->IsStructureAlive())
		{
			StopMovement();
			AssignedWall.Reset();
			SetTowerState(EIFSiegeTowerAIState::Idle);
			return;
		}
		if (IsWithinDockReach(*Wall, *Tower))
		{
			AlignAndDock(*Wall, *Tower);
			return;
		}
		if (bJustResumedFromCrew || GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			Tower->NotifyMovementActive();
			FVector FacingDir = FVector::ForwardVector;
			const FVector DockPt = ComputeWallDockPoint(*Wall, *Tower, FacingDir);
			MoveToLocation(DockPt, TowerApproachAcceptanceCm, false, true, true, false);
		}
		else
		{
			Tower->NotifyMovementActive();
		}
		break;
	}
	}
}

FVector AIFSiegeTowerAIController::ComputeWallDockPoint(
	const AIFStructure& Wall,
	const AIFSiegeTower& Tower,
	FVector& OutFacingDir) const
{
	const FVector TowerLoc = Tower.GetActorLocation();
	const FVector WallCenter = Wall.GetActorLocation();
	const FVector WallRight = Wall.GetActorRightVector().GetSafeNormal2D();
	const float SideSign = (FVector::DotProduct(TowerLoc - WallCenter, WallRight) >= 0.f) ? 1.f : -1.f;
	const FVector OutwardDir = WallRight.IsNearlyZero() ? FVector::ForwardVector : (WallRight * SideSign);

	const FVector WallExtent = Wall.GetFootprintExtent();
	const float WallHalfThicknessCm = (WallExtent.Y > 50.f) ? WallExtent.Y : 200.f;

	OutFacingDir = -OutwardDir;
	return FVector(WallCenter.X, WallCenter.Y, TowerLoc.Z)
		+ OutwardDir * (WallHalfThicknessCm + Tower.GetDockStandoffDistanceCm());
}

bool AIFSiegeTowerAIController::IsWithinDockReach(const AIFStructure& Wall, const AIFSiegeTower& Tower) const
{
	return Wall.GetHorizontalSurfaceDistance(Tower.GetActorLocation()) <= Tower.GetDockTriggerDistanceCm();
}

void AIFSiegeTowerAIController::AlignAndDock(AIFStructure& Wall, AIFSiegeTower& Tower)
{
	StopMovement();

	FVector FacingDir = FVector::ForwardVector;
	FVector DockLoc = ComputeWallDockPoint(Wall, Tower, FacingDir);
	DockLoc.Z = Tower.GetActorLocation().Z;

	Tower.SetActorLocationAndRotation(DockLoc, FacingDir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
	if (Tower.DockToWall(&Wall))
	{
		SetTowerState(EIFSiegeTowerAIState::Docked);
	}
	else
	{
		SetTowerState(EIFSiegeTowerAIState::Idle);
	}
}
