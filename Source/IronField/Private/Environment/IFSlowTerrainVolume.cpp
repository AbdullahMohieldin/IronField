#include "Environment/IFSlowTerrainVolume.h"

#include "Character/IFBaseCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/BoxComponent.h"
#include "Core/IFGameTypes.h"

AIFSlowTerrainVolume::AIFSlowTerrainVolume()
{
	PrimaryActorTick.bCanEverTick = false;

	SlowVolumeBox = CreateDefaultSubobject<UBoxComponent>(TEXT("SlowVolumeBox"));
	SetRootComponent(SlowVolumeBox);
	SlowVolumeBox->InitBoxExtent(FVector(500.f, 500.f, 200.f));
	ConfigureOverlapCollision();
}

void AIFSlowTerrainVolume::ConfigureOverlapCollision()
{
	if (!IsValid(SlowVolumeBox))
	{
		return;
	}

	// ECC_PhysicsBody (QueryOnly) ensures MOVE_NavWalking AI units generate reliable Begin/EndOverlap events.
	SlowVolumeBox->SetCollisionObjectType(ECC_PhysicsBody);
	SlowVolumeBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	SlowVolumeBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	SlowVolumeBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	SlowVolumeBox->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Overlap);
	SlowVolumeBox->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Overlap);
	SlowVolumeBox->SetCollisionResponseToChannel(IFCollision::PawnTeamC, ECR_Overlap);
	SlowVolumeBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	SlowVolumeBox->SetGenerateOverlapEvents(true);
	SlowVolumeBox->SetCanEverAffectNavigation(false);
}

void AIFSlowTerrainVolume::BeginPlay()
{
	Super::BeginPlay();

	ConfigureOverlapCollision();
	if (!IsValid(SlowVolumeBox))
	{
		return;
	}

	SlowVolumeBox->OnComponentBeginOverlap.AddUniqueDynamic(this, &AIFSlowTerrainVolume::HandleVolumeBeginOverlap);
	SlowVolumeBox->OnComponentEndOverlap.AddUniqueDynamic(this, &AIFSlowTerrainVolume::HandleVolumeEndOverlap);

	TArray<AActor*> InitialOverlaps;
	SlowVolumeBox->GetOverlappingActors(InitialOverlaps, AIFBaseCharacter::StaticClass());
	for (AActor* const OverlapActor : InitialOverlaps)
	{
		if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OverlapActor); IsValid(Char) && Char->IsAlive())
		{
			TrackedCharacters.Add(Char);
			Char->EnterSlowTerrainVolume(this, SpeedMultiplier);
		}
	}
}

void AIFSlowTerrainVolume::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(SlowVolumeBox))
	{
		SlowVolumeBox->OnComponentBeginOverlap.RemoveDynamic(this, &AIFSlowTerrainVolume::HandleVolumeBeginOverlap);
		SlowVolumeBox->OnComponentEndOverlap.RemoveDynamic(this, &AIFSlowTerrainVolume::HandleVolumeEndOverlap);
	}

	for (const TWeakObjectPtr<AIFBaseCharacter>& CharPtr : TrackedCharacters)
	{
		if (AIFBaseCharacter* const Char = CharPtr.Get(); IsValid(Char))
		{
			Char->LeaveSlowTerrainVolume(this);
		}
	}
	TrackedCharacters.Reset();

	Super::EndPlay(EndPlayReason);
}

void AIFSlowTerrainVolume::HandleVolumeBeginOverlap(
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

	TrackedCharacters.Add(Char);
	Char->EnterSlowTerrainVolume(this, SpeedMultiplier);
}

void AIFSlowTerrainVolume::HandleVolumeEndOverlap(
	UPrimitiveComponent*,
	AActor* OtherActor,
	UPrimitiveComponent*,
	int32)
{
	if (AIFBaseCharacter* const Char = Cast<AIFBaseCharacter>(OtherActor); IsValid(Char))
	{
		TrackedCharacters.Remove(Char);
		Char->LeaveSlowTerrainVolume(this);
	}
}
