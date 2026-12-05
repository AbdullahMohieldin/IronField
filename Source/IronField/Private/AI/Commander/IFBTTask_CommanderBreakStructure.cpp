#include "AI/Commander/IFBTTask_CommanderBreakStructure.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Engine/World.h"

namespace
{
	float FaceStructurePoint2D(AActor& Actor, const FVector& SurfacePoint, float DeltaSeconds)
	{
		const FVector ToSurface = (SurfacePoint - Actor.GetActorLocation()).GetSafeNormal2D();
		if (ToSurface.IsNearlyZero())
		{
			return 0.f;
		}

		const FRotator Current = Actor.GetActorRotation();
		const float TargetYaw = ToSurface.Rotation().Yaw;
		const float YawError = FMath::Abs(FMath::FindDeltaAngleDegrees(Current.Yaw, TargetYaw));
		const float NewYaw = (DeltaSeconds > 0.f)
			? FMath::RInterpTo(Current, FRotator(Current.Pitch, TargetYaw, Current.Roll), DeltaSeconds, 14.f).Yaw
			: TargetYaw;
		Actor.SetActorRotation(FRotator(Current.Pitch, NewYaw, Current.Roll));
		return YawError;
	}

	bool IsValidBreakTarget(const AIFDuskCommanderCharacter& Commander, const AIFStructure* Structure)
	{
		if (!IsValid(Structure) || !Structure->IsStructureAlive() || !IFTeamUtils::AreHostile(&Commander, Structure))
		{
			return false;
		}
		if (const AIFGateDoor* const GateDoor = Cast<AIFGateDoor>(Structure); IsValid(GateDoor) && GateDoor->IsGateOpen())
		{
			return false;
		}
		return true;
	}
}

UIFBTTask_CommanderBreakStructure::UIFBTTask_CommanderBreakStructure()
{
	NodeName = TEXT("Commander Break Structure");
	bNotifyTick = true;

	StructureKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UIFBTTask_CommanderBreakStructure, StructureKey), AIFStructure::StaticClass());
	StructureKey.SelectedKeyName = IFCommanderBBKeys::BlockingStructure;
}

EBTNodeResult::Type UIFBTTask_CommanderBreakStructure::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AIFStructure* const Structure = IsValid(BB) ? Cast<AIFStructure>(BB->GetValueAsObject(StructureKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(AIController) || !IsValid(BB) || !IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(World))
	{
		return EBTNodeResult::Failed;
	}

	if (!IsValidBreakTarget(*Commander, Structure))
	{
		BB->ClearValue(IFCommanderBBKeys::BlockingStructure);
		BB->ClearValue(IFCommanderBBKeys::BlockingStructureApproachLocation);
		return EBTNodeResult::Succeeded;
	}

	const FVector SelfLoc = Commander->GetActorLocation();
	if (Structure->GetHorizontalSurfaceDistance(SelfLoc) > MaxStructureReachCm)
	{
		return EBTNodeResult::Failed;
	}

	AIController->StopMovement();
	const FVector ClosestSurface = Structure->GetClosestSurfacePoint2D(SelfLoc);
	const float YawError = FaceStructurePoint2D(*Commander, ClosestSurface, 0.f);
	if (YawError <= 40.f)
	{
		Combat->RequestAttack();
	}

	if (FIFCommanderBreakStructMemory* const Mem = reinterpret_cast<FIFCommanderBreakStructMemory*>(NodeMemory))
	{
		Mem->NextSwingTime = World->GetTimeSeconds() + SwingInputIntervalSeconds;
	}

	return EBTNodeResult::InProgress;
}

void UIFBTTask_CommanderBreakStructure::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickTask(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AIFStructure* const Structure = IsValid(BB) ? Cast<AIFStructure>(BB->GetValueAsObject(StructureKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(BB) || !IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(World))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	if (!IsValidBreakTarget(*Commander, Structure))
	{
		BB->ClearValue(IFCommanderBBKeys::BlockingStructure);
		BB->ClearValue(IFCommanderBBKeys::BlockingStructureApproachLocation);
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const FVector SelfLoc = Commander->GetActorLocation();
	if (Structure->GetHorizontalSurfaceDistance(SelfLoc) > MaxStructureReachCm)
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	const float YawError = FaceStructurePoint2D(*Commander, Structure->GetClosestSurfacePoint2D(SelfLoc), DeltaSeconds);

	FIFCommanderBreakStructMemory* const Mem = reinterpret_cast<FIFCommanderBreakStructMemory*>(NodeMemory);
	if (!Mem)
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const float Now = World->GetTimeSeconds();
	if (Now >= Mem->NextSwingTime && YawError <= 40.f)
	{
		Combat->RequestAttack();
		Mem->NextSwingTime = Now + SwingInputIntervalSeconds;
	}
}
