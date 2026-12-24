#include "AI/IFSiegeEngineAIController.h"

#include "AI/IFAIDeveloperSettings.h"
#include "AI/IFNavAreas.h"
#include "Castle/IFStructure.h"
#include "Character/IFBatteringRam.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFSiegeTower.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "Navigation/CrowdManager.h"
#include "Navigation/PathFollowingComponent.h"
#include "Siege/IFSiegeEngine.h"
#include "TimerManager.h"

namespace
{
	constexpr float SiegeMoveArrivalToleranceCm = 140.f;
	constexpr float SiegeApproachAcceptanceCm = 75.f;
	constexpr int32 SiegeMaxStuckPolls = 6;
}

AIFSiegeEngineAIController::AIFSiegeEngineAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultNavigationFilterClass = UIFNavFilter_GroundOnly::StaticClass();
}

void AIFSiegeEngineAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	EngineState = EIFSiegeEngineAIState::Idle;
	AssignedTarget.Reset();
	StuckPollCount = 0;
	bPausedForNoCrew = false;
	StopStateTimer();
	RegisterCrowdObstacle();
}

void AIFSiegeEngineAIController::OnUnPossess()
{
	StopStateTimer();
	UnregisterCrowdObstacle();
	AssignedTarget.Reset();
	EngineState = EIFSiegeEngineAIState::Idle;
	Super::OnUnPossess();
}

void AIFSiegeEngineAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStateTimer();
	UnregisterCrowdObstacle();
	AssignedTarget.Reset();
	Super::EndPlay(EndPlayReason);
}

void AIFSiegeEngineAIController::HandleEngineDied()
{
	StopStateTimer();
	StopMovement();
	UnregisterCrowdObstacle();
	AssignedTarget.Reset();
	EngineState = EIFSiegeEngineAIState::Idle;
}

void AIFSiegeEngineAIController::RegisterCrowdObstacle()
{
	if (bRegisteredAsCrowdObstacle)
	{
		return;
	}
	if (UCrowdManager* const Manager = UCrowdManager::GetCurrent(GetWorld()))
	{
		Manager->RegisterAgent(this);
		bRegisteredAsCrowdObstacle = true;
	}
}

void AIFSiegeEngineAIController::UnregisterCrowdObstacle()
{
	if (!bRegisteredAsCrowdObstacle)
	{
		return;
	}
	if (UCrowdManager* const Manager = UCrowdManager::GetCurrent(GetWorld()))
	{
		Manager->UnregisterAgent(this);
	}
	bRegisteredAsCrowdObstacle = false;
}

FVector AIFSiegeEngineAIController::GetCrowdAgentLocation() const
{
	const APawn* const ControlledPawn = GetPawn();
	return IsValid(ControlledPawn) ? ControlledPawn->GetActorLocation() : FAISystem::InvalidLocation;
}

FVector AIFSiegeEngineAIController::GetCrowdAgentVelocity() const
{
	const APawn* const ControlledPawn = GetPawn();
	return IsValid(ControlledPawn) ? ControlledPawn->GetVelocity() : FVector::ZeroVector;
}

void AIFSiegeEngineAIController::GetCrowdAgentCollisions(float& CylinderRadius, float& CylinderHalfHeight) const
{
	if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(GetPawn()))
	{
		CylinderRadius = FMath::Max(Engine->GetCombatRadiusCm(), 150.f);
		CylinderHalfHeight = Cast<AIFSiegeTower>(Engine) ? 225.f : 120.f;
		return;
	}
	CylinderRadius = 150.f;
	CylinderHalfHeight = 120.f;
}

float AIFSiegeEngineAIController::GetCrowdAgentMaxSpeed() const
{
	if (const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(GetPawn()))
	{
		return Engine->GetDefaultMoveSpeed();
	}
	return 0.f;
}

FName AIFSiegeEngineAIController::GetCurrentAIStateName() const
{
	switch (EngineState)
	{
	case EIFSiegeEngineAIState::Idle:              return TEXT("Idle");
	case EIFSiegeEngineAIState::Moving:            return TEXT("Moving");
	case EIFSiegeEngineAIState::ApproachingTarget: return TEXT("ApproachingTarget");
	case EIFSiegeEngineAIState::Operating:         return TEXT("Operating");
	default:                                       return NAME_None;
	}
}

