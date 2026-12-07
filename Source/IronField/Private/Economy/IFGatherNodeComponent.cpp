#include "Economy/IFGatherNodeComponent.h"

#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFResourceNode.h"
#include "Economy/IFWorker.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/World.h"

UIFGatherNodeComponent::UIFGatherNodeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UIFGatherNodeComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bIsDepletable)
	{
		RemainingResourceAmount = FMath::Max(1, MaxResourceAmount);
	}

	if (bApplyEconomyConfigDefaults)
	{
		ApplyConfigDefaults();
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->RegisterGatherNode(this);
		}
	}
}

void UIFGatherNodeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->HandleNodeRemoved(this);
			WorkerSubsystem->UnregisterGatherNode(this);
		}
	}

	ReleaseAllWorkers();
	Super::EndPlay(EndPlayReason);
}

void UIFGatherNodeComponent::ApplyConfigDefaults()
{
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const EconomySubsystem = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const UIFEconomyConfig* const Config = IsValid(EconomySubsystem) ? EconomySubsystem->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	if (!IsValid(Config))
	{
		return;
	}

	MaxWorkers = FMath::Max(1, Config->DefaultMaxWorkersPerNode);
	GatherDurationSeconds = FMath::Max(0.5f, Config->DefaultGatherDurationSeconds);

	switch (ResourceType)
	{
	case EIFResourceType::Wood:  YieldPerTrip = FMath::Max(1, Config->TreeYieldPerTrip); break;
	case EIFResourceType::Stone: YieldPerTrip = FMath::Max(1, Config->StoneYieldPerTrip); break;
	case EIFResourceType::Food:  YieldPerTrip = FMath::Max(1, Config->FarmYieldPerTrip); break;
	case EIFResourceType::Gold:  YieldPerTrip = FMath::Max(1, Config->GoldMineYieldPerTrip); break;
	default: break;
	}
}

void UIFGatherNodeComponent::ConfigureDefaults(EIFResourceType InType, int32 InYieldPerTrip, int32 InMaxWorkers, float InDurationSeconds)
{
	ResourceType = InType;
	YieldPerTrip = FMath::Max(1, InYieldPerTrip);
	MaxWorkers = FMath::Max(1, InMaxWorkers);
	GatherDurationSeconds = FMath::Max(0.5f, InDurationSeconds);
}

int32 UIFGatherNodeComponent::GetEffectiveYieldPerTrip() const
{
	return FMath::Max(1, FMath::RoundToInt(static_cast<float>(YieldPerTrip) * FMath::Max(1.f, BonusMultiplier)));
}

void UIFGatherNodeComponent::PruneInvalidWorkers()
{
	AssignedWorkers.RemoveAll([](const TWeakObjectPtr<AIFWorker>& WorkerPtr)
	{
		const AIFWorker* const Worker = WorkerPtr.Get();
		return !IsValid(Worker) || Worker->IsDead();
	});
}

int32 UIFGatherNodeComponent::GetAssignedWorkerCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AIFWorker>& WorkerPtr : AssignedWorkers)
	{
		const AIFWorker* const Worker = WorkerPtr.Get();
		if (IsValid(Worker) && Worker->IsAlive())
		{
			++Count;
		}
	}
	return Count;
}

bool UIFGatherNodeComponent::HasFreeSlot() const
{
	return GetAssignedWorkerCount() < MaxWorkers;
}

bool UIFGatherNodeComponent::IsWorkerAssigned(const AIFWorker* Worker) const
{
	if (!IsValid(Worker))
	{
		return false;
	}

	return AssignedWorkers.ContainsByPredicate([Worker](const TWeakObjectPtr<AIFWorker>& Ptr)
	{
		return Ptr.Get() == Worker;
	});
}

bool UIFGatherNodeComponent::TryAssignWorker(AIFWorker* Worker)
{
	if (!IsValid(Worker) || Worker->IsDead())
	{
		return false;
	}

	PruneInvalidWorkers();
	if (IsWorkerAssigned(Worker))
	{
		return true;
	}

	if (AssignedWorkers.Num() >= MaxWorkers)
	{
		return false;
	}

	AssignedWorkers.Add(Worker);
	return true;
}

