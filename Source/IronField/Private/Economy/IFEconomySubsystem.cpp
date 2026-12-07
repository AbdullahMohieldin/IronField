#include "Economy/IFEconomySubsystem.h"

#include "Castle/IFStructurePlacementService.h"
#include "Castle/IFTerritory.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr EIFResourceType AllResourceTypes[] =
	{
		EIFResourceType::Wood,
		EIFResourceType::Stone,
		EIFResourceType::Gold,
		EIFResourceType::Food
	};
}

bool UIFEconomySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

void UIFEconomySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TeamBalances.Reset();
	TeamNetPerCycle.Reset();
	CurrentCycleGatherDeposits.Reset();
	StarvingTeams.Reset();
	CompletedCycleCount = 0;
	bConfigInitialized = false;
	bLoggedMissingConfig = false;
	ActiveConfig = GetDefault<UIFEconomyConfig>();
}

void UIFEconomySubsystem::Deinitialize()
{
	StopEconomyCycle();
	TeamBalances.Reset();
	TeamNetPerCycle.Reset();
	CurrentCycleGatherDeposits.Reset();
	StarvingTeams.Reset();
	ActiveConfig = nullptr;

	Super::Deinitialize();
}

void UIFEconomySubsystem::InitializeConfig(const UIFEconomyConfig* InConfig)
{
	if (IsValid(InConfig))
	{
		ActiveConfig = InConfig;
	}
	else
	{
		ActiveConfig = GetDefault<UIFEconomyConfig>();
		if (!bLoggedMissingConfig)
		{
			bLoggedMissingConfig = true;
			UE_LOG(LogIronField, Warning, TEXT("[IF-Economy] EconomyConfig is unset on GameMode; using UIFEconomyConfig safe CDO defaults."));
		}
	}

	bConfigInitialized = true;
	CompletedCycleCount = 0;
	TeamBalances.Reset();
	TeamNetPerCycle.Reset();
	CurrentCycleGatherDeposits.Reset();
	StarvingTeams.Reset();

	const FIFResourceBundle StartingBundle = ActiveConfig->GetStartingBundle();
	const uint8 Teams[] = { IFTeamIds::TeamA, IFTeamIds::TeamB };
	for (const uint8 TeamId : Teams)
	{
		TeamBalances.Add(TeamId, StartingBundle);
		TeamNetPerCycle.Add(TeamId, FIFResourceBundle());
		CurrentCycleGatherDeposits.Add(TeamId, FIFResourceBundle());

		for (const EIFResourceType Type : AllResourceTypes)
		{
			OnResourceBalanceChanged.Broadcast(TeamId, Type, StartingBundle.GetAmount(Type), 0);
		}
	}

	StartEconomyCycleTimer();

	if (UWorld* const World = GetWorld())
	{
		if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->RefreshRegisteredNodesFromConfig();
		}
	}

	UE_LOG(LogIronField, Log, TEXT("[IF-Economy] Initialized (Start Gold=%d Wood=%d Stone=%d Food=%d, Cycle=%.1fs)."),
		StartingBundle.Gold,
		StartingBundle.Wood,
		StartingBundle.Stone,
		StartingBundle.Food,
		ActiveConfig->EconomyCycleIntervalSeconds);
}

void UIFEconomySubsystem::StopEconomyCycle()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EconomyCycleTimerHandle);
	}
}

const UIFEconomyConfig* UIFEconomySubsystem::GetEconomyConfig() const
{
	return IsValid(ActiveConfig) ? ActiveConfig.Get() : GetDefault<UIFEconomyConfig>();
}

void UIFEconomySubsystem::EnsureTeamInitialized(uint8 TeamId)
{
	if (TeamBalances.Contains(TeamId))
	{
		return;
	}

	const FIFResourceBundle StartingBundle = GetEconomyConfig()->GetStartingBundle();
	TeamBalances.Add(TeamId, StartingBundle);
	TeamNetPerCycle.Add(TeamId, FIFResourceBundle());
	CurrentCycleGatherDeposits.Add(TeamId, FIFResourceBundle());
}

bool UIFEconomySubsystem::CanAfford(uint8 TeamId, EIFResourceType ResourceType, int32 Amount) const
{
	if (Amount <= 0)
	{
		return true;
	}

	return GetBalance(TeamId, ResourceType) >= Amount;
}