bool AIFSiegeEngineAIController::CanAcceptOrder(const FIFTacticalOrder& Order) const
{
	const AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(GetPawn());
	if (!IsValid(Engine) || !Engine->IsAlive())
	{
		return false;
	}

	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(Engine); IsValid(Tower) && Tower->IsDocked())
	{
		return Order.Type == EIFOrderType::Stop;
	}

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
	case EIFOrderType::Stop:
		return true;

	case EIFOrderType::AttackTarget:
		if (Cast<AIFBatteringRam>(Engine))
		{
			const AIFStructure* const Struct = Cast<AIFStructure>(Order.TargetActor.Get());
			return IsValid(Struct) && Struct->IsStructureAlive() && IFTeamUtils::AreHostile(Engine, Struct);
		}
		return false;

	case EIFOrderType::DockWall:
		if (Cast<AIFSiegeTower>(Engine))
		{
			const AIFStructure* const Wall = Cast<AIFStructure>(Order.TargetActor.Get());
			return IsValid(Wall) && Wall->IsStructureAlive()
				&& Wall->GetStructureType() == EIFStructureType::WallSegment
				&& IFTeamUtils::AreHostile(Engine, Wall);
		}
		return false;

	default:
		return false;
	}
}

void AIFSiegeEngineAIController::ReceiveOrder(const FIFTacticalOrder& Order)
{
	Super::ReceiveOrder(Order);

	switch (Order.Type)
	{
	case EIFOrderType::MoveTo:
		OrderMoveToLocation(Order.TargetLocation);
		break;

	case EIFOrderType::AttackTarget:
		OrderSiegeStructure(Cast<AIFStructure>(Order.TargetActor.Get()));
		break;

	case EIFOrderType::DockWall:
		OrderDockWall(Cast<AIFStructure>(Order.TargetActor.Get()));
		break;

	case EIFOrderType::Stop:
		StopMovement();
		AssignedTarget.Reset();
		StuckPollCount = 0;
		SetEngineState(EIFSiegeEngineAIState::Idle);
		break;

	default:
		break;
	}
}

void AIFSiegeEngineAIController::OrderMoveToLocation(const FVector& Destination)
{
	AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(GetPawn());
	if (!IsValid(Engine) || !Engine->IsAlive())
	{
		return;
	}
	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(Engine); IsValid(Tower) && Tower->IsDocked())
	{
		return;
	}

	AssignedTarget.Reset();
	PendingMoveDestination = Destination;
	StuckPollCount = 0;
	SyncNavigationRevision();
	SetEngineState(EIFSiegeEngineAIState::Moving);

	const UIFSiegeCrewComponent* const Crew = Engine->GetSiegeCrewComponent();
	if (IsValid(Crew) && Crew->CanOperate())
	{
		bPausedForNoCrew = false;
		Engine->NotifyMovementActive();
		MoveToLocation(Destination, SiegeApproachAcceptanceCm, false, true, true, false, UIFNavFilter_GroundOnly::StaticClass());
	}
	else
	{
		bPausedForNoCrew = true;
		StopMovement();
	}
}

void AIFSiegeEngineAIController::OrderSiegeStructure(AIFStructure* TargetStructure)
{
	AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(GetPawn());
	if (!IsValid(Ram) || !Ram->IsAlive() || !IsValid(TargetStructure)
		|| !TargetStructure->IsStructureAlive()
		|| !IFTeamUtils::AreHostile(Ram, TargetStructure))
	{
		AssignedTarget.Reset();
		SetEngineState(EIFSiegeEngineAIState::Idle);
		return;
	}

	AssignedTarget = TargetStructure;
	StuckPollCount = 0;
	SyncNavigationRevision();

	if (IsWithinOperatingReach(*TargetStructure, *Ram))
	{
		StopMovement();
		SetEngineState(EIFSiegeEngineAIState::Operating);
		OperateOnTarget(*TargetStructure, *Ram);
		return;
	}

	SetEngineState(EIFSiegeEngineAIState::ApproachingTarget);
	IssueApproachMove(*TargetStructure, *Ram);
}

void AIFSiegeEngineAIController::OrderDockWall(AIFStructure* TargetWall)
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

	AssignedTarget = TargetWall;
	StuckPollCount = 0;
	SyncNavigationRevision();

	if (IsWithinOperatingReach(*TargetWall, *Tower))
	{
		StopMovement();
		SetEngineState(EIFSiegeEngineAIState::Operating);
		OperateOnTarget(*TargetWall, *Tower);
		return;
	}

	SetEngineState(EIFSiegeEngineAIState::ApproachingTarget);
	IssueApproachMove(*TargetWall, *Tower);
}

void AIFSiegeEngineAIController::SetEngineState(EIFSiegeEngineAIState NewState)
{
	EngineState = NewState;
	if (NewState == EIFSiegeEngineAIState::Idle)
	{
		StopStateTimer();
		return;
	}

	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(GetPawn());
		IsValid(Tower) && Tower->IsDocked() && NewState == EIFSiegeEngineAIState::Operating)
	{
		StopStateTimer();
		return;
	}

	StartStateTimer();
}

