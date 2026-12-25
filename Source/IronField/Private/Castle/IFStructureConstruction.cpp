#include "Castle/IFStructure.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFNavAreas.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Character/IFBaseCharacter.h"
#include "Components/SceneComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "Siege/IFSiegeEngine.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"

float AIFStructure::GetConstructionProgress() const
{
	if (!IsUnderConstruction() || ConstructionDurationSeconds <= KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}
	return FMath::Clamp(ConstructionElapsedSeconds / ConstructionDurationSeconds, 0.f, 1.f);
}

void AIFStructure::StartConstructionRamp()
{
	if (!IsUnderConstruction())
	{
		return;
	}
	if (IsValid(VisualRoot) && !bConstructionVisualCaptured)
	{
		ConstructionBaseVisualZ = VisualRoot->GetRelativeLocation().Z;
		bConstructionVisualCaptured = true;
	}
	ApplyConstructionVisualProgress(0.f);
	UpdateOverheadWidgetVisibility();
	SetActorTickEnabled(GetActiveWorkerCount() > 0);
}

void AIFStructure::TickConstructionStep(float DeltaSeconds)
{
	if (!IsUnderConstruction() || !IsStructureAlive() || !IsValid(HealthComponent))
	{
		if (!WantsActorTick())
		{
			SetActorTickEnabled(false);
		}
		return;
	}

	const float SpeedMultiplier = GetEffectiveWorkerSpeedMultiplier();
	if (SpeedMultiplier <= 0.f)
	{
		return;
	}

	ConstructionElapsedSeconds += FMath::Max(0.f, DeltaSeconds) * SpeedMultiplier;
	const float Progress = GetConstructionProgress();
	ApplyConstructionVisualProgress(Progress);

	const float MaxHealth = HealthComponent->GetMaxHealth();
	const float TargetHealth = MaxHealth * (0.25f + 0.75f * Progress);
	if (HealthComponent->GetCurrentHealth() < TargetHealth)
	{
		HealthComponent->ApplyHealing(TargetHealth - HealthComponent->GetCurrentHealth());
	}

	if (ConstructionElapsedSeconds >= ConstructionDurationSeconds)
	{
		CompleteConstruction();
	}
}

