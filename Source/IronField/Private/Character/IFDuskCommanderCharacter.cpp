#include "Character/IFDuskCommanderCharacter.h"

#include "AI/IFDuskCommanderAIController.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFGameMode.h"
#include "Core/IFLog.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "UI/IFVitalBarsWidget.h"

AIFDuskCommanderCharacter::AIFDuskCommanderCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UIFPlayerCombatComponent>(AIFBaseCharacter::CombatComponentName))
{
	PrimaryActorTick.bCanEverTick = false;

	AIControllerClass = AIFDuskCommanderAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	SetGenericTeamId(FGenericTeamId(IFTeamIds::Dusk));

	StaminaComponent = CreateDefaultSubobject<UIFStaminaComponent>(TEXT("Stamina"));
	StaminaComponent->ConfigureStaminaDefaults(100.f, 30.f, 1.75f);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	if (UCapsuleComponent* const Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(32.f, 92.f);
		Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Capsule->SetCanEverAffectNavigation(false);
		Capsule->bDynamicObstacle = false;
	}

	if (USkeletalMeshComponent* const MeshComp = GetMesh())
	{
		MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		MeshComp->SetCanEverAffectNavigation(false);
	}

	if (UCharacterMovementComponent* const Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = true;
		Movement->bUseControllerDesiredRotation = false;
		Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
		Movement->MaxWalkSpeed = WalkSpeed;
		Movement->MaxAcceleration = 1500.f;
		Movement->BrakingDecelerationWalking = 1500.f;
		Movement->bUseRVOAvoidance = false;
		Movement->SetWalkableFloorAngle(48.f);
	}

	OverheadWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("OverheadVitals"));
	OverheadWidgetComponent->SetupAttachment(GetRootComponent());
	OverheadWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	OverheadWidgetComponent->SetTickMode(ETickMode::Automatic);
	OverheadWidgetComponent->SetDrawSize(FVector2D(72.f, 8.f));
	OverheadWidgetComponent->SetRelativeLocation(FVector(0.f, 0.f, 130.f));
	OverheadWidgetComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);
}

UIFPlayerCombatComponent* AIFDuskCommanderCharacter::GetCommanderCombatComponent() const
{
	return Cast<UIFPlayerCombatComponent>(GetCombatComponent());
}

void AIFDuskCommanderCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (UIFCombatComponent* const Combat = GetCombatComponent())
	{
		Combat->OnCombatStateChanged.AddUniqueDynamic(this, &AIFDuskCommanderCharacter::HandleCombatStateChanged);
	}

	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.AddUniqueDynamic(this, &AIFDuskCommanderCharacter::HandleHealthChanged);
	}

	if (IsValid(OverheadWidgetComponent) && OverheadWidgetComponent->GetWidgetClass() != nullptr)
	{
		OverheadWidgetComponent->InitWidget();
		if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			// Keep Commander stamina hidden from overhead UI; only bind health.
			OverheadWidget->BindToVitalComponents(GetHealthComponent(), nullptr);
			OverheadWidget->SetHealthBarColor(CommanderHealthBarColor);
		}
	}

	UpdateOverheadWidgetVisibility();
	UpdateMovementSpeed();
}

void AIFDuskCommanderCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &AIFDuskCommanderCharacter::HandleHealthChanged);
	}

	if (UIFCombatComponent* const Combat = GetCombatComponent())
	{
		Combat->OnCombatStateChanged.RemoveDynamic(this, &AIFDuskCommanderCharacter::HandleCombatStateChanged);
	}

	Super::EndPlay(EndPlayReason);
}

void AIFDuskCommanderCharacter::HandleCombatStateChanged(EIFCombatState, EIFCombatState)
{
	UpdateMovementSpeed();
}

