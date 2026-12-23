#include "Character/IFSiegeTower.h"

#include "AI/IFSiegeTowerAIController.h"
#include "AI/NavigationSystemBase.h"
#include "Castle/IFStructure.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Combat/IFProjectile.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "NavigationSystem.h"

namespace
{
	constexpr float TowerFrontArcCosHalfAngle = 0.5f; // 120-degree front blast shield cone
	constexpr float TowerFrontRangedMultiplier = 0.25f;
	constexpr float TowerFlankMeleeMultiplier = 1.35f;
	constexpr float TowerWheelTickThresholdSq = 25.f;
	const FName TagWalkableRamp(TEXT("WalkableRamp"));
}

AIFSiegeTower::AIFSiegeTower(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = AIFSiegeTowerAIController::StaticClass();

	SiegeRole = EIFUnitRole::SiegeTower;
	MaxHealth = 1200.f;
	OverheadBarHeightCm = 590.f;
	SelectionRingRadiusCm = 320.f;
	DefaultMoveSpeed = 165.f;
	TurnRateDegPerSec = 110.f;
	CombatRadiusCm = 230.f;

	if (IsValid(MovementComponent))
	{
		MovementComponent->Acceleration = 500.f;
		MovementComponent->Deceleration = 850.f;
		MovementComponent->NavAgentProps.AgentRadius = 150.f;
		MovementComponent->NavAgentProps.AgentHeight = 450.f;
	}

	if (IsValid(CrewComponent))
	{
		CrewComponent->MinCrewToOperate = 3;
		// 6 crew slots in 2 neat symmetric rows of 3 directly behind the rear push-bar (facing +X).
		CrewComponent->LocalCrewSlotOffsets = {
			FVector(-525.f, -120.f, 0.f),
			FVector(-525.f,    0.f, 0.f),
			FVector(-525.f,  120.f, 0.f),
			FVector(-605.f, -120.f, 0.f),
			FVector(-605.f,    0.f, 0.f),
			FVector(-605.f,  120.f, 0.f)
		};
	}

	if (IsValid(HullMesh))
	{
		HullMesh->CanCharacterStepUpOn = ECB_Yes;
		HullMesh->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Increase, 55.f));
	}

	// Bridge hinge sits at (270, 0, 450) cm on HullMesh, flush with WallSegment deck Z = 450 cm.
	BridgeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BridgeMesh"));
	BridgeMesh->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(BridgeMesh, FVector(270.f, 0.f, 450.f));
	BridgeMesh->SetRelativeRotation(FRotator(BridgeStowedPitchDeg, 0.f, 0.f));

	// Wheel mounts match BlenderExports/build_siege_tower.py (wheels flush at Z = 0).
	WheelFrontLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFrontLeft"));
	WheelFrontLeft->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelFrontLeft, FVector(155.f, -206.f, 55.f));

	WheelFrontRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFrontRight"));
	WheelFrontRight->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelFrontRight, FVector(155.f, 206.f, 55.f));

	WheelRearLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRearLeft"));
	WheelRearLeft->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelRearLeft, FVector(-165.f, -206.f, 55.f));

	WheelRearRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRearRight"));
	WheelRearRight->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelRearRight, FVector(-165.f, 206.f, 55.f));
}

void AIFSiegeTower::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(HullMesh))
	{
		HullMesh->CanCharacterStepUpOn = ECB_Yes;
		HullMesh->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Increase, 55.f));
	}
	if (IsValid(BridgeMesh) && !bIsDocked)
	{
		BridgeMesh->SetRelativeRotation(FRotator(BridgeStowedPitchDeg, 0.f, 0.f));
	}
}

void AIFSiegeTower::OnEngineDestroyed()
{
	bBridgeLowering = false;

	if (AIFSiegeTowerAIController* const TowerAI = Cast<AIFSiegeTowerAIController>(GetController()))
	{
		TowerAI->HandleTowerDied();
	}

	if (bIsDocked)
	{
		if (AIFStructure* const Wall = DockedWall.Get(); IsValid(Wall))
		{
			Wall->SetSiegeTowerAssaultDocked(false);
		}
		bIsDocked = false;
		DockedWall.Reset();
		SetRampWalkableCollisionEnabled(false);
	}
	else
	{
		if (IsValid(BridgeMesh))
		{
			BridgeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			BridgeMesh->SetCanEverAffectNavigation(false);
		}
		RefreshLocalNavigation();
	}
}

void AIFSiegeTower::NotifyMovementActive()
{
	if (!bIsDocked)
	{
		Super::NotifyMovementActive();
	}
}

bool AIFSiegeTower::DockToWall(AIFStructure* TargetWall)
{
	if (!IsAlive() || bIsDocked || !IsValid(TargetWall) || !TargetWall->IsStructureAlive())
	{
		return false;
	}

	bIsDocked = true;
	DockedWall = TargetWall;

	// Release pushing crew so they can immediately storm up the assault ramp onto the wall deck.
	if (IsValid(CrewComponent))
	{
		CrewComponent->ReleaseAllCrew();
	}

	// Lock tower chassis in place.
	if (IsValid(MovementComponent))
	{
		MovementComponent->StopMovementImmediately();
		MovementComponent->MaxSpeed = 0.f;
		MovementComponent->SetComponentTickEnabled(false);
	}

	// Lower the front bridge flush to Z = 450 cm; defer walkable NavMesh activation until Pitch = 0.
	bBridgeLowering = true;
	BridgeDeployElapsedSeconds = 0.f;
	if (IsValid(BridgeMesh))
	{
		BridgeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BridgeMesh->SetCanEverAffectNavigation(false);
	}
	SetActorTickEnabled(true);
	return true;
}