void AIFStructure::CompleteConstruction()
{
	ConstructionElapsedSeconds = ConstructionDurationSeconds;
	ApplyConstructionVisualProgress(1.f);

	if (IsValid(StructureData) && !StructureData->SpawnUnitIdOnComplete.IsNone())
	{
		UWorld* const World = GetWorld();
		const UIFFactionRegistryDataAsset* const FactionRegistry = AIFGameState::ResolveFactionRegistry(World);
		const FTransform SpawnTransform = GetActorTransform();

		if (UClass* const SiegeClass = IsValid(FactionRegistry)
			? FactionRegistry->ResolveSiegeEngineClass(TeamID.GetId(), StructureData->SpawnUnitIdOnComplete)
			: nullptr;
			IsValid(World) && IsValid(SiegeClass))
		{
			AIFSiegeEngine* const SpawnedEngine = World->SpawnActorDeferred<AIFSiegeEngine>(
				SiegeClass, SpawnTransform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (IsValid(SpawnedEngine))
			{
				SpawnedEngine->SetGenericTeamId(TeamID);
				SpawnedEngine->FinishSpawning(SpawnTransform);
				if (!IsValid(SpawnedEngine->GetController()))
				{
					SpawnedEngine->SpawnDefaultController();
				}
			}
			Destroy();
			return;
		}

		UClass* const UnitClass = IsValid(FactionRegistry)
			? FactionRegistry->ResolveUnitClass(TeamID.GetId(), StructureData->SpawnUnitIdOnComplete)
			: nullptr;
		if (IsValid(World) && IsValid(UnitClass))
		{
			AIFBaseCharacter* const SpawnedUnit = World->SpawnActorDeferred<AIFBaseCharacter>(
				UnitClass, SpawnTransform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (IsValid(SpawnedUnit))
			{
				SpawnedUnit->SetGenericTeamId(TeamID);
				SpawnedUnit->FinishSpawning(SpawnTransform);
				if (!IsValid(SpawnedUnit->GetController()))
				{
					SpawnedUnit->SpawnDefaultController();
				}
				if (UIFCombatantRegistrySubsystem* const CombatantRegistry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
				{
					CombatantRegistry->RegisterCharacter(SpawnedUnit);
				}
			}
		}
		Destroy();
		return;
	}

	if (IsValid(HealthComponent) && HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - KINDA_SMALL_NUMBER)
	{
		bReceivedCombatDamage = false;
	}
	SetStructureState(EIFStructureState::Active);
	if (!WantsActorTick())
	{
		SetActorTickEnabled(false);
	}
	UpdateOverheadWidgetVisibility();
	OnStructureActivated();
}

void AIFStructure::ApplyConstructionVisualProgress(float Progress)
{
	if (!IsValid(VisualRoot))
	{
		return;
	}
	if (!bConstructionVisualCaptured)
	{
		ConstructionBaseVisualZ = VisualRoot->GetRelativeLocation().Z;
		bConstructionVisualCaptured = true;
	}
	const float TotalHeightCm = FMath::Max(50.f, GetFootprintExtent().Z * 2.f);
	const float SinkCm = TotalHeightCm * 0.8f * (1.f - FMath::Clamp(Progress, 0.f, 1.f));
	FVector VisualLocation = VisualRoot->GetRelativeLocation();
	VisualLocation.Z = ConstructionBaseVisualZ - SinkCm;
	VisualRoot->SetRelativeLocation(VisualLocation);
}

float AIFStructure::GetRepairProgress() const
{
	if (!bIsRepairing || RepairDurationSeconds <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp(RepairElapsedSeconds / RepairDurationSeconds, 0.f, 1.f);
}

bool AIFStructure::HasStandingFriendlyKeep() const
{
	if (IsKeep() && IsStructureAlive())
	{
		return true;
	}

	const UWorld* const World = GetWorld();
	const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
		? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
		: nullptr;
	if (!IsValid(Registry))
	{
		return false;
	}

	TArray<AIFStructure*> FriendlyStructures;
	Registry->GetStructuresForTeam(TeamID, FriendlyStructures);
	for (const AIFStructure* const Struct : FriendlyStructures)
	{
		if (IsValid(Struct) && Struct->IsStructureAlive() && Struct->IsKeep())
		{
			return true;
		}
	}
	return false;
}

FIFResourceBundle AIFStructure::ComputeRepairCost() const
{
	FIFResourceBundle OutCost;
	if (!IsStructureAlive() || !IsValid(HealthComponent))
	{
		return OutCost;
	}
	const float MissingRatio = FMath::Clamp(1.f - HealthComponent->GetHealthPercent(), 0.f, 1.f);
	if (MissingRatio <= 0.005f)
	{
		return OutCost;
	}

	FIFResourceBundle BaseCost;
	if (const UWorld* const World = GetWorld())
	{
		if (const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			BaseCost = Economy->ResolveStructureCost(GetStructureType(), StructureData);
		}
	}

	const float Scale = 0.50f * MissingRatio;
	if (BaseCost.Supplies > 0)
	{
		OutCost.Supplies = FMath::Max(1, FMath::CeilToInt(static_cast<float>(BaseCost.Supplies) * Scale));
	}
	if (BaseCost.Power > 0)
	{
		OutCost.Power = FMath::CeilToInt(static_cast<float>(BaseCost.Power) * Scale);
	}
	return OutCost;
}

bool AIFStructure::CanStartRepair() const
{
	if (!IsStructureAlive() || IsUnderConstruction() || bIsRepairing || !IsValid(HealthComponent))
	{
		return false;
	}
	if (HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - 1.f)
	{
		return false;
	}
	if (!HasStandingFriendlyKeep())
	{
		return false;
	}
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return false;
	}
	return Economy->CanAffordBundle(TeamID.GetId(), ComputeRepairCost());
}

bool AIFStructure::StartRepair()
{
	if (!CanStartRepair())
	{
		return false;
	}
	UWorld* const World = GetWorld();
	UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	if (!IsValid(Economy))
	{
		return false;
	}
	const FIFResourceBundle Cost = ComputeRepairCost();
	if (!Cost.IsZero() && !Economy->SpendBundle(TeamID.GetId(), Cost))
	{
		return false;
	}

	const float MissingHP = FMath::Max(0.f, HealthComponent->GetMaxHealth() - HealthComponent->GetCurrentHealth());
	const float Duration = FMath::Max(1.f, RepairDurationSeconds);
	RepairElapsedSeconds = 0.f;
	RepairHealRatePerSec = MissingHP / Duration;
	bIsRepairing = true;

	if (GetActiveWorkerCount() > 0)
	{
		StartRepairTimer();
	}
	return true;
}

void AIFStructure::StartRepairTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || !bIsRepairing || !IsStructureAlive())
	{
		return;
	}
	if (!World->GetTimerManager().IsTimerActive(RepairTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			RepairTimerHandle,
			this,
			&AIFStructure::TickRepairStep,
			0.25f,
			true,
			0.25f);
	}
}

void AIFStructure::StopRepairTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RepairTimerHandle);
	}
}

