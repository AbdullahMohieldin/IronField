#include "Economy/IFEconomySubsystem.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFStructurePlacementService.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameState.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyConfig.h"
#include "Economy/IFEconomyStructure.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr EIFResourceType AllResourceTypes[] =
	{
		EIFResourceType::Supplies,
		EIFResourceType::Power,
		EIFResourceType::Food
	};

	TArray<uint8> ResolveActiveTeamIds(const UWorld* World)
	{
		TArray<uint8> TeamIds;
		if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(World); IsValid(Registry))
		{
			Registry->GetActiveTeamIds(TeamIds);
		}
		if (TeamIds.IsEmpty())
		{
			TeamIds = { IFTeamIds::TeamA, IFTeamIds::TeamB, IFTeamIds::TeamC };
		}
		return TeamIds;
	}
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
	TeamStarvationCycles.Reset();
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
	TeamStarvationCycles.Reset();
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
	TeamStarvationCycles.Reset();
	StarvingTeams.Reset();

	const FIFResourceBundle StartingBundle = ActiveConfig->GetStartingBundle();
	const TArray<uint8> Teams = ResolveActiveTeamIds(GetWorld());
	for (const uint8 TeamId : Teams)
	{
		TeamBalances.Add(TeamId, StartingBundle);
		TeamNetPerCycle.Add(TeamId, FIFResourceBundle());

		for (const EIFResourceType Type : AllResourceTypes)
		{
			OnResourceBalanceChanged.Broadcast(TeamId, Type, StartingBundle.GetAmount(Type), 0);
		}
	}

	RefreshAllTeamNetRates();
	if (UWorld* const World = GetWorld())
	{
		DeferredNetRefreshTimerHandle = World->GetTimerManager().SetTimerForNextTick(
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				RefreshAllTeamNetRates();
			}));
	}

	StartEconomyCycleTimer();

	UE_LOG(LogIronField, Log, TEXT("[IF-Economy] Initialized (Start Supplies=%d Power=%d Food=%d, Cycle=%.1fs)."),
		StartingBundle.Supplies,
		StartingBundle.Power,
		StartingBundle.Food,
		ActiveConfig->EconomyCycleIntervalSeconds);
}

void UIFEconomySubsystem::StopEconomyCycle()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(EconomyCycleTimerHandle);
		World->GetTimerManager().ClearTimer(DeferredNetRefreshTimerHandle);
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
	return CanAfford(TeamId, EIFResourceType::Supplies, Cost.Supplies)
		&& CanAfford(TeamId, EIFResourceType::Power, Cost.Power)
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

void UIFEconomySubsystem::RefreshAllTeamNetRates()
{
	if (!bConfigInitialized)
	{
		return;
	}

	const TArray<uint8> Teams = ResolveActiveTeamIds(GetWorld());
	for (const uint8 TeamId : Teams)
	{
		EnsureTeamInitialized(TeamId);
		UpdateNetPerCycleForTeam(TeamId, ComputeTeamNetPerCycle(TeamId));
	}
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

	if (UWorld* const World = GetWorld())
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			TArray<AIFBaseCharacter*> TeamCharacters;
			Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamCharacters);
			for (AIFBaseCharacter* const Char : TeamCharacters)
			{
				if (IsValid(Char) && Char->GetGenericTeamId().GetId() == TeamId)
				{
					Char->HandleTeamStarvationStateChanged(bStarving);
				}
			}
		}
	}

	OnTeamStarvationChanged.Broadcast(TeamId, bStarving);
}

bool UIFEconomySubsystem::IsTeamStarving(uint8 TeamId) const
{
	return StarvingTeams.Contains(TeamId);
}

float UIFEconomySubsystem::GetCombatDamageMultiplier(uint8 TeamId) const
{
	return IsTeamStarving(TeamId) ? FMath::Clamp(GetEconomyConfig()->StarvationDamageMultiplier, 0.25f, 1.f) : 1.f;
}

float UIFEconomySubsystem::GetMoveSpeedMultiplier(uint8 TeamId) const
{
	return IsTeamStarving(TeamId) ? FMath::Clamp(GetEconomyConfig()->StarvationMoveSpeedMultiplier, 0.25f, 1.f) : 1.f;
}