void AIFSiegeTower::SetRampWalkableCollisionEnabled(bool bEnableWalkable)
{
	auto ConfigureWalkablePart = [bEnableWalkable](UStaticMeshComponent* Comp)
	{
		if (!IsValid(Comp))
		{
			return;
		}
		if (bEnableWalkable)
		{
			Comp->ComponentTags.AddUnique(TagWalkableRamp);
			Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Comp->SetCollisionObjectType(ECC_WorldStatic);
			Comp->SetCollisionResponseToAllChannels(ECR_Block);
			Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			Comp->CanCharacterStepUpOn = ECB_Yes;
			Comp->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Increase, 55.f));
			Comp->SetCanEverAffectNavigation(true);
		}
		else
		{
			Comp->ComponentTags.Remove(TagWalkableRamp);
			Comp->SetCanEverAffectNavigation(false);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->CanCharacterStepUpOn = ECB_No;
		}
	};

	ConfigureWalkablePart(HullMesh);
	ConfigureWalkablePart(BridgeMesh);
	if (AIFStructure* const Wall = DockedWall.Get(); IsValid(Wall))
	{
		Wall->SetSiegeTowerAssaultDocked(bEnableWalkable);
	}
	RefreshLocalNavigation();
}

void AIFSiegeTower::RefreshLocalNavigation()
{
	if (IsValid(HullMesh))
	{
		FNavigationSystem::UpdateComponentData(*HullMesh);
	}
	if (IsValid(BridgeMesh))
	{
		FNavigationSystem::UpdateComponentData(*BridgeMesh);
	}
	FNavigationSystem::UpdateActorAndComponentData(*this);

	if (UWorld* const World = GetWorld())
	{
		if (UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			const FBox DirtyBounds = GetComponentsBoundingBox(true).ExpandBy(300.f);
			NavSys->AddDirtyArea(DirtyBounds, ENavigationDirtyFlag::All);
		}
	}
}

void AIFSiegeTower::Tick(float DeltaSeconds)
{
	if (!IsAlive())
	{
		SetActorTickEnabled(false);
		return;
	}

	if (!bIsDocked)
	{
		UpdateWheelRotation(DeltaSeconds);
		Super::Tick(DeltaSeconds);
		return;
	}

	if (bBridgeLowering)
	{
		UpdateBridgeDeployment(DeltaSeconds);
	}

	RefreshTickState();
}

void AIFSiegeTower::UpdateWheelRotation(float DeltaSeconds)
{
	const FVector Velocity2D(GetVelocity().X, GetVelocity().Y, 0.f);
	if (Velocity2D.SizeSquared() <= TowerWheelTickThresholdSq || WheelRadiusCm <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const float ForwardSpeed = FVector::DotProduct(Velocity2D, GetActorForwardVector().GetSafeNormal2D());
	const float DeltaRadians = (ForwardSpeed * DeltaSeconds) / WheelRadiusCm;
	WheelPitchDegrees = FMath::Fmod(WheelPitchDegrees - FMath::RadiansToDegrees(DeltaRadians), 360.f);

	const FRotator WheelRot(WheelPitchDegrees, 0.f, 0.f);
	if (IsValid(WheelFrontLeft))  WheelFrontLeft->SetRelativeRotation(WheelRot);
	if (IsValid(WheelFrontRight)) WheelFrontRight->SetRelativeRotation(WheelRot);
	if (IsValid(WheelRearLeft))   WheelRearLeft->SetRelativeRotation(WheelRot);
	if (IsValid(WheelRearRight))  WheelRearRight->SetRelativeRotation(WheelRot);
}

void AIFSiegeTower::UpdateBridgeDeployment(float DeltaSeconds)
{
	const float Duration = FMath::Max(0.1f, BridgeLowerDurationSeconds);
	BridgeDeployElapsedSeconds += DeltaSeconds;
	const float Alpha = FMath::Clamp(BridgeDeployElapsedSeconds / Duration, 0.f, 1.f);
	const float PitchDeg = FMath::Lerp(BridgeStowedPitchDeg, 0.f, FMath::InterpEaseInOut(0.f, 1.f, Alpha, 2.f));

	if (IsValid(BridgeMesh))
	{
		BridgeMesh->SetRelativeRotation(FRotator(PitchDeg, 0.f, 0.f));
	}

	if (Alpha >= 1.f)
	{
		bBridgeLowering = false;
		if (IsValid(BridgeMesh))
		{
			BridgeMesh->SetRelativeRotation(FRotator::ZeroRotator);
		}
		// Activate walkable ramp/bridge collision & rebuild Dynamic Recast NavMesh once the bridge settles flush at Z = 450 cm.
		SetRampWalkableCollisionEnabled(true);
	}
}

float AIFSiegeTower::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	if (DamageAmount <= 0.f || !IsAlive())
	{
		return 0.f;
	}

	const AActor* AttackerActor = IsValid(DamageCauser) ? DamageCauser : nullptr;
	if (!IsValid(AttackerActor) && IsValid(EventInstigator))
	{
		AttackerActor = EventInstigator->GetPawn();
	}

	float DotToAttacker = -1.f;
	if (IsValid(AttackerActor))
	{
		const FVector ToAttacker = (AttackerActor->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!ToAttacker.IsNearlyZero())
		{
			DotToAttacker = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), ToAttacker);
		}
	}

	const bool bFromFrontCone = (DotToAttacker >= TowerFrontArcCosHalfAngle);
	const bool bIsProjectile = (Cast<AIFProjectile>(DamageCauser) != nullptr);

	if (bIsProjectile && bFromFrontCone)
	{
		DamageAmount *= TowerFrontRangedMultiplier;
	}
	else if (!bIsProjectile && !bFromFrontCone)
	{
		DamageAmount *= TowerFlankMeleeMultiplier;
	}

	return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
}
