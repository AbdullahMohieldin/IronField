#include "Economy/IFWorker.h"

#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Stats/IFHealthComponent.h"

AIFWorker::AIFWorker(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.DoNotCreateDefaultSubobject(AIFBaseCharacter::CombatComponentName))
{
	PrimaryActorTick.bCanEverTick = false;

	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAIController::StaticClass();

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = WorkerMoveSpeed;
		Movement->bOrientRotationToMovement = true;
		Movement->bUseControllerDesiredRotation = false;
		Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
	}

	PlaceholderMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderMesh"));
	PlaceholderMeshComponent->SetupAttachment(GetCapsuleComponent());
	PlaceholderMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaceholderMeshComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	PlaceholderMeshComponent->SetCanEverAffectNavigation(false);
	PlaceholderMeshComponent->SetRelativeLocation(FVector(0.f, 0.f, -45.f));
	PlaceholderMeshComponent->SetRelativeScale3D(FVector(0.55f, 0.55f, 1.1f));

	SelectionRingComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SelectionRing"));
	SelectionRingComponent->SetupAttachment(GetCapsuleComponent());
	SelectionRingComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SelectionRingComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	SelectionRingComponent->SetGenerateOverlapEvents(false);
	SelectionRingComponent->SetCanEverAffectNavigation(false);
	SelectionRingComponent->SetCastShadow(false);
	SelectionRingComponent->bReceivesDecals = false;
	SelectionRingComponent->SetVisibility(false);
}

void AIFWorker::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh))
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
		const bool bHasSkeletalMesh = IsValid(GetMesh()) && IsValid(GetMesh()->GetSkeletalMeshAsset());
		PlaceholderMeshComponent->SetVisibility(!bHasSkeletalMesh);
	}
}

void AIFWorker::BeginPlay()
{
	Super::BeginPlay();

	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->InitializeHealth(WorkerMaxHealth);
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = WorkerMoveSpeed;
	}

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh))
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
		const bool bHasSkeletalMesh = IsValid(GetMesh()) && IsValid(GetMesh()->GetSkeletalMeshAsset());
		PlaceholderMeshComponent->SetVisibility(!bHasSkeletalMesh);
	}

	if (IsValid(SelectionRingComponent) && IsValid(GetCapsuleComponent()))
	{
		const float HalfHeight = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
		SelectionRingComponent->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeight + SelectionRingGroundClearance));
		SelectionRingComponent->SetRelativeScale3D(FVector(0.85f, 0.85f, 0.04f));
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->RegisterWorker(this);
		}
	}
}

void AIFWorker::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->UnregisterWorker(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AIFWorker::OnDeathStarted()
{
	Super::OnDeathStarted();

	SetTacticalSelected(false, false);

	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->HandleWorkerDied(this);
		}
	}

	if (AController* const CurrentController = GetController())
	{
		CurrentController->StopMovement();
	}

	if (CorpseLifeSpan > 0.f)
	{
		SetLifeSpan(CorpseLifeSpan);
	}
}

void AIFWorker::SetTacticalSelected(bool bSelected, bool bShowRingNow)
{
	if (!IsAlive())
	{
		bSelected = false;
		bShowRingNow = false;
	}

	bIsTacticalSelected = bSelected;
	bSelectionRingDisplayEnabled = bSelected && bShowRingNow;
	RefreshSelectionRingVisual();
}

void AIFWorker::SetSelectionRingDisplayVisible(bool bVisible)
{
	bSelectionRingDisplayEnabled = bIsTacticalSelected && bVisible && IsAlive();
	RefreshSelectionRingVisual();
}

void AIFWorker::PlayGatherSwingMontage()
{
	if (!IsAlive() || !IsValid(GatherMontage))
	{
		return;
	}

	if (USkeletalMeshComponent* const SkelMesh = GetMesh(); IsValid(SkelMesh))
	{
		if (UAnimInstance* const AnimInst = SkelMesh->GetAnimInstance(); IsValid(AnimInst) && !AnimInst->Montage_IsPlaying(GatherMontage))
		{
			AnimInst->Montage_Play(GatherMontage, 1.f);
		}
	}
}

void AIFWorker::RefreshSelectionRingVisual()
{
	if (!IsValid(SelectionRingComponent))
	{
		return;
	}

	const bool bShouldShow = bIsTacticalSelected && bSelectionRingDisplayEnabled && IsAlive();
	if (!bShouldShow)
	{
		SelectionRingComponent->SetVisibility(false);
		return;
	}

	if (IsValid(SelectionRingMesh))
	{
		SelectionRingComponent->SetStaticMesh(SelectionRingMesh);
	}
	if (IsValid(SelectionRingMaterial))
	{
		SelectionRingComponent->SetMaterial(0, SelectionRingMaterial);
	}
	SelectionRingComponent->SetVisibility(true);
}
