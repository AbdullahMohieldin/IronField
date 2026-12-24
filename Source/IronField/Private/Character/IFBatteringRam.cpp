#include "Character/IFBatteringRam.h"

#include "AI/IFSiegeEngineAIController.h"
#include "Castle/IFStructure.h"
#include "Character/IFSiegeCrewComponent.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFProjectile.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/Controller.h"
#include "GameFramework/FloatingPawnMovement.h"

namespace
{
	constexpr float FrontArcCosHalfAngle = 0.5f; // cos(60 deg) => 120-degree front cone
	constexpr float FrontRangedMultiplier = 0.25f;
	constexpr float FlankMeleeMultiplier = 1.5f;
	constexpr float HeavyMeleeBonusMultiplier = 1.25f;
	constexpr float RamWheelTickThresholdSq = 25.f;
}

AIFBatteringRam::AIFBatteringRam(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AIControllerClass = AIFSiegeEngineAIController::StaticClass();

	SiegeRole = EIFUnitRole::BatteringRam;
	MaxHealth = 900.f;
	OverheadBarHeightCm = 360.f;
	SelectionRingRadiusCm = 270.f;
	DefaultMoveSpeed = 200.f;
	TurnRateDegPerSec = 150.f;
	CombatRadiusCm = 175.f;

	if (IsValid(MovementComponent))
	{
		MovementComponent->Acceleration = 650.f;
		MovementComponent->Deceleration = 900.f;
		MovementComponent->NavAgentProps.AgentRadius = 120.f;
		MovementComponent->NavAgentProps.AgentHeight = 240.f;
	}

	if (IsValid(CrewComponent))
	{
		CrewComponent->MinCrewToOperate = 2;
		// 4 crew slots in 1 neat straight symmetric row directly behind the rear push-bar (facing +X).
		CrewComponent->LocalCrewSlotOffsets = {
			FVector(-265.f, -120.f, 0.f),
			FVector(-265.f,  -40.f, 0.f),
			FVector(-265.f,   40.f, 0.f),
			FVector(-265.f,  120.f, 0.f)
		};
	}

	RamBeamMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RamBeamMesh"));
	RamBeamMesh->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(RamBeamMesh, BeamRestRelativeLocation);

	// Wheel mount offsets match BlenderExports/build_battering_ram.py v2 (wheels flush at Z = 0).
	WheelFrontLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFrontLeft"));
	WheelFrontLeft->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelFrontLeft, FVector(124.f, -134.f, 55.f));

	WheelFrontRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelFrontRight"));
	WheelFrontRight->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelFrontRight, FVector(124.f, 134.f, 55.f));

	WheelRearLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRearLeft"));
	WheelRearLeft->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelRearLeft, FVector(-128.f, -134.f, 55.f));

	WheelRearRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WheelRearRight"));
	WheelRearRight->SetupAttachment(HullMesh);
	SetupStaticVisualComponent(WheelRearRight, FVector(-128.f, 134.f, 55.f));
}

void AIFBatteringRam::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(RamBeamMesh))
	{
		BeamRestRelativeLocation = RamBeamMesh->GetRelativeLocation();
	}
}

void AIFBatteringRam::OnEngineDestroyed()
{
	bStrikeActive = false;
	PendingStrikeTarget.Reset();

	if (AIFSiegeEngineAIController* const SiegeAI = Cast<AIFSiegeEngineAIController>(GetController()))
	{
		SiegeAI->HandleEngineDied();
	}
}

bool AIFBatteringRam::StartRamStrike(AIFStructure* TargetStructure)
{
	if (!IsAlive() || bStrikeActive || !IsValid(TargetStructure) || !TargetStructure->IsStructureAlive())
	{
		return false;
	}

	PendingStrikeTarget = TargetStructure;
	StrikeElapsedSeconds = 0.f;
	bStrikeActive = true;
	bStrikeDamageApplied = false;
	SetActorTickEnabled(true);
	return true;
}