void AIFStructure::CancelRepair()
{
	bIsRepairing = false;
	RepairElapsedSeconds = 0.f;
	RepairHealRatePerSec = 0.f;
	StopRepairTimer();
}

void AIFStructure::TickRepairStep()
{
	if (!bIsRepairing || !IsStructureAlive() || !IsValid(HealthComponent))
	{
		CancelRepair();
		return;
	}

	constexpr float StepSeconds = 0.25f;
	const float SpeedMultiplier = GetEffectiveWorkerSpeedMultiplier();
	if (SpeedMultiplier <= 0.f)
	{
		StopRepairTimer();
		return;
	}
	const float EffectiveStepSeconds = StepSeconds * SpeedMultiplier;
	RepairElapsedSeconds += EffectiveStepSeconds;

	HealthComponent->ApplyHealing(RepairHealRatePerSec * EffectiveStepSeconds);

	if (HealthComponent->GetCurrentHealth() >= HealthComponent->GetMaxHealth() - 0.5f
		|| RepairElapsedSeconds >= RepairDurationSeconds)
	{
		CancelRepair();
	}
}

void AIFStructure::PruneActiveWorkers() const
{
	ActiveWorkers.RemoveAll([](const TWeakObjectPtr<AActor>& Entry)
	{
		const AActor* const Worker = Entry.Get();
		if (!IsValid(Worker))
		{
			return true;
		}
		if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(Worker))
		{
			return !BaseChar->IsAlive();
		}
		return false;
	});
}

void AIFStructure::RegisterActiveWorker(AActor* Worker)
{
	if (!IsValid(Worker))
	{
		return;
	}
	PruneActiveWorkers();
	const TWeakObjectPtr<AActor> WeakWorker(Worker);
	if (!ActiveWorkers.Contains(WeakWorker))
	{
		ActiveWorkers.Add(WeakWorker);
	}
	if (IsUnderConstruction() && IsStructureAlive())
	{
		SetActorTickEnabled(true);
	}
	if (bIsRepairing && IsStructureAlive())
	{
		StartRepairTimer();
	}
}

void AIFStructure::UnregisterActiveWorker(AActor* Worker)
{
	if (!Worker)
	{
		PruneActiveWorkers();
	}
	else
	{
		ActiveWorkers.RemoveAll([Worker](const TWeakObjectPtr<AActor>& Entry)
		{
			return !Entry.IsValid() || Entry.Get() == Worker;
		});
	}

	if (ActiveWorkers.IsEmpty())
	{
		StopRepairTimer();
		if (!WantsActorTick())
		{
			SetActorTickEnabled(false);
		}
	}
}

int32 AIFStructure::GetActiveWorkerCount() const
{
	PruneActiveWorkers();
	return ActiveWorkers.Num();
}

float AIFStructure::GetEffectiveWorkerSpeedMultiplier() const
{
	const int32 Count = FMath::Min(GetActiveWorkerCount(), 3);
	switch (Count)
	{
	case 0:  return 0.f;
	case 1:  return 1.f;
	case 2:  return 1.5f;
	default: return 1.85f;
	}
}

bool AIFStructure::NeedsWorkerConstruction() const
{
	return IsUnderConstruction() && IsStructureAlive();
}

bool AIFStructure::NeedsWorkerRepair() const
{
	return bIsRepairing && IsStructureAlive();
}

bool AIFStructure::NeedsAnyWorker() const
{
	return NeedsWorkerConstruction() || NeedsWorkerRepair();
}

