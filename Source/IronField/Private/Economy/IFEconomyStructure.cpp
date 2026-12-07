#include "Economy/IFEconomyStructure.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFGatherNodeComponent.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"

AIFEconomyStructure::AIFEconomyStructure()
{
	PrimaryActorTick.bCanEverTick = false;

	GatherNodeComponent = CreateDefaultSubobject<UIFGatherNodeComponent>(TEXT("GatherNode"));

	PlaceholderMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderMesh"));
	PlaceholderMeshComponent->SetupAttachment(VisualRoot);
	PlaceholderMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaceholderMeshComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	PlaceholderMeshComponent->SetCanEverAffectNavigation(false);
	PlaceholderMeshComponent->bReceivesDecals = false;
}

void AIFEconomyStructure::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh))
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
	}
}

void AIFEconomyStructure::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(PlaceholderMeshComponent) && IsValid(PlaceholderMesh) && PlaceholderMeshComponent->GetStaticMesh() != PlaceholderMesh)
	{
		PlaceholderMeshComponent->SetStaticMesh(PlaceholderMesh);
	}

	RefreshBonusZoneMultiplier();
}

void AIFEconomyStructure::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(GatherNodeComponent))
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
			{
				WorkerSubsystem->HandleNodeRemoved(GatherNodeComponent);
			}
		}
		GatherNodeComponent->ReleaseAllWorkers();
	}

	Super::EndPlay(EndPlayReason);
}

void AIFEconomyStructure::OnStructureRelocated()
{
	Super::OnStructureRelocated();
	RefreshBonusZoneMultiplier();
}

void AIFEconomyStructure::OnStructureDestroyedFeedback()
{
	Super::OnStructureDestroyedFeedback();

	if (IsValid(GatherNodeComponent))
	{
		if (UWorld* const World = GetWorld())
		{
			if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
			{
				WorkerSubsystem->HandleNodeRemoved(GatherNodeComponent);
			}
		}
		GatherNodeComponent->ReleaseAllWorkers();
	}
}

void AIFEconomyStructure::RefreshBonusZoneMultiplier()
{
	if (!IsValid(GatherNodeComponent))
	{
		return;
	}

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const EIFResourceType NodeResourceType = GatherNodeComponent->GetResourceType();
	const FVector StructureLocation = GetActorLocation();
	float BestMultiplier = 1.f;

	for (TActorIterator<AIFEconomyBonusZone> It(World); It; ++It)
	{
		const AIFEconomyBonusZone* const Zone = *It;
		if (!IsValid(Zone) || Zone->GetResourceType() != NodeResourceType)
		{
			continue;
		}
		if (Zone->ContainsPoint2D(StructureLocation))
		{
			BestMultiplier = FMath::Max(BestMultiplier, Zone->GetBonusMultiplier());
		}
	}

	GatherNodeComponent->SetBonusMultiplier(BestMultiplier);
}

AIFFarmStructure::AIFFarmStructure()
{
	if (IsValid(GatherNodeComponent))
	{
		GatherNodeComponent->ConfigureDefaults(EIFResourceType::Food, 8, 3, 4.f);
	}
}

AIFGoldMineStructure::AIFGoldMineStructure()
{
	if (IsValid(GatherNodeComponent))
	{
		GatherNodeComponent->ConfigureDefaults(EIFResourceType::Gold, 10, 3, 4.f);
	}
}
