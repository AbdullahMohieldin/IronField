#include "AI/Commander/IFBTTask_CommanderMeleeAttack.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Engine/World.h"

namespace
{
	void FaceLocation2D(AActor& Actor, const FVector& TargetLocation)
	{
		const FVector ToTarget = (TargetLocation - Actor.GetActorLocation()).GetSafeNormal2D();
		if (!ToTarget.IsNearlyZero())
		{
			const FRotator Current = Actor.GetActorRotation();
			Actor.SetActorRotation(FRotator(Current.Pitch, ToTarget.Rotation().Yaw, Current.Roll));
		}
	}
}

UIFBTTask_CommanderMeleeAttack::UIFBTTask_CommanderMeleeAttack()
{
	NodeName = TEXT("Commander Melee Attack");
	bNotifyTick = true;

	TargetKey.AddObjectFilter(this, GET_MEMBER_NAME_CHECKED(UIFBTTask_CommanderMeleeAttack, TargetKey), AActor::StaticClass());
	TargetKey.SelectedKeyName = IFCommanderBBKeys::CombatTarget;
}

EBTNodeResult::Type UIFBTTask_CommanderMeleeAttack::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	AAIController* const AIController = OwnerComp.GetAIOwner();
	const UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AIFBaseCharacter* const Target = IsValid(BB) ? Cast<AIFBaseCharacter>(BB->GetValueAsObject(TargetKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(AIController) || !IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(Target) || Target->IsDead() || !IsValid(World))
	{
		return EBTNodeResult::Failed;
	}

	if (FVector::Dist2D(Commander->GetActorLocation(), Target->GetActorLocation()) > MaxMeleeRangeCm)
	{
		return EBTNodeResult::Failed;
	}

	AIController->StopMovement();
	FaceLocation2D(*Commander, Target->GetActorLocation());
	Combat->RequestAttack();

	if (FIFCommanderMeleeTaskMemory* const Mem = reinterpret_cast<FIFCommanderMeleeTaskMemory*>(NodeMemory))
	{
		Mem->NextComboInputTime = World->GetTimeSeconds() + ComboInputIntervalSeconds;
		Mem->bStartedAttack = Combat->IsAttacking();
	}

	return EBTNodeResult::InProgress;
}

void UIFBTTask_CommanderMeleeAttack::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickTask(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* const AIController = OwnerComp.GetAIOwner();
	const UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UIFPlayerCombatComponent* const Combat = IsValid(Commander) ? Commander->GetCommanderCombatComponent() : nullptr;
	const AIFBaseCharacter* const Target = IsValid(BB) ? Cast<AIFBaseCharacter>(BB->GetValueAsObject(TargetKey.SelectedKeyName)) : nullptr;
	const UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(Commander) || Commander->IsDead() || !IsValid(Combat) || !IsValid(Target) || Target->IsDead() || !IsValid(World))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const float Dist2D = FVector::Dist2D(Commander->GetActorLocation(), Target->GetActorLocation());
	if (Dist2D > MaxMeleeRangeCm)
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	FaceLocation2D(*Commander, Target->GetActorLocation());

	FIFCommanderMeleeTaskMemory* const Mem = reinterpret_cast<FIFCommanderMeleeTaskMemory*>(NodeMemory);
	if (!Mem)
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	if (Combat->IsAttacking())
	{
		Mem->bStartedAttack = true;
	}

	const float Now = World->GetTimeSeconds();
	if (Now >= Mem->NextComboInputTime)
	{
		Combat->RequestAttack();
		Mem->NextComboInputTime = Now + ComboInputIntervalSeconds;
	}
}