FVector AIFStructure::GetWorkerStandLocation(const AActor* Worker) const
{
	const FVector Center = GetActorLocation();
	const FVector FromLoc = IsValid(Worker) ? Worker->GetActorLocation() : (Center + GetActorForwardVector() * 400.f);
	const FVector SurfacePt = GetClosestSurfacePoint2D(FromLoc);

	FVector OutwardDir = (FromLoc - Center).GetSafeNormal2D();
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = (SurfacePt - Center).GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = GetActorForwardVector().GetSafeNormal2D();
	}
	if (OutwardDir.IsNearlyZero())
	{
		OutwardDir = FVector::ForwardVector;
	}

	constexpr float WorkerStandOffsetCm = 115.f;
	const FVector PrimaryStand = SurfacePt + OutwardDir * WorkerStandOffsetCm;

	const UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = IsValid(World) ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	const ANavigationData* const NavData = IsValid(NavSys) ? NavSys->GetDefaultNavDataInstance() : nullptr;
	if (!IsValid(NavSys) || !IsValid(NavData))
	{
		return PrimaryStand;
	}

	const FSharedConstNavQueryFilter GroundFilter = UNavigationQueryFilter::GetQueryFilter<UIFNavFilter_GroundOnly>(*NavData);
	FNavLocation WorkerNav;
	const bool bHasWorkerNav = NavData->ProjectPoint(FromLoc, WorkerNav, FVector(220.f, 220.f, 220.f), GroundFilter)
		&& FMath::Abs(WorkerNav.Location.Z - FromLoc.Z) <= 160.f;

	FVector2D LocalMin = FVector2D::ZeroVector;
	FVector2D LocalMax = FVector2D::ZeroVector;
	IFStructureBounds::ComputeLocalFootprintBoundsXY(FootprintCollisionBoxes, StructureMesh, GetFootprintExtent(), LocalMin, LocalMax);
	const FVector2D Mid = (LocalMin + LocalMax) * 0.5f;
	const float HalfX = (LocalMax.X - LocalMin.X) * 0.5f;
	const float HalfY = (LocalMax.Y - LocalMin.Y) * 0.5f;

	const FTransform ActorXf = GetActorTransform();
	TArray<FVector, TInlineAllocator<8>> PerimeterCandidates;
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X, Mid.Y + HalfY + WorkerStandOffsetCm, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X, Mid.Y - HalfY - WorkerStandOffsetCm, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X + HalfX + WorkerStandOffsetCm, Mid.Y, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X - HalfX - WorkerStandOffsetCm, Mid.Y, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X + HalfX + 95.f, Mid.Y + HalfY + 95.f, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X + HalfX + 95.f, Mid.Y - HalfY - 95.f, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X - HalfX - 95.f, Mid.Y + HalfY + 95.f, 0.f)));
	PerimeterCandidates.Add(ActorXf.TransformPosition(FVector(Mid.X - HalfX - 95.f, Mid.Y - HalfY - 95.f, 0.f)));

	PerimeterCandidates.Sort([&FromLoc](const FVector& A, const FVector& B)
	{
		return FVector::DistSquared2D(A, FromLoc) < FVector::DistSquared2D(B, FromLoc);
	});

	TArray<FVector, TInlineAllocator<9>> Candidates;
	Candidates.Add(PrimaryStand);
	for (const FVector& Cand : PerimeterCandidates)
	{
		Candidates.Add(Cand);
	}

	bool bHasFallback = false;
	FVector BestProjectedFallback = PrimaryStand;
	for (const FVector& Cand : Candidates)
	{
		FNavLocation Projected;
		if (!NavData->ProjectPoint(Cand, Projected, FVector(100.f, 100.f, 130.f), GroundFilter))
		{
			continue;
		}
		if (FMath::Abs(Projected.Location.Z - Center.Z) > 140.f)
		{
			continue;
		}
		if (GetHorizontalSurfaceDistance(Projected.Location) > 190.f)
		{
			continue;
		}
		if (!bHasFallback)
		{
			bHasFallback = true;
			BestProjectedFallback = Projected.Location;
		}
		if (!bHasWorkerNav)
		{
			return Projected.Location;
		}
		FPathFindingQuery Query(nullptr, *NavData, WorkerNav.Location, Projected.Location, GroundFilter);
		if (NavSys->TestPathSync(Query, EPathFindingMode::Regular))
		{
			return Projected.Location;
		}
	}

	return bHasFallback ? BestProjectedFallback : PrimaryStand;
}