void AIFBatteringRam::Tick(float DeltaSeconds)
{
	if (!IsAlive())
	{
		SetActorTickEnabled(false);
		return;
	}

	UpdateWheelRotation(DeltaSeconds);
	if (bStrikeActive)
	{
		UpdateStrikeAnimation(DeltaSeconds);
	}

	Super::Tick(DeltaSeconds);
}

void AIFBatteringRam::UpdateWheelRotation(float DeltaSeconds)
{
	const FVector Velocity2D(GetVelocity().X, GetVelocity().Y, 0.f);
	if (Velocity2D.SizeSquared() <= RamWheelTickThresholdSq || WheelRadiusCm <= KINDA_SMALL_NUMBER)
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

void AIFBatteringRam::UpdateStrikeAnimation(float DeltaSeconds)
{
	const float Duration = FMath::Max(0.2f, StrikeDurationSeconds);
	StrikeElapsedSeconds += DeltaSeconds;
	const float Alpha = FMath::Clamp(StrikeElapsedSeconds / Duration, 0.f, 1.f);

	float OffsetX = 0.f;
	if (Alpha < 0.45f)
	{
		const float PullT = Alpha / 0.45f;
		OffsetX = -BeamPullbackDistanceCm * FMath::InterpEaseOut(0.f, 1.f, PullT, 2.f);
	}
	else if (Alpha < 0.65f)
	{
		const float SlamT = (Alpha - 0.45f) / 0.20f;
		OffsetX = FMath::Lerp(-BeamPullbackDistanceCm, BeamThrustDistanceCm, SlamT);
		if (!bStrikeDamageApplied && SlamT >= 0.75f)
		{
			bStrikeDamageApplied = true;
			ApplyStrikeDamage();
		}
	}
	else
	{
		if (!bStrikeDamageApplied)
		{
			bStrikeDamageApplied = true;
			ApplyStrikeDamage();
		}
		const float RecoilT = (Alpha - 0.65f) / 0.35f;
		OffsetX = BeamThrustDistanceCm * (1.f - FMath::InterpEaseInOut(0.f, 1.f, RecoilT, 2.f));
	}

	if (IsValid(RamBeamMesh))
	{
		RamBeamMesh->SetRelativeLocation(BeamRestRelativeLocation + FVector(OffsetX, 0.f, 0.f));
	}

	if (Alpha >= 1.f)
	{
		bStrikeActive = false;
		PendingStrikeTarget.Reset();
		if (IsValid(RamBeamMesh))
		{
			RamBeamMesh->SetRelativeLocation(BeamRestRelativeLocation);
		}
	}
}

void AIFBatteringRam::ApplyStrikeDamage()
{
	AIFStructure* const Target = PendingStrikeTarget.Get();
	if (!IsValid(Target) || !Target->IsStructureAlive())
	{
		return;
	}

	const float Multiplier = (Target->GetStructureType() == EIFStructureType::Gate)
		? GateDamageMultiplier
		: StructureDamageMultiplier;
	const float FinalDamage = FMath::Max(1.f, BaseRamDamage * Multiplier);
	Target->TakeDamage(FinalDamage, FDamageEvent(), GetController(), this);
}

float AIFBatteringRam::TakeDamage(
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

	const bool bFromFrontCone = (DotToAttacker >= FrontArcCosHalfAngle);
	const bool bIsProjectile = (Cast<AIFProjectile>(DamageCauser) != nullptr);

	if (bIsProjectile)
	{
		if (bFromFrontCone)
		{
			DamageAmount *= FrontRangedMultiplier;
		}
	}
	else if (!bFromFrontCone)
	{
		DamageAmount *= FlankMeleeMultiplier;
		const AIFUnitCharacter* const AttackerUnit = IsValid(EventInstigator)
			? Cast<AIFUnitCharacter>(EventInstigator->GetPawn())
			: Cast<AIFUnitCharacter>(DamageCauser);
		if (IsValid(AttackerUnit) && AttackerUnit->GetUnitRole() == EIFUnitRole::HeavyMelee)
		{
			DamageAmount *= HeavyMeleeBonusMultiplier;
		}
	}

	return Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
}