void AIFSiegeEngineAIController::StartStateTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(StateTimerHandle))
	{
		return;
	}

	const UIFAIDeveloperSettings* const Settings = UIFAIDeveloperSettings::Get();
	const float Interval = Settings ? Settings->CombatTickInterval : 0.25f;
	SetStaggeredTimer(StateTimerHandle, this, &AIFSiegeEngineAIController::HandleStateTick, Interval);
}

void AIFSiegeEngineAIController::StopStateTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StateTimerHandle);
	}
}

void AIFSiegeEngineAIController::HandleStateTick()
{
	AIFSiegeEngine* const Engine = Cast<AIFSiegeEngine>(GetPawn());
	if (!IsValid(Engine) || !Engine->IsAlive())
	{
		HandleEngineDied();
		return;
	}

	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(Engine); IsValid(Tower) && Tower->IsDocked())
	{
		SetEngineState(EIFSiegeEngineAIState::Operating);
		return;
	}

	const UIFSiegeCrewComponent* const Crew = Engine->GetSiegeCrewComponent();
	const bool bCanOperate = IsValid(Crew) && Crew->CanOperate();
	if (UFloatingPawnMovement* const MoveComp = Engine->GetSiegeMovementComponent())
	{
		MoveComp->MaxSpeed = IsValid(Crew) ? (Engine->GetDefaultMoveSpeed() * Crew->GetCrewSpeedMultiplier()) : 0.f;
	}

	if (!bCanOperate)
	{
		bPausedForNoCrew = true;
		StopMovement();
		DrawUnitDebugText(TEXT("NO CREW"));
		return;
	}

	const bool bJustResumedFromCrew = bPausedForNoCrew;
	bPausedForNoCrew = false;
	const bool bNavChanged = HasNavigationRevisionChanged();
	if (bNavChanged)
	{
		SyncNavigationRevision();
	}

	switch (EngineState)
	{
	case EIFSiegeEngineAIState::Idle:
		StopStateTimer();
		break;

	case EIFSiegeEngineAIState::Moving:
		if (bJustResumedFromCrew || bNavChanged)
		{
			StuckPollCount = 0;
			Engine->NotifyMovementActive();
			MoveToLocation(PendingMoveDestination, SiegeApproachAcceptanceCm, false, true, true, false, UIFNavFilter_GroundOnly::StaticClass());
		}
		else if (FVector::Dist2D(Engine->GetActorLocation(), PendingMoveDestination) <= SiegeMoveArrivalToleranceCm)
		{
			StuckPollCount = 0;
			SetEngineState(EIFSiegeEngineAIState::Idle);
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			if (++StuckPollCount >= SiegeMaxStuckPolls)
			{
				StuckPollCount = 0;
				SetEngineState(EIFSiegeEngineAIState::Idle);
			}
			else
			{
				Engine->NotifyMovementActive();
				MoveToLocation(PendingMoveDestination, SiegeApproachAcceptanceCm, false, true, true, false, UIFNavFilter_GroundOnly::StaticClass());
			}
		}
		else
		{
			StuckPollCount = 0;
			Engine->NotifyMovementActive();
		}
		break;

	case EIFSiegeEngineAIState::ApproachingTarget:
	{
		AIFStructure* const Target = AssignedTarget.Get();
		if (!IsValid(Target) || !Target->IsStructureAlive())
		{
			StopMovement();
			AssignedTarget.Reset();
			SetEngineState(EIFSiegeEngineAIState::Idle);
			return;
		}
		if (IsWithinOperatingReach(*Target, *Engine))
		{
			StopMovement();
			StuckPollCount = 0;
			SetEngineState(EIFSiegeEngineAIState::Operating);
			OperateOnTarget(*Target, *Engine);
			return;
		}
		if (bJustResumedFromCrew || bNavChanged)
		{
			StuckPollCount = 0;
			IssueApproachMove(*Target, *Engine);
		}
		else if (GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			if (++StuckPollCount >= SiegeMaxStuckPolls)
			{
				StuckPollCount = 0;
				AssignedTarget.Reset();
				SetEngineState(EIFSiegeEngineAIState::Idle);
			}
			else
			{
				IssueApproachMove(*Target, *Engine);
			}
		}
		else
		{
			StuckPollCount = 0;
			Engine->NotifyMovementActive();
		}
		break;
	}

	case EIFSiegeEngineAIState::Operating:
	{
		AIFStructure* const Target = AssignedTarget.Get();
		if (!IsValid(Target) || !Target->IsStructureAlive())
		{
			AssignedTarget.Reset();
			SetEngineState(EIFSiegeEngineAIState::Idle);
			return;
		}
		if (!IsWithinOperatingReach(*Target, *Engine))
		{
			SetEngineState(EIFSiegeEngineAIState::ApproachingTarget);
			IssueApproachMove(*Target, *Engine);
			return;
		}
		OperateOnTarget(*Target, *Engine);
		break;
	}
	}

	DrawUnitDebugText();
}

