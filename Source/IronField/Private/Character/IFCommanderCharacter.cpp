#include "Character/IFCommanderCharacter.h"

#include "AI/IFCommanderAIController.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameMode.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "UI/IFVitalBarsWidget.h"

AIFCommanderCharacter::AIFCommanderCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UIFPlayerCombatComponent>(AIFBaseCharacter::CombatComponentName))
{
	PrimaryActorTick.bCanEverTick = false;

	AIControllerClass = AIFCommanderAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	SetGenericTeamId(FGenericTeamId(IFTeamIds::TeamB));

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
	// DrawSize and overhead height are authored per Blueprint (BP_Commander* OverheadVitals).
	OverheadWidgetComponent->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	OverheadWidgetComponent->SetGenerateOverlapEvents(false);
	OverheadWidgetComponent->SetCastShadow(false);
	OverheadWidgetComponent->SetCanEverAffectNavigation(false);
}

UIFPlayerCombatComponent* AIFCommanderCharacter::GetCommanderCombatComponent() const
{
	return Cast<UIFPlayerCombatComponent>(GetCombatComponent());
}

void AIFCommanderCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (UIFCombatComponent* const Combat = GetCombatComponent())
	{
		Combat->OnCombatStateChanged.AddUniqueDynamic(this, &AIFCommanderCharacter::HandleCombatStateChanged);
	}

	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.AddUniqueDynamic(this, &AIFCommanderCharacter::HandleHealthChanged);
	}

	if (IsValid(OverheadWidgetComponent) && OverheadWidgetComponent->GetWidgetClass() != nullptr)
	{
		OverheadWidgetComponent->InitWidget();
		if (UIFVitalBarsWidget* const OverheadWidget = Cast<UIFVitalBarsWidget>(OverheadWidgetComponent->GetUserWidgetObject()))
		{
			// Keep Commander stamina hidden from overhead UI; only bind health.
			OverheadWidget->BindToVitalComponents(GetHealthComponent(), nullptr);
			FLinearColor BarColor = CommanderHealthBarColor;
			if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(GetWorld()))
			{
				BarColor = Registry->GetFactionConfig(GetGenericTeamId()).HealthBarColor;
			}
			OverheadWidget->SetHealthBarColor(BarColor);
		}
	}

	UpdateOverheadWidgetVisibility();
	UpdateMovementSpeed();
}

void AIFCommanderCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UIFHealthComponent* const Health = GetHealthComponent())
	{
		Health->OnHealthChanged.RemoveDynamic(this, &AIFCommanderCharacter::HandleHealthChanged);
	}

	if (UIFCombatComponent* const Combat = GetCombatComponent())
	{
		Combat->OnCombatStateChanged.RemoveDynamic(this, &AIFCommanderCharacter::HandleCombatStateChanged);
	}

	Super::EndPlay(EndPlayReason);
}

void AIFCommanderCharacter::HandleCombatStateChanged(EIFCombatState, EIFCombatState)
{
	UpdateMovementSpeed();
}

void AIFCommanderCharacter::HandleHealthChanged(float)
{
	UpdateOverheadWidgetVisibility();
}

void AIFCommanderCharacter::UpdateOverheadWidgetVisibility()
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

void AIFCommanderCharacter::UpdateMovementSpeed()
{
	UCharacterMovementComponent* const Movement = GetCharacterMovement();
	if (!IsValid(Movement) || IsDead())
	{
		return;
	}

	const UIFCombatComponent* const Combat = GetCombatComponent();
	const bool bIsBlocking = IsValid(Combat) && Combat->IsBlocking();
	const bool bIsAttacking = IsValid(Combat) && Combat->IsAttacking();

	const float SpeedMult = GetTeamMoveSpeedMultiplier() * GetSlowTerrainSpeedMultiplier();
	if (bIsBlocking)
	{
		Movement->MaxWalkSpeed = BlockingWalkSpeed * SpeedMult;
	}
	else if (bIsAttacking)
	{
		Movement->MaxWalkSpeed = AttackMoveSpeed * SpeedMult;
	}
	else
	{
		Movement->MaxWalkSpeed = WalkSpeed * SpeedMult;
	}

	// Natural forward locomotion while running; defer rotation to active combat tasks during swings, block, and LeapSlam.
	const bool bInActiveCombat = bIsBlocking || bIsAttacking;
	Movement->bOrientRotationToMovement = !bInActiveCombat;
	Movement->bUseControllerDesiredRotation = false;
}

void AIFCommanderCharacter::HandleTeamStarvationStateChanged(bool)
{
	UpdateMovementSpeed();
}

void AIFCommanderCharacter::OnDeathStarted()
{
	if (IsValid(StaminaComponent))
	{
		StaminaComponent->StopContinuousDrain();
	}

	if (IsValid(OverheadWidgetComponent))
	{
		OverheadWidgetComponent->SetVisibility(false);
	}

	if (AIFCommanderAIController* const CommanderAI = Cast<AIFCommanderAIController>(GetController()))
	{
		CommanderAI->HandleCommanderDied();
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Commander died — requesting symmetric Keep respawn."));

	if (const UWorld* const World = GetWorld())
	{
		if (AIFGameMode* const GM = World->GetAuthGameMode<AIFGameMode>())
		{
			GM->RequestHeroRespawn(this);
		}
	}
}

void AIFCommanderCharacter::OnDamagedByActor(AActor* InstigatorActor)
{
	if (AIFCommanderAIController* const CommanderAI = Cast<AIFCommanderAIController>(GetController()))
	{
		CommanderAI->NotifyFriendlyUnitUnderRangedFire(this, InstigatorActor);
	}
}

void AIFCommanderCharacter::RespawnAtCastle(const FVector& SpawnLocation, const FRotator& SpawnRotation)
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
	PlayRespawnPresentation();

	OnCommanderRespawned.Broadcast(this);

	UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Commander respawned at %s."), *SpawnLocation.ToCompactString());
}