void AIFDuskCommanderCharacter::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFDuskCommanderCharacter::UpdateOverheadWidgetVisibility()
{
	if (!IsValid(OverheadWidgetComponent))
	{
		return;
	}

	if (!IsAlive())
	{
		if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
		{
			OverheadWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		OverheadWidgetComponent->SetVisibility(false);
		OverheadWidgetComponent->SetComponentTickEnabled(false);
		return;
	}

	const UIFHealthComponent* const Health = GetHealthComponent();
	const bool bShouldShow = IsValid(Health)
		&& (Health->GetCurrentHealth() < Health->GetMaxHealth() - KINDA_SMALL_NUMBER);

	OverheadWidgetComponent->SetVisibility(bShouldShow);
	if (UUserWidget* const OverheadWidget = OverheadWidgetComponent->GetUserWidgetObject())
	{
		OverheadWidget->SetVisibility(bShouldShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShouldShow)
		{
			if (UIFVitalBarsWidget* const VitalWidget = Cast<UIFVitalBarsWidget>(OverheadWidget))
			{
				VitalWidget->SyncFromBoundComponents();
			}
		}
	}
	if (!bShouldShow)
	{
		OverheadWidgetComponent->UpdateWidget();
	}
	OverheadWidgetComponent->SetComponentTickEnabled(bShouldShow);
}

void AIFDuskCommanderCharacter::UpdateMovementSpeed()
{
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	if (!IsValid(Movement) || IsDead())
	{
		return;
	}

	const UIFCombatComponent* const Combat = GetCombatComponent();
	const bool bIsBlocking = IsValid(Combat) && Combat->IsBlocking();
	const bool bIsAttacking = IsValid(Combat) && Combat->IsAttacking();

	if (bIsBlocking)
	{
		Movement->MaxWalkSpeed = BlockingWalkSpeed;
	}
	else if (bIsAttacking)
	{
		Movement->MaxWalkSpeed = AttackMoveSpeed;
	}
	else
	{
		Movement->MaxWalkSpeed = WalkSpeed;
	}

	// Natural forward locomotion while running; defer rotation to active combat tasks during swings, block, and LeapSlam.
	const bool bInActiveCombat = bIsBlocking || bIsAttacking;
	Movement->bOrientRotationToMovement = !bInActiveCombat;
	Movement->bUseControllerDesiredRotation = false;
}

void AIFDuskCommanderCharacter::OnDeathStarted()
{
	if (IsValid(StaminaComponent))
	{
		StaminaComponent->StopContinuousDrain();
	}

	if (IsValid(OverheadWidgetComponent))
	{
		OverheadWidgetComponent->SetVisibility(false);
	}

	if (AIFDuskCommanderAIController* const CommanderAI = Cast<AIFDuskCommanderAIController>(GetController()))
	{
		CommanderAI->HandleCommanderDied();
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Dusk Commander died — requesting symmetric Keep respawn."));

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameMode* const GM = World->GetAuthGameMode<AIFGameMode>())
		{
			GM->RequestHeroRespawn(this);
		}
	}
}

void AIFDuskCommanderCharacter::RespawnAtCastle(const FVector& SpawnLocation, const FRotator& SpawnRotation)
{
	SetActorLocationAndRotation(SpawnLocation, SpawnRotation, false, nullptr, ETeleportType::TeleportPhysics);

	if (AController* const Ctrl = GetController())
	{
		Ctrl->SetControlRotation(SpawnRotation);
	}

	// Revive health before RestoreAliveState because ApplyTeamCollisionResponses guards on !IsDead().
	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->Revive();
	}

	RestoreAliveState();

	if (IsValid(StaminaComponent))
	{
		StaminaComponent->ResetStamina();
	}

	if (UIFCombatComponent* const Combat = GetCombatComponent())
	{
		Combat->HandleOwnerRevived();
	}

	UpdateOverheadWidgetVisibility();
	UpdateMovementSpeed();

	if (AIFDuskCommanderAIController* const CommanderAI = Cast<AIFDuskCommanderAIController>(GetController()))
	{
		CommanderAI->HandleCommanderRespawned();
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Dusk Commander respawned at %s."), *SpawnLocation.ToCompactString());
}