bool AIFSiegeEngineAIController::IssueApproachMove(AIFStructure& Target, AIFSiegeEngine& Engine)
{
	const UIFSiegeCrewComponent* const Crew = Engine.GetSiegeCrewComponent();
	if (!IsValid(Crew) || !Crew->CanOperate())
	{
		bPausedForNoCrew = true;
		StopMovement();
		return false;
	}

	bPausedForNoCrew = false;
	Engine.NotifyMovementActive();
	FVector FacingDir = FVector::ForwardVector;
	const FVector ApproachPt = ComputeApproachPoint(Target, Engine, FacingDir);
	MoveToLocation(ApproachPt, SiegeApproachAcceptanceCm, false, true, true, false, UIFNavFilter_GroundOnly::StaticClass());
	return true;
}

FVector AIFSiegeEngineAIController::ComputeApproachPoint(
	const AIFStructure& Target,
	const AIFSiegeEngine& Engine,
	FVector& OutFacingDir) const
{
	const FVector EngineLoc = Engine.GetActorLocation();
	const FVector Center = Target.GetActorLocation();
	const FVector Ext = Target.GetFootprintExtent();

	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(&Engine))
	{
		const FVector WallRight = Target.GetActorRightVector().GetSafeNormal2D();
		const float SideSign = (FVector::DotProduct(EngineLoc - Center, WallRight) >= 0.f) ? 1.f : -1.f;
		const FVector OutwardDir = WallRight.IsNearlyZero() ? FVector::ForwardVector : (WallRight * SideSign);
		const float WallHalfThickness = (Ext.Y > 50.f) ? Ext.Y : 200.f;
		OutFacingDir = -OutwardDir;
		return FVector(Center.X, Center.Y, EngineLoc.Z)
			+ OutwardDir * (WallHalfThickness + Tower->GetDockStandoffDistanceCm());
	}

	const AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(&Engine);
	const float Standoff = Ram ? Ram->GetRamStandoffOffsetCm() : 150.f;
	const FVector LocalPt = Target.GetActorTransform().InverseTransformPosition(EngineLoc);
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
	OutFacingDir = -OutwardDir;
	return FVector(Center.X, Center.Y, EngineLoc.Z) + OutwardDir * (FaceHalfDepth + Standoff);
}

bool AIFSiegeEngineAIController::IsWithinOperatingReach(const AIFStructure& Target, const AIFSiegeEngine& Engine) const
{
	const float Dist = Target.GetHorizontalSurfaceDistance(Engine.GetActorLocation());
	if (const AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(&Engine))
	{
		return Dist <= Tower->GetDockTriggerDistanceCm();
	}
	if (const AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(&Engine))
	{
		return Dist <= Ram->GetRamAttackReachCm();
	}
	return false;
}

void AIFSiegeEngineAIController::FaceStructure(const AIFStructure& Target, AIFSiegeEngine& Engine) const
{
	const FVector SurfacePt = Target.GetClosestSurfacePoint2D(Engine.GetActorLocation());
	const FVector ToTarget = (SurfacePt - Engine.GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		Engine.SetActorRotation(ToTarget.Rotation());
	}
}

void AIFSiegeEngineAIController::OperateOnTarget(AIFStructure& Target, AIFSiegeEngine& Engine)
{
	if (AIFBatteringRam* const Ram = Cast<AIFBatteringRam>(&Engine))
	{
		FaceStructure(Target, Engine);
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (!Ram->IsStrikeInProgress() && Now >= NextStrikeAllowedTime)
		{
			if (Ram->StartRamStrike(&Target))
			{
				NextStrikeAllowedTime = Now + static_cast<double>(Ram->GetStrikeIntervalSeconds());
			}
		}
		return;
	}

	if (AIFSiegeTower* const Tower = Cast<AIFSiegeTower>(&Engine))
	{
		FVector FacingDir = FVector::ForwardVector;
		FVector DockLoc = ComputeApproachPoint(Target, Engine, FacingDir);
		DockLoc.Z = Tower->GetActorLocation().Z;
		Tower->SetActorLocationAndRotation(DockLoc, FacingDir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
		if (Tower->DockToWall(&Target))
		{
			SetEngineState(EIFSiegeEngineAIState::Operating);
		}
		else
		{
			SetEngineState(EIFSiegeEngineAIState::Idle);
		}
	}
}
