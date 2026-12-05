#include "AI/Commander/IFBTTask_CommanderLeapSlam.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Engine/World.h"

UIFBTTask_CommanderLeapSlam::UIFBTTask_CommanderLeapSlam()
{
	NodeName = TEXT("Commander LeapSlam");
	bNotifyTick = true;

	TargetKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UIFBTTask_CommanderLeapSlam, TargetKey), AActor::StaticClass());
	TargetKey.SelectedKeyName = IFCommanderBBKeys::CombatTarget;
}

EBTNodeResult::Type UIFBTTask_CommanderLeapSlam::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AActor* const Target = IsValid(BB) ? Cast<AActor>(BB->GetValueAsObject(TargetKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(AIController) || !IsValid(BB) || !IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(Target) || !IsValid(World))
	{
		return EBTNodeResult::Failed;
	}

	AIController->StopMovement();

	const FVector ToTarget = (Target->GetActorLocation() - Commander->GetActorLocation()).GetSafeNormal2D();
	if (!ToTarget.IsNearlyZero())
	{
		const FRotator Current = Commander->GetActorRotation();
		Commander->SetActorRotation(FRotator(Current.Pitch, ToTarget.Rotation().Yaw, Current.Roll));
	}

	if (!Combat->RequestLeapSlam())
	{
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldUseLeapSlam, false);
		return EBTNodeResult::Failed;
	}

	BB->SetValueAsBool(IFCommanderBBKeys::bShouldUseLeapSlam, false);

	if (FIFCommanderLeapSlamMemory* const Mem = reinterpret_cast<FIFCommanderLeapSlamMemory*>(NodeMemory))
	{
		Mem->TimeoutAtTime = World->GetTimeSeconds() + MaxExecutionSeconds;
	}

	return EBTNodeResult::InProgress;
}

void UIFBTTask_CommanderLeapSlam::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickTask(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* const AIController = OwnerComp.GetAIOwner();
	const UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	const UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(World))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const FIFCommanderLeapSlamMemory* const Mem = reinterpret_cast<const FIFCommanderLeapSlamMemory*>(NodeMemory);
	if (!Combat->IsAttacking() || (Mem && World->GetTimeSeconds() >= Mem->TimeoutAtTime))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	// Drive normal character movement toward CombatTarget mid-leap (matching Player steering without Root Motion).
	if (const AActor* const Target = IsValid(BB) ? Cast<AActor>(BB->GetValueAsObject(TargetKey.SelectedKeyName)) : nullptr;
		IsValid(Target))
	{
		const FVector Delta2D = (Target->GetActorLocation() - Commander->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
		const float Dist2D = Delta2D.Size();
		if (Dist2D > KINDA_SMALL_NUMBER)
		{
			const FVector Dir2D = Delta2D / Dist2D;
			const FRotator Current = Commander->GetActorRotation();
			Commander->SetActorRotation(FRotator(Current.Pitch, Dir2D.Rotation().Yaw, Current.Roll));

			if (Dist2D > LeapStopDistanceCm)
			{
				Commander->AddMovementInput(Dir2D, 1.0f);
			}
		}
	}
}
