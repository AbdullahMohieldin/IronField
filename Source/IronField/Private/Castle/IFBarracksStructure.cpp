#include "Castle/IFBarracksStructure.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

AIFBarracksStructure::AIFBarracksStructure()
{
	PrimaryActorTick.bCanEverTick = false;

	PlaceholderMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderMesh"));
	PlaceholderMeshComponent->SetupAttachment(VisualRoot);
	PlaceholderMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaceholderMeshComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	PlaceholderMeshComponent->SetCanEverAffectNavigation(false);
	PlaceholderMeshComponent->bReceivesDecals = false;
}

void AIFBarracksStructure::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh))
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
	}
}

void AIFBarracksStructure::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh) && PlaceholderMeshComponent->GetStaticMesh() != PlaceholderMesh)
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
	}
}