bool UIFEconomySubsystem::CanAffordBundle(uint8 TeamId, const FIFResourceBundle& Cost) const
{
	return CanAfford(TeamId, EIFResourceType::Wood, Cost.Wood)
		&& CanAfford(TeamId, EIFResourceType::Stone, Cost.Stone)
		&& CanAfford(TeamId, EIFResourceType::Gold, Cost.Gold)
		&& CanAfford(TeamId, EIFResourceType::Food, Cost.Food);
}

bool UIFEconomySubsystem::Spend(uint8 TeamId, EIFResourceType ResourceType, int32 Amount)
{
	if (Amount <= 0)
	{
		return true;
	}

	EnsureTeamInitialized(TeamId);
	FIFResourceBundle& Balance = TeamBalances.FindChecked(TeamId);
	const int32 Current = Balance.GetAmount(ResourceType);
	if (Current < Amount)
	{
		return false;
	}

	const int32 NewValue = FMath::Max(0, Current - Amount);
	Balance.SetAmount(ResourceType, NewValue);
	OnResourceBalanceChanged.Broadcast(TeamId, ResourceType, NewValue, -Amount);
	return true;
}

bool UIFEconomySubsystem::SpendBundle(uint8 TeamId, const FIFResourceBundle& Cost)
{
	if (Cost.IsZero())
	{
		return true;
	}

	EnsureTeamInitialized(TeamId);
	if (!CanAffordBundle(TeamId, Cost))
	{
		return false;
	}

	for (const EIFResourceType Type : AllResourceTypes)
	{
		const int32 CostAmount = Cost.GetAmount(Type);
		if (CostAmount > 0)
		{
			Spend(TeamId, Type, CostAmount);
		}
	}
	return true;
}

void UIFEconomySubsystem::Add(uint8 TeamId, EIFResourceType ResourceType, int32 Amount)
{
	if (Amount == 0)
	{
		return;
	}

	EnsureTeamInitialized(TeamId);
	FIFResourceBundle& Balance = TeamBalances.FindChecked(TeamId);
	const int32 Current = Balance.GetAmount(ResourceType);
	const int32 NewValue = FMath::Max(0, Current + Amount);
	const int32 ActualDelta = NewValue - Current;
	if (ActualDelta == 0)
	{
		return;
	}

	Balance.SetAmount(ResourceType, NewValue);
	OnResourceBalanceChanged.Broadcast(TeamId, ResourceType, NewValue, ActualDelta);
}

void UIFEconomySubsystem::AddBundle(uint8 TeamId, const FIFResourceBundle& Amount)
{
	if (Amount.IsZero())
	{
		return;
	}

	for (const EIFResourceType Type : AllResourceTypes)
	{
		const int32 Delta = Amount.GetAmount(Type);
		if (Delta != 0)
		{
			Add(TeamId, Type, Delta);
		}
	}
}

int32 UIFEconomySubsystem::GetBalance(uint8 TeamId, EIFResourceType ResourceType) const
{
	if (const FIFResourceBundle* const Balance = TeamBalances.Find(TeamId))
	{
		return Balance->GetAmount(ResourceType);
	}
	return 0;
}

FIFResourceBundle UIFEconomySubsystem::GetTeamBalances(uint8 TeamId) const
{
	if (const FIFResourceBundle* const Balance = TeamBalances.Find(TeamId))
	{
		return *Balance;
	}
	return FIFResourceBundle();
}

int32 UIFEconomySubsystem::GetNetPerCycle(uint8 TeamId, EIFResourceType ResourceType) const
{
	if (const FIFResourceBundle* const Net = TeamNetPerCycle.Find(TeamId))
	{
		return Net->GetAmount(ResourceType);
	}
	return 0;
}

void UIFEconomySubsystem::SetTeamStarving(uint8 TeamId, bool bStarving)
{
	const bool bWasStarving = StarvingTeams.Contains(TeamId);
	if (bWasStarving == bStarving)
	{
		return;
	}

	if (bStarving)
	{
		StarvingTeams.Add(TeamId);
	}
	else
	{
		StarvingTeams.Remove(TeamId);
	}

	OnTeamStarvationChanged.Broadcast(TeamId, bStarving);
}

bool UIFEconomySubsystem::IsTeamStarving(uint8 TeamId) const
{
	return StarvingTeams.Contains(TeamId);
}

void UIFEconomySubsystem::RecordGatherDeposit(uint8 TeamId, EIFResourceType ResourceType, int32 Amount)
{
	if (Amount <= 0)
	{
		return;
	}

	EnsureTeamInitialized(TeamId);
	CurrentCycleGatherDeposits.FindOrAdd(TeamId).AddAmount(ResourceType, Amount);
}

