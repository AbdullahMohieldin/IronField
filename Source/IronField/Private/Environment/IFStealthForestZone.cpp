#include "Environment/IFStealthForestZone.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Core/IFGameTypes.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr float StealthEvalIntervalSeconds = 0.25f;
	constexpr float MaxStealthVerticalRevealDeltaCm = 450.f;
}

AIFStealthForestZone::AIFStealthForestZone()
{
	PrimaryActorTick.bCanEverTick = false;

	ForestZoneBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ForestZoneBox"));
	SetRootComponent(ForestZoneBox);
	ForestZoneBox->InitBoxExtent(FVector(900.f, 900.f, 260.f));
	ConfigureOverlapCollision();
}

void AIFStealthForestZone::ConfigureOverlapCollision()
{
	if (!IsValid(ForestZoneBox))
	{
		return;
	}

	// ECC_PhysicsBody (QueryOnly) ensures MOVE_NavWalking units overlap reliably without affecting combat or NavMesh.
	ForestZoneBox->SetCollisionObjectType(ECC_PhysicsBody);
	ForestZoneBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ForestZoneBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	ForestZoneBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	ForestZoneBox->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
	ForestZoneBox->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
	ForestZoneBox->SetCollisionResponseToChannel(IFCollision::PawnTeamC, ECR_Overlap);
	ForestZoneBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ForestZoneBox->SetGenerateOverlapEvents(true);
	ForestZoneBox->SetCanEverAffectNavigation(false);
}

void AIFStealthForestZone::BeginPlay()
{
	Super::BeginPlay();

	ConfigureOverlapCollision();
	if (!IsValid(ForestZoneBox))
	{
		return;
	}

	ForestZoneBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &AIFStealthForestZone::HandleZoneBeginOverlap);
	ForestZoneBox->OnComponentEndOverlap.AddUniqueDynamic(this, &AIFStealthForestZone::HandleZoneEndOverlap);

	TArray<AActor*> InitialOverlaps;
	ForestZoneBox->GetOverlappingActors(InitialOverlaps, AIFBaseCharacter::StaticClass());
	for (AActor* const OverlapActor : InitialOverlaps)
	{
		if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OverlapActor); IsValid(Char) && Char->IsAlive())
		{
			Occupants.Add(Char);
			Char->EnterStealthForestZone(this);
		}
	}

	if (!Occupants.IsEmpty())
	{
		EvaluateStealthState();
		StartEvalTimerIfNeeded();
	}
}

void AIFStealthForestZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopEvalTimer();

	if (IsValid(ForestZoneBox))
	{
		ForestZoneBox->OnComponentBeginOverlap.RemoveDynamic(this, &AIFStealthForestZone::HandleZoneBeginOverlap);
		ForestZoneBox->OnComponentEndOverlap.RemoveDynamic(this, &AIFStealthForestZone::HandleZoneEndOverlap);
	}

	for (const TWeakObjectPtr<AIFBaseCharacter>& CharPtr : Occupants)
	{
		if (AIFBaseCharacter* const Char = CharPtr.Get(); IsValid(Char))
		{
			Char->LeaveStealthForestZone(this);
		}
	}
	Occupants.Reset();

	Super::EndPlay(EndPlayReason);
}

void AIFStealthForestZone::StartEvalTimerIfNeeded()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(StealthEvalTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		StealthEvalTimerHandle,
		this,
		&AIFStealthForestZone::EvaluateStealthState,
		StealthEvalIntervalSeconds,
		true);
}

void AIFStealthForestZone::StopEvalTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StealthEvalTimerHandle);
	}
}

void AIFStealthForestZone::HandleZoneBeginOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32,
	bool,
	const FHitResult&)
{
	AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OtherActor);
	if (!IsValid(Char) || Char->IsDead())
	{
		return;
	}

	Occupants.Add(Char);
	Char->EnterStealthForestZone(this);
	EvaluateStealthState();
	StartEvalTimerIfNeeded();
}

void AIFStealthForestZone::HandleZoneEndOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32)
{
	if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OtherActor); IsValid(Char))
	{
		Occupants.Remove(Char);
		Char->LeaveStealthForestZone(this);
	}

	if (Occupants.IsEmpty())
	{
		StopEvalTimer();
	}
	else
	{
		EvaluateStealthState();
	}
}

void AIFStealthForestZone::EvaluateStealthState()
{
	TArray<AIFBaseCharacter*> LiveOccupants;
	LiveOccupants.Reserve(Occupants.Num());
	uint32 TeamsInGroveMask = 0u;

	for (auto It = Occupants.CreateIterator(); It; ++It)
	{
		AIFBaseCharacter* const Char = It->Get();
		if (!IsValid(Char) || Char->IsDead())
		{
			if (IsValid(Char))
			{
				Char->LeaveStealthForestZone(this);
			}
			It.RemoveCurrent();
			continue;
		}

		LiveOccupants.Add(Char);
		const uint8 TeamRaw = Char->GetGenericTeamId().GetId();
		if (TeamRaw < 32)
		{
			TeamsInGroveMask |= (1u << TeamRaw);
		}
	}

	if (LiveOccupants.IsEmpty())
	{
		StopEvalTimer();
		return;
	}

	const UWorld* const World = GetWorld();
	const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
		? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
		: nullptr;

	TArray<AIFBaseCharacter*> AllCharacters;
	if (IsValid(Registry))
	{
		Registry->GetAllCharacters(AllCharacters);
	}

	const float CloseRadiusSq = FMath::Square(FMath::Max(CloseRevealRadius, 50.f));

	for (AIFBaseCharacter* const Occupant : LiveOccupants)
	{
		const uint8 MyTeam = Occupant->GetGenericTeamId().GetId();
		const uint32 MyTeamBit = (MyTeam < 32) ? (1u << MyTeam) : 0u;

		// Any rival team inside the same grove immediately reveals this occupant to that rival team.
		uint32 RevealedToTeamsMask = TeamsInGroveMask & ~MyTeamBit;

		const FVector MyLoc = Occupant->GetActorLocation();
		for (const AIFBaseCharacter* const Other : AllCharacters)
		{
			if (!IsValid(Other) || Other == Occupant || !Other->IsAlive())
			{
				continue;
			}

			const uint8 OtherTeam = Other->GetGenericTeamId().GetId();
			if (OtherTeam == MyTeam || OtherTeam == IFTeamIds::Neutral || OtherTeam >= 32)
			{
				continue;
			}

			const uint32 OtherBit = (1u << OtherTeam);
			if ((RevealedToTeamsMask & OtherBit) != 0u)
			{
				continue;
			}

			const FVector OtherLoc = Other->GetActorLocation();
			if (FMath::Abs(OtherLoc.Z - MyLoc.Z) <= MaxStealthVerticalRevealDeltaCm
				&& FVector::DistSquared2D(MyLoc, OtherLoc) <= CloseRadiusSq)
			{
				RevealedToTeamsMask |= OtherBit;
			}
		}

		Occupant->SetStealthZoneProximityRevealMask(this, RevealedToTeamsMask);
	}
}
