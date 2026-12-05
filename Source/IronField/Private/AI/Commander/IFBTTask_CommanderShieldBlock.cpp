#include "AI/Commander/IFBTTask_CommanderShieldBlock.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Engine/World.h"

UIFBTTask_CommanderShieldBlock::UIFBTTask_CommanderShieldBlock()
{
	NodeName = TEXT("Commander Shield Block");
	bNotifyTick = true;

	TargetKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UIFBTTask_CommanderShieldBlock, TargetKey), AActor::StaticClass());
	TargetKey.SelectedKeyName = IFCommanderBBKeys::CombatTarget;
}

EBTNodeResult::Type UIFBTTask_CommanderShieldBlock::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AActor* const Target = IsValid(BB) ? Cast<AActor>(BB->GetValueAsObject(TargetKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(AIController) || !IsValid(BB) || !IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(World))
	{
		return EBTNodeResult::Failed;
	}

	AIController->StopMovement();

	if (IsValid(Target))
	{
		const FVector ToTarget = (Target->GetActorLocation() - Commander->GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			const FRotator Current = Commander->GetActorRotation();
			Commander->SetActorRotation(FRotator(Current.Pitch, ToTarget.Rotation().Yaw, Current.Roll));
		}
	}

	Combat->StartBlock();
	if (!Combat->IsBlocking())
	{
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
		return EBTNodeResult::Failed;
	}

	if (FIFCommanderShieldBlockMemory* const Mem = reinterpret_cast<FIFCommanderShieldBlockMemory*>(NodeMemory))
	{
		Mem->BlockEndTime = World->GetTimeSeconds() + BlockDurationSeconds;
	}

	return EBTNodeResult::InProgress;
}

void UIFBTTask_CommanderShieldBlock::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickTask(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(World))
	{
		if (IsValid(Combat) && Combat->IsBlocking())
		{
			Combat->StopBlock();
		}
		if (IsValid(BB))
		{
			BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
		}
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	if (IsValid(BB))
	{
		if (const AActor* const Target = Cast<AActor>(BB->GetValueAsObject(TargetKey.SelectedKeyName)); IsValid(Target))
		{
			const FVector ToTarget = (Target->GetActorLocation() - Commander->GetActorLocation()).GetSafeNormal2D();
			if (!ToTarget.IsNearlyZero())
			{
				const FRotator Current = Commander->GetActorRotation();
				Commander->SetActorRotation(FRotator(Current.Pitch, ToTarget.Rotation().Yaw, Current.Roll));
			}
		}
	}

	const FIFCommanderShieldBlockMemory* const Mem = reinterpret_cast<const FIFCommanderShieldBlockMemory*>(NodeMemory);
	if (!Combat->IsBlocking() || (Mem && World->GetTimeSeconds() >= Mem->BlockEndTime))
	{
		if (Combat->IsBlocking())
		{
			Combat->StopBlock();
		}
		if (IsValid(BB))
		{
			BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
		}
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UIFBTTask_CommanderShieldBlock::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	if (AAIController* const AIController = OwnerComp.GetAIOwner())
	{
		if (AIFDuskCommanderCharacter* const Commander = Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()))
		{
			if (UIFPlayerCombatComponent* const Combat = Commander->GetCommanderCombatComponent(); IsValid(Combat) && Combat->IsBlocking())
			{
				Combat->StopBlock();
			}
		}
	}

	if (UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent())
	{
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
	}

	return EBTNodeResult::Aborted;
}