int32 UIFEconomySubsystem::GetConsecutiveStarvingCycles(uint8 TeamId) const
{
	const int32* const Cycles = TeamStarvationCycles.Find(TeamId);
	return Cycles ? *Cycles : 0;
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
	Refund.Supplies = FMath::FloorToInt(static_cast<float>(Cost.Supplies) * Ratio);
	Refund.Power = FMath::FloorToInt(static_cast<float>(Cost.Power) * Ratio);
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
	FIFStructurePlacementRequest Request;
	Request.World = GetWorld();
	Request.TeamId = FGenericTeamId(TeamId);
	Request.StructureData = StructureData;
	Request.Location = Location;
	Request.YawDegrees = YawDegrees;
	return FIFStructurePlacementService::TryPlaceStructureForTeam(Request, OutInvalidReason);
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

	++CompletedCycleCount;

	const TArray<uint8> Teams = ResolveActiveTeamIds(GetWorld());
	for (const uint8 TeamId : Teams)
	{
		EnsureTeamInitialized(TeamId);

		const FIFResourceBundle CycleNet = ComputeTeamNetPerCycle(TeamId);
		const int32 CurrentFood = GetBalance(TeamId, EIFResourceType::Food);
		const int32 AliveCombatUnits = CountAliveCombatUnitsForTeam(TeamId);

		if (CycleNet.Supplies != 0)
		{
			Add(TeamId, EIFResourceType::Supplies, CycleNet.Supplies);
		}
		if (CycleNet.Power != 0)
		{
			Add(TeamId, EIFResourceType::Power, CycleNet.Power);
		}
		if (CycleNet.Food != 0)
		{
			Add(TeamId, EIFResourceType::Food, CycleNet.Food);
		}

		const int32 PostFood = GetBalance(TeamId, EIFResourceType::Food);
		const bool bStarvingNow = (CycleNet.Food < 0)
			&& (AliveCombatUnits > 0)
			&& (CurrentFood == 0 || (CurrentFood + CycleNet.Food) <= 0 || PostFood == 0);
		SetTeamStarving(TeamId, bStarvingNow);

		if (bStarvingNow)
		{
			int32& StarveCycles = TeamStarvationCycles.FindOrAdd(TeamId);
			++StarveCycles;

			const UIFEconomyConfig* const EcoCfg = GetEconomyConfig();
			const int32 GraceCycles = FMath::Max(0, EcoCfg->StarvationGraceCycles);
			const float AttritionPct = FMath::Clamp(EcoCfg->StarvationAttritionPercentPerCycle, 0.f, 0.5f);
			if (StarveCycles > GraceCycles && AttritionPct > 0.f && IsValid(World))
			{
				TArray<AIFBaseCharacter*> TeamCharacters;
				if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
				{
					Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamCharacters);
				}
				for (AIFBaseCharacter* const Char : TeamCharacters)
				{
					AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
					if (!IsValid(Unit) || Unit->IsDead() || Unit->IsWorkerUnit() || Unit->IsSiegeEngine() || Unit->GetGenericTeamId().GetId() != TeamId)
					{
						continue;
					}
					if (UIFHealthComponent* const Health = Unit->GetHealthComponent(); IsValid(Health))
					{
						const float AttritionDamage = FMath::Max(1.f, Health->GetMaxHealth() * AttritionPct);
						Unit->TakeDamage(AttritionDamage, FDamageEvent(), nullptr, nullptr);
					}
				}
			}
		}
		else
		{
			TeamStarvationCycles.FindOrAdd(TeamId) = 0;
		}

		UpdateNetPerCycleForTeam(TeamId, CycleNet);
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

FIFResourceBundle UIFEconomySubsystem::ComputeTeamNetPerCycle(uint8 TeamId) const
{
	FIFResourceBundle Net;
	const UIFEconomyConfig* const Config = GetEconomyConfig();
	if (!IsValid(Config))
	{
		return Net;
	}

	const int32 StandingKeeps = CountStandingKeepsForTeam(TeamId);
	const int32 OwnedTerritories = CountOwnedTerritoriesForTeam(TeamId);
	Net.Supplies += StandingKeeps * FMath::Max(0, Config->KeepBaseSuppliesPerCycle);
	Net.Supplies += OwnedTerritories * FMath::Max(0, Config->TerritorySuppliesPerCycle);
	Net.Power += StandingKeeps * FMath::Max(0, Config->KeepBasePowerPerCycle);
	Net.Food += StandingKeeps * FMath::Max(0, Config->KeepBaseFoodPerCycle);
	Net.Food += OwnedTerritories * FMath::Max(0, Config->TerritoryFoodPerCycle);

	if (const UWorld* const World = GetWorld(); IsValid(World))
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			TArray<AIFStructure*> TeamStructures;
			Registry->GetStructuresForTeam(FGenericTeamId(TeamId), TeamStructures);
			for (const AIFStructure* const Struct : TeamStructures)
			{
				const AIFEconomyStructure* const EcoStruct = Cast<AIFEconomyStructure>(Struct);
				if (IsValid(EcoStruct)
					&& EcoStruct->IsStructureAlive()
					&& EcoStruct->IsStructureActive()
					&& EcoStruct->GetGenericTeamId().GetId() == TeamId)
				{
					Net.AddAmount(EcoStruct->GetGeneratedResource(), EcoStruct->GetEffectiveYieldPerCycle());
				}
			}
		}
	}

	int32 TotalUnitUpkeep = 0;
	if (const UWorld* const World = GetWorld(); IsValid(World))
	{
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>())
		{
			TArray<AIFBaseCharacter*> TeamCharacters;
			Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamCharacters);
			for (const AIFBaseCharacter* const Char : TeamCharacters)
			{
				const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
				if (IsValid(Unit) && Unit->IsAlive() && !Unit->IsWorkerUnit() && !Unit->IsSiegeEngine() && Unit->GetGenericTeamId().GetId() == TeamId)
				{
					TotalUnitUpkeep += FMath::Max(0, Unit->GetSuppliesUpkeepPerCycle());
				}
			}
		}
	}
	Net.Food -= TotalUnitUpkeep;
	return Net;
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

int32 UIFEconomySubsystem::CountOwnedTerritoriesForTeam(uint8 TeamId) const
{
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	return IsValid(GS) ? GS->CountTerritoriesOwnedByTeam(FGenericTeamId(TeamId)) : 0;
}

int32 UIFEconomySubsystem::CountAliveCombatUnitsForTeam(uint8 TeamId) const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return 0;
	}

	int32 Count = 0;
	const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>();
	if (!IsValid(Registry))
	{
		return 0;
	}
	TArray<AIFBaseCharacter*> TeamCharacters;
	Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamCharacters);
	for (const AIFBaseCharacter* const Char : TeamCharacters)
	{
		const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
		if (IsValid(Unit) && Unit->IsAlive() && !Unit->IsWorkerUnit() && !Unit->IsSiegeEngine() && Unit->GetGenericTeamId().GetId() == TeamId)
		{
			++Count;
		}
	}
	return Count;
}