void UIFGatherNodeComponent::ReleaseWorker(AIFWorker* Worker)
{
	if (!IsValid(Worker))
	{
		PruneInvalidWorkers();
		return;
	}

	AssignedWorkers.RemoveAll([Worker](const TWeakObjectPtr<AIFWorker>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Worker;
	});
}

void UIFGatherNodeComponent::ReleaseAllWorkers()
{
	AssignedWorkers.Reset();
}

bool UIFGatherNodeComponent::IsAvailableForTeam(uint8 TeamId) const
{
	const AActor* const Owner = GetOwner();
	if (!IsValid(Owner) || Owner->IsActorBeingDestroyed() || IsDepleted())
	{
		return false;
	}

	if (const AIFStructure* const Structure = Cast<AIFStructure>(Owner))
	{
		return Structure->IsStructureAlive() && Structure->GetGenericTeamId().GetId() == TeamId;
	}

	// Map resource nodes (Trees/Stone) are environmental and gatherable in friendly, neutral,
	// or territory-less areas, but forbidden inside hostile-controlled territories.
	if (const UWorld* const World = GetWorld())
	{
		if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
		{
			if (const AIFTerritory* const Territory = GS->FindTerritoryAtLocation(Owner->GetActorLocation()); IsValid(Territory))
			{
				const uint8 TerrOwner = Territory->GetGenericTeamId().GetId();
				if (TerrOwner != IFTeamIds::Neutral && TerrOwner != TeamId)
				{
					return false;
				}
			}
		}
	}

	return true;
}

void UIFGatherNodeComponent::SetDepletableConfig(bool bInDepletable, int32 InMaxAmount)
{
	bIsDepletable = bInDepletable;
	MaxResourceAmount = FMath::Max(1, InMaxAmount);
	RemainingResourceAmount = MaxResourceAmount;
}

int32 UIFGatherNodeComponent::ConsumeResource(int32 RequestedAmount)
{
	const int32 ClampedRequest = FMath::Max(0, RequestedAmount);
	if (!bIsDepletable)
	{
		return ClampedRequest;
	}

	if (RemainingResourceAmount <= 0)
	{
		return 0;
	}

	const int32 Harvested = FMath::Min(ClampedRequest, RemainingResourceAmount);
	RemainingResourceAmount -= Harvested;

	if (RemainingResourceAmount <= 0)
	{
		if (AIFResourceNode* const ResourceNode = Cast<AIFResourceNode>(GetOwner()))
		{
			ResourceNode->HandleDepleted();
		}
	}

	return Harvested;
}

void UIFGatherNodeComponent::TriggerGatherHitFeedback(const FVector& HitLocation)
{
	if (AIFResourceNode* const ResourceNode = Cast<AIFResourceNode>(GetOwner()))
	{
		ResourceNode->PlayGatherHitVFX(HitLocation);
	}
}

FVector UIFGatherNodeComponent::GetGatherApproachLocation(const FVector& FromLocation) const
{
	const AActor* const Owner = GetOwner();
	if (!IsValid(Owner))
	{
		return FromLocation;
	}

	if (const AIFStructure* const Structure = Cast<AIFStructure>(Owner))
	{
		return Structure->GetClosestSurfacePoint2D(FromLocation);
	}

	const FVector NodeLoc = Owner->GetActorLocation();
	FVector Dir2D = (FromLocation - NodeLoc).GetSafeNormal2D();
	if (Dir2D.IsNearlyZero())
	{
		Dir2D = FVector::ForwardVector;
	}

	FVector Origin = NodeLoc;
	FVector Extent = FVector(60.f, 60.f, 60.f);
	Owner->GetActorBounds(/*bOnlyCollidingComponents=*/true, Origin, Extent);
	const float StandOff = FMath::Max(45.f, FMath::Max(Extent.X, Extent.Y) + 25.f);
	return FVector(NodeLoc.X + Dir2D.X * StandOff, NodeLoc.Y + Dir2D.Y * StandOff, NodeLoc.Z);
}
