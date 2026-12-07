#include "Economy/IFResourceNode.h"

#include "AI/NavigationSystemBase.h"
#include "Components/StaticMeshComponent.h"
#include "Core/IFGameTypes.h"
#include "Economy/IFGatherNodeComponent.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"

AIFResourceNode::AIFResourceNode()
{
	PrimaryActorTick.bCanEverTick = false;

	NodeMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NodeMesh"));
	NodeMeshComponent->SetCollisionObjectType(ECC_WorldStatic);
	NodeMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	NodeMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	NodeMeshComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	NodeMeshComponent->SetCanEverAffectNavigation(true);
	NodeMeshComponent->bReceivesDecals = false;
	SetRootComponent(NodeMeshComponent);

	GatherNodeComponent = CreateDefaultSubobject<UIFGatherNodeComponent>(TEXT("GatherNode"));
	GatherNodeComponent->ConfigureDefaults(EIFResourceType::Wood, 10, 3, 4.f);
	GatherNodeComponent->SetDepletableConfig(true, 100);
}

void AIFResourceNode::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (IsValid(NodeMeshComponent) && IsValid(PlaceholderMesh))
	{
		NodeMeshComponent->SetStaticMesh(PlaceholderMesh);
	}
}

void AIFResourceNode::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(NodeMeshComponent) && IsValid(PlaceholderMesh) && NodeMeshComponent->GetStaticMesh() != PlaceholderMesh)
	{
		NodeMeshComponent->SetStaticMesh(PlaceholderMesh);
	}
}

void AIFResourceNode::PlayGatherHitVFX(const FVector& HitLocation)
{
	if (bHasDepleted || GatherHitVFX.IsNull())
	{
		return;
	}

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	UParticleSystem* ParticleAsset = GatherHitVFX.Get();
	if (!IsValid(ParticleAsset))
	{
		ParticleAsset = GatherHitVFX.LoadSynchronous();
	}
	if (!IsValid(ParticleAsset))
	{
		return;
	}

	const FVector NodeLoc = GetActorLocation();
	const FVector SpawnLoc = FMath::Lerp(NodeLoc, HitLocation, 0.35f) + FVector(0.f, 0.f, 65.f);
	UGameplayStatics::SpawnEmitterAtLocation(
		World,
		ParticleAsset,
		SpawnLoc,
		FRotator::ZeroRotator,
		FVector(GatherHitVFXScale),
		true,
		EPSCPoolMethod::AutoRelease,
		true);
}

void AIFResourceNode::HandleDepleted()
{
	if (bHasDepleted)
	{
		return;
	}
	bHasDepleted = true;

	UWorld* const World = GetWorld();
	if (IsValid(World) && IsValid(GatherNodeComponent))
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->HandleNodeDepleted(GatherNodeComponent);
			WorkerSubsystem->UnregisterGatherNode(GatherNodeComponent);
		}
	}

	if (IsValid(NodeMeshComponent))
	{
		NodeMeshComponent->SetVisibility(false, true);
		NodeMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		NodeMeshComponent->SetCanEverAffectNavigation(false);
		FNavigationSystem::UpdateComponentData(*NodeMeshComponent);
	}

	if (!FracturedGeometryCollection.IsNull())
	{
		UGeometryCollection* GCAsset = FracturedGeometryCollection.Get();
		if (!IsValid(GCAsset))
		{
			GCAsset = FracturedGeometryCollection.LoadSynchronous();
		}

		if (IsValid(GCAsset))
		{
			SpawnedFractureComponent = NewObject<UGeometryCollectionComponent>(this, TEXT("FracturedNodeGC"));
			if (IsValid(SpawnedFractureComponent))
			{
				SpawnedFractureComponent->SetRestCollection(GCAsset);
				SpawnedFractureComponent->SetCollisionProfileName(TEXT("PhysicsActor"));
				SpawnedFractureComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
				SpawnedFractureComponent->SetCollisionResponseToChannel(IFCollision::PawnTeamA, ECR_Ignore);
				SpawnedFractureComponent->SetCollisionResponseToChannel(IFCollision::PawnTeamB, ECR_Ignore);
				SpawnedFractureComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
				SpawnedFractureComponent->SetCanEverAffectNavigation(false);
				SpawnedFractureComponent->SetSimulatePhysics(true);
				SpawnedFractureComponent->SetEnableDamageFromCollision(true);
				SpawnedFractureComponent->RegisterComponent();
				SpawnedFractureComponent->SetWorldTransform(GetActorTransform());

				const FVector BreakOrigin = GetActorLocation() + FVector(0.f, 0.f, 80.f);
				SpawnedFractureComponent->ApplyExternalStrain(INDEX_NONE, BreakOrigin, 220.f, 1, 1.f, 500000.f);
				SpawnedFractureComponent->AddRadialImpulse(BreakOrigin, 260.f, FractureImpulseStrength, ERadialImpulseFalloff::RIF_Linear, true);
			}
		}
	}

	SetLifeSpan(FMath::Max(0.5f, DestructionLifeSpanSeconds));
}