FIFResourceBundle UIFEconomySubsystem::ResolveStructureCost(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData) const
{
	return GetEconomyConfig()->GetStructureCost(StructureType, StructureData);
}

FIFResourceBundle UIFEconomySubsystem::ComputeDemolishRefund(EIFStructureType StructureType, const UIFStructureDataAsset* StructureData) const
{
	const UIFEconomyConfig* const Config = GetEconomyConfig();
	const float Ratio = FMath::Clamp(Config->DemolishRefundRatio, 0.f, 1.f);
	const FIFResourceBundle Cost = Config->GetStructureCost(StructureType, StructureData);

	FIFResourceBundle Refund;
	Refund.Wood = FMath::FloorToInt(static_cast<float>(Cost.Wood) * Ratio);
	Refund.Stone = FMath::FloorToInt(static_cast<float>(Cost.Stone) * Ratio);
	Refund.Gold = FMath::FloorToInt(static_cast<float>(Cost.Gold) * Ratio);
	Refund.Food = FMath::FloorToInt(static_cast<float>(Cost.Food) * Ratio);
	return Refund;
}

AIFStructure* UIFEconomySubsystem::TryPlaceStructureForTeam(
	uint8 TeamId,
	UIFStructureDataAsset* StructureData,
	const FVector& Location,
	float YawDegrees,
	EIFPlacementInvalidReason& OutInvalidReason)
{
	return FIFStructurePlacementService::TryPlaceStructureForTeam(
		GetWorld(),
		FGenericTeamId(TeamId),
		StructureData,
		Location,
		YawDegrees,
		OutInvalidReason);
}

void UIFEconomySubsystem::StartEconomyCycleTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const float Interval = FMath::Max(1.f, GetEconomyConfig()->EconomyCycleIntervalSeconds);
	World->GetTimerManager().SetTimer(
		EconomyCycleTimerHandle,
		this,
		&UIFEconomySubsystem::ExecuteEconomyCycle,
		Interval,
		true);
}

void UIFEconomySubsystem::ExecuteEconomyCycle()
{
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		StopEconomyCycle();
		return;
	}

	const UIFEconomyConfig* const Config = GetEconomyConfig();
	++CompletedCycleCount;

	const uint8 Teams[] = { IFTeamIds::TeamA, IFTeamIds::TeamB };
	for (const uint8 TeamId : Teams)
	{
		EnsureTeamInitialized(TeamId);

		const int32 StandingKeeps = CountStandingKeepsForTeam(TeamId);
		const int32 KeepGold = StandingKeeps * FMath::Max(0, Config->KeepBaseGoldPerCycle);
		const int32 KeepFood = StandingKeeps * FMath::Max(0, Config->KeepBaseFoodPerCycle);

		if (KeepGold > 0)
		{
			Add(TeamId, EIFResourceType::Gold, KeepGold);
		}
		if (KeepFood > 0)
		{
			Add(TeamId, EIFResourceType::Food, KeepFood);
		}

		FIFResourceBundle NewNet = CurrentCycleGatherDeposits.FindOrAdd(TeamId);
		NewNet.Gold += KeepGold;
		NewNet.Food += KeepFood;
		CurrentCycleGatherDeposits.FindOrAdd(TeamId) = FIFResourceBundle();

		UpdateNetPerCycleForTeam(TeamId, NewNet);
	}
}

void UIFEconomySubsystem::UpdateNetPerCycleForTeam(uint8 TeamId, const FIFResourceBundle& NewNet)
{
	FIFResourceBundle& StoredNet = TeamNetPerCycle.FindOrAdd(TeamId);
	for (const EIFResourceType Type : AllResourceTypes)
	{
		const int32 OldValue = StoredNet.GetAmount(Type);
		const int32 NewValue = NewNet.GetAmount(Type);
		if (OldValue != NewValue)
		{
			StoredNet.SetAmount(Type, NewValue);
			OnResourceNetChanged.Broadcast(TeamId, Type, NewValue);
		}
	}
}

int32 UIFEconomySubsystem::CountStandingKeepsForTeam(uint8 TeamId) const
{
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS))
	{
		return 0;
	}

	int32 StandingKeeps = 0;
	for (const TWeakObjectPtr<AIFTerritory>& TerritoryPtr : GS->GetRegisteredTerritories())
	{
		const AIFTerritory* const Territory = TerritoryPtr.Get();
		if (IsValid(Territory)
			&& Territory->GetGenericTeamId().GetId() == TeamId
			&& Territory->HasActiveKeep())
		{
			++StandingKeeps;
		}
	}

	return StandingKeeps;
}
