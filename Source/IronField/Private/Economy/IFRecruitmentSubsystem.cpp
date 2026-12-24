#include "Economy/IFRecruitmentSubsystem.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFOrderTypes.h"
#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "AIController.h"
#include "Castle/IFBarracksStructure.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Core/IFFactionRegistryDataAsset.h"
#include "Core/IFGameMode.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

namespace
{
	constexpr float BlockedSpawnRetrySeconds = 3.f;

	struct FRecruitSlotReservation
	{
		FVector Location;
		float Radius;
		float HalfHeight;
	};

	void CollectRecruitSlotReservations(const UWorld& World, TArray<FRecruitSlotReservation>& OutSlots)
	{
		for (TActorIterator<AIFUnitCharacter> It(&World); It; ++It)
		{
			const AIFUnitCharacter* const Unit = *It;
			const AIFUnitAIController* const AI = Unit->GetUnitController();
			if (!Unit->IsAlive() || !IsValid(AI))
			{
				continue;
			}
			const EIFUnitAIState State = AI->GetUnitAIState();
			if (State == EIFUnitAIState::Moving || State == EIFUnitAIState::Returning)
			{
				OutSlots.Add({ AI->GetAssignedSlot(), Unit->GetSimpleCollisionRadius(), Unit->GetSimpleCollisionHalfHeight() });
			}
		}
	}

	bool IsRecruitSlotClear(const UWorld& World, const UCapsuleComponent& Capsule,
		const FVector& Feet, const FVector& Center, TArrayView<const FRecruitSlotReservation> Reservations,
		const AActor* Ignore = nullptr)
	{
		for (const FRecruitSlotReservation& Reservation : Reservations)
		{
			const float Clearance = Capsule.GetScaledCapsuleRadius() + Reservation.Radius + 16.f;
			if (FMath::Abs(Reservation.Location.Z - Feet.Z) < Capsule.GetScaledCapsuleHalfHeight() + Reservation.HalfHeight
				&& FVector::DistSquared2D(Reservation.Location, Feet) < FMath::Square(Clearance))
			{
				return false;
			}
		}
		if (const UIFCombatantRegistrySubsystem* const Registry = World.GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			TArray<AIFBaseCharacter*> AllCharacters;
			Registry->GetAllCharacters(AllCharacters);
			for (const AIFBaseCharacter* const Character : AllCharacters)
			{
				if (!IsValid(Character) || !Character->IsAlive() || Character == Ignore)
				{
					continue;
				}
				const float CharHalfHeight = Character->GetSimpleCollisionHalfHeight();
				const FVector CharFeet = Character->GetActorLocation() - FVector(0.f, 0.f, CharHalfHeight);
				const float Clearance = Capsule.GetScaledCapsuleRadius() + Character->GetSimpleCollisionRadius() + 16.f;
				if (FMath::Abs(CharFeet.Z - Feet.Z) < Capsule.GetScaledCapsuleHalfHeight() + CharHalfHeight
					&& FVector::DistSquared2D(CharFeet, Feet) < FMath::Square(Clearance))
				{
					return false;
				}
			}
		}

	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IFRecruitClearance), false, Ignore);
	return !World.OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Pawn, Capsule.GetCollisionShape(), Params);
	}
}

bool UIFRecruitmentSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

void UIFRecruitmentSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ProducerQueues.Reset();
	BoundProducers.Reset();
}

void UIFRecruitmentSubsystem::Deinitialize()
{
	StopProductionTimer();
	for (const TWeakObjectPtr<AIFStructure>& ProducerPtr : BoundProducers)
	{
		if (AIFStructure* const Producer = ProducerPtr.Get())
		{
			Producer->OnStructureDestroyed.RemoveDynamic(this, &UIFRecruitmentSubsystem::HandleProducerDestroyed);
		}
	}
	BoundProducers.Reset();
	ProducerQueues.Reset();
	Super::Deinitialize();
}

TSubclassOf<AIFBaseCharacter> UIFRecruitmentSubsystem::ResolveUnitClass(uint8 TeamId, const FIFUnitProductionDefinition& Def) const
{
	const UWorld* const World = GetWorld();
	if (const UIFFactionRegistryDataAsset* const Registry = AIFGameState::ResolveFactionRegistry(World); IsValid(Registry))
	{
		const FName UnitId = !Def.UnitId.IsNone() ? Def.UnitId : UIFEconomyConfig::UnitTypeToId(Def.UnitType);
		return Registry->ResolveUnitClass(TeamId, UnitId);
	}

	return nullptr;
}

bool UIFRecruitmentSubsystem::ResolveUnitDefinition(FName UnitId, FIFUnitProductionDefinition& OutDefinition) const
{
	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const UIFEconomyConfig* const Config = IsValid(Economy) ? Economy->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	return IsValid(Config) && Config->FindUnitProductionDefinition(UnitId, OutDefinition);
}

void UIFRecruitmentSubsystem::GetAvailableDefinitionsForProducer(
	const AIFStructure* Producer,
	TArray<FIFUnitProductionDefinition>& OutDefinitions) const
{
	OutDefinitions.Reset();
	if (!IsValid(Producer) || !Producer->IsStructureAlive())
	{
		return;
	}

	const EIFProductionCapability Capability = Producer->GetProductionCapability();
	if (Capability == EIFProductionCapability::None)
	{
		return;
	}

	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const UIFEconomyConfig* const Config = IsValid(Economy) ? Economy->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	if (!IsValid(Config))
	{
		return;
	}

	TArray<FIFUnitProductionDefinition> AllDefs;
	Config->GetAllUnitProductionDefinitions(AllDefs);
	for (const FIFUnitProductionDefinition& Def : AllDefs)
	{
		if (Def.RequiredCapability == Capability)
		{
			OutDefinitions.Add(Def);
		}
	}
}

FIFResourceBundle UIFRecruitmentSubsystem::GetRecruitCostById(FName UnitId) const
{
	FIFUnitProductionDefinition Def;
	return ResolveUnitDefinition(UnitId, Def) ? Def.Cost : FIFResourceBundle();
}

FIFResourceBundle UIFRecruitmentSubsystem::GetRecruitCost(EIFRecruitUnitType UnitType) const
{
	return GetRecruitCostById(UIFEconomyConfig::UnitTypeToId(UnitType));
}

float UIFRecruitmentSubsystem::GetRecruitDurationSeconds() const
{
	FIFUnitProductionDefinition Def;
	if (ResolveUnitDefinition(UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::CombatUnit), Def))
	{
		return FMath::Max(0.5f, Def.ProductionDurationSeconds);
	}
	return 5.f;
}

bool UIFRecruitmentSubsystem::IsValidProducerForCapability(
	const AIFStructure* Producer,
	uint8 TeamId,
	EIFProductionCapability Capability) const
{
	return IsValid(Producer)
		&& Producer->IsStructureAlive()
		&& Producer->IsStructureActive()
		&& Producer->GetGenericTeamId().GetId() == TeamId
		&& Capability != EIFProductionCapability::None
		&& Producer->GetProductionCapability() == Capability;
}

void UIFRecruitmentSubsystem::FindValidProducersForTeam(
	uint8 TeamId,
	EIFProductionCapability Capability,
	TArray<AIFStructure*>& OutProducers) const
{
	OutProducers.Reset();
	const UWorld* const World = GetWorld();
	if (!IsValid(World) || Capability == EIFProductionCapability::None)
	{
		return;
	}

	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		AIFStructure* const Structure = *It;
		if (IsValidProducerForCapability(Structure, TeamId, Capability))
		{
			OutProducers.Add(Structure);
		}
	}
}

AIFStructure* UIFRecruitmentSubsystem::FindBestProducerForTeam(uint8 TeamId, EIFProductionCapability Capability) const
{
	TArray<AIFStructure*> Candidates;
	FindValidProducersForTeam(TeamId, Capability, Candidates);

	AIFStructure* BestProducer = nullptr;
	int32 ShortestQueue = MaxQueueSizePerProducer;
	for (AIFStructure* const Candidate : Candidates)
	{
		const int32 QueueLen = GetProducerQueuedCount(Candidate);
		if (QueueLen < ShortestQueue)
		{
			ShortestQueue = QueueLen;
			BestProducer = Candidate;
		}
	}
	return BestProducer;
}

AIFStructure* UIFRecruitmentSubsystem::ResolveProducerForRequest(
	uint8 TeamId,
	EIFProductionCapability Capability,
	AIFStructure* OptionalProducer) const
{
	if (OptionalProducer != nullptr)
	{
		// Strict validation: never silently reroute a request made on an incompatible or enemy structure.
		return IsValidProducerForCapability(OptionalProducer, TeamId, Capability) ? OptionalProducer : nullptr;
	}

	return FindBestProducerForTeam(TeamId, Capability);
}

bool UIFRecruitmentSubsystem::CanRecruitById(uint8 TeamId, FName UnitId, AIFStructure* OptionalProducer) const
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (IsValid(GS) && GS->GetMatchResult() != EIFGameResult::None)
	{
		return false;
	}

	FIFUnitProductionDefinition Def;
	if (!ResolveUnitDefinition(UnitId, Def) || Def.RequiredCapability == EIFProductionCapability::None)
	{
		return false;
	}
	if (ResolveUnitClass(TeamId, Def) == nullptr)
	{
		return false;
	}

	AIFStructure* const Producer = ResolveProducerForRequest(TeamId, Def.RequiredCapability, OptionalProducer);
	if (!IsValid(Producer))
	{
		return false;
	}

	if (GetProducerQueuedCount(Producer) >= MaxQueueSizePerProducer)
	{
		return false;
	}

	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(Economy))
	{
		return false;
	}

	const UIFEconomyConfig* const Config = Economy->GetEconomyConfig();
	const int32 SafetyCap = IsValid(Config) ? Config->MaxUnitsPerTeamSafetyCap : 0;
	if (SafetyCap > 0)
	{
		int32 AliveTeamUnits = 0;
		if (const UIFCombatantRegistrySubsystem* const Registry = World->GetSubsystem<UIFCombatantRegistrySubsystem>(); IsValid(Registry))
		{
			TArray<AIFBaseCharacter*> TeamCharacters;
			Registry->GetCharactersForTeam(FGenericTeamId(TeamId), TeamCharacters);
			for (const AIFBaseCharacter* const Char : TeamCharacters)
			{
				const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char);
				if (IsValid(Unit) && Unit->IsAlive() && Unit->GetGenericTeamId().GetId() == TeamId)
				{
					++AliveTeamUnits;
				}
			}
		}
		if (AliveTeamUnits + GetTotalQueuedCount(TeamId) >= SafetyCap)
		{
			return false;
		}
	}

	return Economy->CanAffordBundle(TeamId, Def.Cost);
}

bool UIFRecruitmentSubsystem::RequestRecruitById(uint8 TeamId, FName UnitId, AIFStructure* OptionalProducer)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}

	FIFUnitProductionDefinition Def;
	if (!ResolveUnitDefinition(UnitId, Def) || Def.RequiredCapability == EIFProductionCapability::None)
	{
		return false;
	}

	AIFStructure* const Producer = ResolveProducerForRequest(TeamId, Def.RequiredCapability, OptionalProducer);
	if (!IsValid(Producer) || !CanRecruitById(TeamId, UnitId, Producer))
	{
		return false;
	}

	UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	if (!IsValid(Economy))
	{
		return false;
	}

	if (!Economy->SpendBundle(TeamId, Def.Cost))
	{
		return false;
	}

	FIFRecruitQueueEntry Entry;
	Entry.EntryId = NextEntryId++;
	Entry.UnitId = Def.UnitId;
	Entry.UnitType = Def.UnitType;
	Entry.ProducerStructure = Producer;
	Entry.PaidCost = Def.Cost;
	Entry.DurationSeconds = FMath::Max(0.5f, Def.ProductionDurationSeconds);
	Entry.ElapsedSeconds = 0.f;

	const TWeakObjectPtr<AIFStructure> WeakProducer(Producer);
	FIFProducerQueueState& QueueState = ProducerQueues.FindOrAdd(WeakProducer);
	QueueState.TeamId = TeamId;
	QueueState.Entries.Add(Entry);

	if (!BoundProducers.Contains(WeakProducer))
	{
		Producer->OnStructureDestroyed.AddUniqueDynamic(this, &UIFRecruitmentSubsystem::HandleProducerDestroyed);
		BoundProducers.Add(WeakProducer);
	}

	EnsureProductionTimerRunning();

	UE_LOG(LogIronField, Log, TEXT("[IF-Recruit] Team %u queued %s at %s (Cost=%dS/%dP, ProducerQueue=%d)."),
		TeamId,
		*Def.UnitId.ToString(),
		*GetNameSafe(Producer),
		Def.Cost.Supplies,
		Def.Cost.Power,
		QueueState.Entries.Num());

	OnRecruitmentQueueChanged.Broadcast(TeamId);
	return true;
}

bool UIFRecruitmentSubsystem::CanRecruit(uint8 TeamId, EIFRecruitUnitType UnitType, AIFStructure* OptionalProducer) const
{
	return CanRecruitById(TeamId, UIFEconomyConfig::UnitTypeToId(UnitType), OptionalProducer);
}

bool UIFRecruitmentSubsystem::CancelActiveRecruitment(uint8 TeamId, AIFStructure* Producer)
{
	const FIFProducerQueueState* const State = ProducerQueues.Find(Producer);
	return State && !State->Entries.IsEmpty() && CancelRecruitment(TeamId, Producer, State->Entries[0].EntryId);
}

bool UIFRecruitmentSubsystem::CancelRecruitment(uint8 TeamId, AIFStructure* Producer, int32 EntryId)
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World) || !IsValid(Producer) || !IsValidProducerForCapability(Producer, TeamId, Producer->GetProductionCapability()))
	{
		return false;
	}

	const AIFGameState* const GameState = World->GetGameState<AIFGameState>();
	if (IsValid(GameState) && GameState->GetMatchResult() != EIFGameResult::None)
	{
		return false;
	}

	const TWeakObjectPtr<AIFStructure> ProducerKey(Producer);
	FIFProducerQueueState* const State = ProducerQueues.Find(ProducerKey);
	if (!State || State->TeamId != TeamId)
	{
		return false;
	}

	const int32 EntryIndex = State->Entries.IndexOfByPredicate(
		[EntryId](const FIFRecruitQueueEntry& Entry) { return Entry.EntryId == EntryId; });
	if (EntryIndex == INDEX_NONE)
	{
		return false;
	}

	const FIFRecruitQueueEntry Cancelled = State->Entries[EntryIndex];
	State->Entries.RemoveAt(EntryIndex);
	if (State->Entries.IsEmpty())
	{
		ProducerQueues.Remove(ProducerKey);
	}
	if (!HasAnyQueuedEntries())
	{
		StopProductionTimer();
	}

	RefundBundle(TeamId, Cancelled.PaidCost);
	UE_LOG(LogIronField, Log, TEXT("[IF-Recruit] Team %u cancelled %s %s at %s (refunded %dS/%dP)."),
		TeamId, EntryIndex == 0 ? TEXT("active") : TEXT("queued"), *Cancelled.UnitId.ToString(),
		*GetNameSafe(Producer), Cancelled.PaidCost.Supplies, Cancelled.PaidCost.Power);
	OnRecruitmentQueueChanged.Broadcast(TeamId);
	return true;
}

bool UIFRecruitmentSubsystem::RequestRecruit(uint8 TeamId, EIFRecruitUnitType UnitType, AIFStructure* OptionalProducer)
{
	return RequestRecruitById(TeamId, UIFEconomyConfig::UnitTypeToId(UnitType), OptionalProducer);
}

int32 UIFRecruitmentSubsystem::GetProducerQueuedCount(const AIFStructure* Producer) const
{
	if (!IsValid(Producer))
	{
		return 0;
	}

	const FIFProducerQueueState* const State = ProducerQueues.Find(const_cast<AIFStructure*>(Producer));
	return State ? State->Entries.Num() : 0;
}

bool UIFRecruitmentSubsystem::GetProducerActiveProduction(
	const AIFStructure* Producer,
	FName& OutUnitId,
	float& OutProgress) const
{
	OutUnitId = NAME_None;
	OutProgress = 0.f;
	if (!IsValid(Producer))
	{
		return false;
	}

	const FIFProducerQueueState* const State = ProducerQueues.Find(const_cast<AIFStructure*>(Producer));
	if (!State || State->Entries.IsEmpty())
	{
		return false;
	}

	const FIFRecruitQueueEntry& Active = State->Entries[0];
	OutUnitId = Active.UnitId;
	OutProgress = FMath::Clamp(Active.ElapsedSeconds / FMath::Max(0.1f, Active.DurationSeconds), 0.f, 1.f);
	return true;
}

void UIFRecruitmentSubsystem::GetProducerQueue(const AIFStructure* Producer, TArray<FIFRecruitQueueEntry>& OutEntries) const
{
	const FIFProducerQueueState* const State = IsValid(Producer)
		? ProducerQueues.Find(const_cast<AIFStructure*>(Producer)) : nullptr;
	OutEntries.Reset();
	if (State)
	{
		OutEntries.Append(State->Entries);
	}
}

int32 UIFRecruitmentSubsystem::GetQueuedCountById(uint8 TeamId, FName UnitId) const
{
	int32 Count = 0;
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (Pair.Value.TeamId != TeamId)
		{
			continue;
		}
		for (const FIFRecruitQueueEntry& Entry : Pair.Value.Entries)
		{
			if (Entry.UnitId == UnitId)
			{
				++Count;
			}
		}
	}
	return Count;
}

int32 UIFRecruitmentSubsystem::GetQueuedCount(uint8 TeamId, EIFRecruitUnitType UnitType) const
{
	int32 Count = 0;
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (Pair.Value.TeamId != TeamId)
		{
			continue;
		}
		for (const FIFRecruitQueueEntry& Entry : Pair.Value.Entries)
		{
			if (Entry.UnitType == UnitType)
			{
				++Count;
			}
		}
	}
	return Count;
}

int32 UIFRecruitmentSubsystem::GetTotalQueuedCount(uint8 TeamId) const
{
	int32 Count = 0;
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (Pair.Value.TeamId == TeamId)
		{
			Count += Pair.Value.Entries.Num();
		}
	}
	return Count;
}

float UIFRecruitmentSubsystem::GetActiveProductionProgress(uint8 TeamId) const
{
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (Pair.Value.TeamId == TeamId && !Pair.Value.Entries.IsEmpty())
		{
			const FIFRecruitQueueEntry& Active = Pair.Value.Entries[0];
			return FMath::Clamp(Active.ElapsedSeconds / FMath::Max(0.1f, Active.DurationSeconds), 0.f, 1.f);
		}
	}
	return 0.f;
}

bool UIFRecruitmentSubsystem::HasActiveProduction(uint8 TeamId, EIFRecruitUnitType& OutUnitType, float& OutProgress) const
{
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (Pair.Value.TeamId == TeamId && !Pair.Value.Entries.IsEmpty())
		{
			const FIFRecruitQueueEntry& Active = Pair.Value.Entries[0];
			OutUnitType = Active.UnitType;
			OutProgress = FMath::Clamp(Active.ElapsedSeconds / FMath::Max(0.1f, Active.DurationSeconds), 0.f, 1.f);
			return true;
		}
	}

	OutUnitType = EIFRecruitUnitType::CombatUnit;
	OutProgress = 0.f;
	return false;
}

void UIFRecruitmentSubsystem::HandleProducerDestroyed(AIFStructure* DestroyedStructure, AActor*)
{
	CancelAndRefundProducerQueue(DestroyedStructure);
}

void UIFRecruitmentSubsystem::CancelAllQueuesForTeam(uint8 TeamId)
{
	TArray<TWeakObjectPtr<AIFStructure>> ProducerKeys;
	ProducerQueues.GetKeys(ProducerKeys);
	for (const TWeakObjectPtr<AIFStructure>& ProducerKey : ProducerKeys)
	{
		const FIFProducerQueueState* const State = ProducerQueues.Find(ProducerKey);
		if (State && State->TeamId == TeamId)
		{
			if (AIFStructure* const Producer = ProducerKey.Get(); IsValid(Producer))
			{
				CancelAndRefundProducerQueue(Producer);
			}
			else
			{
				ProducerQueues.Remove(ProducerKey);
			}
		}
	}
}

void UIFRecruitmentSubsystem::CancelAndRefundProducerQueue(AIFStructure* Producer)
{
	if (!Producer)
	{
		return;
	}

	const TWeakObjectPtr<AIFStructure> WeakProducer(Producer);
	FIFProducerQueueState RemovedState;
	if (ProducerQueues.RemoveAndCopyValue(WeakProducer, RemovedState))
	{
		FIFResourceBundle TotalRefund;
		for (const FIFRecruitQueueEntry& Entry : RemovedState.Entries)
		{
			TotalRefund.Supplies += Entry.PaidCost.Supplies;
			TotalRefund.Power += Entry.PaidCost.Power;
			TotalRefund.Food += Entry.PaidCost.Food;
		}

		if (!TotalRefund.IsZero())
		{
			RefundBundle(RemovedState.TeamId, TotalRefund);
			UE_LOG(LogIronField, Log, TEXT("[IF-Recruit] Producer %s destroyed — refunded %dS/%dP to Team %u (%d entries cancelled)."),
				*GetNameSafe(Producer),
				TotalRefund.Supplies,
				TotalRefund.Power,
				RemovedState.TeamId,
				RemovedState.Entries.Num());
		}

		OnRecruitmentQueueChanged.Broadcast(RemovedState.TeamId);
	}

	if (BoundProducers.Remove(WeakProducer) > 0 && IsValid(Producer))
	{
		Producer->OnStructureDestroyed.RemoveDynamic(this, &UIFRecruitmentSubsystem::HandleProducerDestroyed);
	}

	if (!HasAnyQueuedEntries())
	{
		StopProductionTimer();
	}
}

void UIFRecruitmentSubsystem::EnsureProductionTimerRunning()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World) || World->GetTimerManager().IsTimerActive(ProductionTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		ProductionTimerHandle,
		this,
		&UIFRecruitmentSubsystem::TickProduction,
		ProductionTickIntervalSeconds,
		true);
}

void UIFRecruitmentSubsystem::StopProductionTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ProductionTimerHandle);
	}
}

bool UIFRecruitmentSubsystem::HasAnyQueuedEntries() const
{
	for (const TPair<TWeakObjectPtr<AIFStructure>, FIFProducerQueueState>& Pair : ProducerQueues)
	{
		if (!Pair.Value.Entries.IsEmpty())
		{
			return true;
		}
	}
	return false;
}

void UIFRecruitmentSubsystem::TickProduction()
{
	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		StopProductionTimer();
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (IsValid(GS) && GS->GetMatchResult() != EIFGameResult::None)
	{
		StopProductionTimer();
		return;
	}

	TArray<TWeakObjectPtr<AIFStructure>> ProducerKeys;
	ProducerQueues.GetKeys(ProducerKeys);

	for (const TWeakObjectPtr<AIFStructure>& ProducerKey : ProducerKeys)
	{
		FIFProducerQueueState* const QueueState = ProducerQueues.Find(ProducerKey);
		if (!QueueState || QueueState->Entries.IsEmpty())
		{
			ProducerQueues.Remove(ProducerKey);
			continue;
		}

		const uint8 TeamId = QueueState->TeamId;
		AIFStructure* const Producer = ProducerKey.Get();
		if (!IsValid(Producer) || !Producer->IsStructureAlive() || !Producer->IsStructureActive() || Producer->GetGenericTeamId().GetId() != TeamId)
		{
			// Producer is gone or changed team: refund all pending entries safely.
			FIFResourceBundle TotalRefund;
			for (const FIFRecruitQueueEntry& Entry : QueueState->Entries)
			{
				TotalRefund.Supplies += Entry.PaidCost.Supplies;
				TotalRefund.Power += Entry.PaidCost.Power;
			}
			ProducerQueues.Remove(ProducerKey);
			BoundProducers.Remove(ProducerKey);
			RefundBundle(TeamId, TotalRefund);
			OnRecruitmentQueueChanged.Broadcast(TeamId);
			continue;
		}

		FIFRecruitQueueEntry& Active = QueueState->Entries[0];
		Active.ElapsedSeconds += ProductionTickIntervalSeconds;
		const float Progress = FMath::Clamp(Active.ElapsedSeconds / FMath::Max(0.1f, Active.DurationSeconds), 0.f, 1.f);
		if (Active.ElapsedSeconds < Active.DurationSeconds)
		{
			OnRecruitmentProgressUpdated.Broadcast(Producer, TeamId, Progress);
			continue;
		}

		const FIFRecruitQueueEntry Completed = Active;
		FIFUnitProductionDefinition Def;
		FTransform SpawnTransform;
		UClass* UnitClass = nullptr;
		bool bHasClearSpawn = false;
		if (ResolveUnitDefinition(Completed.UnitId, Def))
		{
			UnitClass = ResolveUnitClass(TeamId, Def);
			const AIFBaseCharacter* const UnitDefaults = IsValid(UnitClass) && !UnitClass->HasAnyClassFlags(CLASS_Abstract)
				? UnitClass->GetDefaultObject<AIFBaseCharacter>() : nullptr;
			if (const UCapsuleComponent* const Capsule = IsValid(UnitDefaults) ? UnitDefaults->GetCapsuleComponent() : nullptr;
				IsValid(Capsule))
			{
				bHasClearSpawn = ComputeSafeSpawnTransform(*Producer, Def, *Capsule, SpawnTransform);
				if (!bHasClearSpawn && Completed.ElapsedSeconds < Completed.DurationSeconds + BlockedSpawnRetrySeconds)
				{
					OnRecruitmentProgressUpdated.Broadcast(Producer, TeamId, Progress);
					continue;
				}
			}
			else if (Completed.ElapsedSeconds < Completed.DurationSeconds + BlockedSpawnRetrySeconds)
			{
				// Class/capsule not resolved yet (asset still streaming): retry within the blocked window
				// instead of immediately failing and refunding the completed entry.
				OnRecruitmentProgressUpdated.Broadcast(Producer, TeamId, Progress);
				continue;
			}
		}

		// Remove the paid entry before spawning can notify listeners that modify the queue.
		QueueState->Entries.RemoveAt(0);
		if (QueueState->Entries.IsEmpty())
		{
			ProducerQueues.Remove(ProducerKey);
		}
		AIFBaseCharacter* const SpawnedUnit = bHasClearSpawn
			? SpawnRecruitedUnit(UnitClass, TeamId, Def, *Producer, SpawnTransform) : nullptr;

		if (IsValid(SpawnedUnit))
		{
			UE_LOG(LogIronField, Log, TEXT("[IF-Recruit] Team %u recruited %s (%s) from %s at %s."),
				TeamId,
				*Completed.UnitId.ToString(),
				*GetNameSafe(SpawnedUnit),
				*GetNameSafe(Producer),
				*SpawnedUnit->GetActorLocation().ToCompactString());

			OnRecruitmentQueueChanged.Broadcast(TeamId);
			OnUnitRecruited.Broadcast(TeamId, Completed.UnitType, SpawnedUnit);
		}
		else
		{
			UE_LOG(LogIronField, Warning, TEXT("[IF-Recruit] Team %u failed to spawn %s from %s — refunding paid resources."),
				TeamId,
				*Completed.UnitId.ToString(),
				*GetNameSafe(Producer));
			RefundBundle(TeamId, Completed.PaidCost);
			OnRecruitmentQueueChanged.Broadcast(TeamId);
		}
	}

	if (!HasAnyQueuedEntries())
	{
		StopProductionTimer();
	}
}

bool UIFRecruitmentSubsystem::ComputeSafeSpawnTransform(
	const AIFStructure& Producer,
	const FIFUnitProductionDefinition& Def,
	const UCapsuleComponent& Capsule,
	FTransform& OutTransform) const
{
	const UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!IsValid(World) || !IsValid(NavSys))
	{
		return false;
	}
	TArray<FRecruitSlotReservation> Reservations;
	CollectRecruitSlotReservations(*World, Reservations);

	const FVector ProducerLoc = Producer.GetActorLocation();

	// Barracks archway path: try the open front courtyard spawn point first, fanning outward
	// along its forward direction; fall back to the radial search only if fully crowded.
	if (const AIFBarracksStructure* const Barracks = Cast<AIFBarracksStructure>(&Producer);
		IsValid(Barracks) && Barracks->HasRecruitSpawnPoint())
	{
		const FTransform SpawnXForm = Barracks->GetRecruitSpawnWorldTransform();
		const FVector ArchForward = SpawnXForm.GetUnitAxis(EAxis::X);
		const FVector ArchRight = SpawnXForm.GetUnitAxis(EAxis::Y);
		const FVector ArchOrigin = SpawnXForm.GetLocation();
		const float ArchLandingHeight = Capsule.GetScaledCapsuleHalfHeight() + 4.f;
		const float ArchSpawnHeight = FMath::Max(Def.SpawnZOffsetCm, ArchLandingHeight);
		const FCollisionShape ArchShape = Capsule.GetCollisionShape();
		// Step strictly forward out of the archway first; lateral fans only begin well outside the wings.
		constexpr float ArchFans[][2] = {
			{0.f, 0.f}, {140.f, 0.f}, {280.f, 0.f}, {420.f, 0.f}, {560.f, 0.f},
			{280.f, -140.f}, {280.f, 140.f}, {420.f, -140.f}, {420.f, 140.f},
			{560.f, -140.f}, {560.f, 140.f}, {280.f, -280.f}, {280.f, 280.f},
			{420.f, -280.f}, {420.f, 280.f}
		};
		for (int32 FanIndex = 0; FanIndex < UE_ARRAY_COUNT(ArchFans); ++FanIndex)
		{
			const FVector Candidate = ArchOrigin + ArchForward * ArchFans[FanIndex][0] + ArchRight * ArchFans[FanIndex][1];
			FNavLocation Projected;
			const FVector QueryOrigin(Candidate.X, Candidate.Y, ProducerLoc.Z);
			if (!NavSys->ProjectPointToNavigation(QueryOrigin, Projected, FVector(150.f, 150.f, 200.f)))
			{
				continue;
			}
			// No footprint surface-distance gate here: the courtyard sits inside the overall
			// footprint OBB by design; UCX/wings/hall hulls leave it open and the overlap test governs.
			const FVector SpawnPos = Projected.Location + FVector(0, 0, ArchSpawnHeight);
			const FVector LandingPos = Projected.Location + FVector(0, 0, ArchLandingHeight);
			if (!IsRecruitSlotClear(*World, Capsule, Projected.Location, LandingPos, Reservations)
				|| (ArchSpawnHeight > ArchLandingHeight && World->SweepTestByChannel(SpawnPos, LandingPos, FQuat::Identity, ECC_Pawn, ArchShape)))
			{
				continue;
			}
			OutTransform = FTransform(SpawnXForm.GetRotation(), SpawnPos);
			return true;
		}
	}

	FVector ForwardDir = (FVector::ZeroVector - ProducerLoc).GetSafeNormal2D();
	if (ForwardDir.IsNearlyZero())
	{
		ForwardDir = Producer.GetActorForwardVector().GetSafeNormal2D();
	}
	if (ForwardDir.IsNearlyZero())
	{
		ForwardDir = FVector::ForwardVector;
	}

	const FVector Extent = Producer.GetFootprintExtent();
	const float BaseClearance = FMath::Max(Extent.X, Extent.Y) + FMath::Max(40.f, Def.SpawnClearanceBonusCm);
	const float CandidateAngles[] = { 0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f, 150.f, -150.f, 180.f };
	const float Radii[] = { BaseClearance, BaseClearance + 110.f, BaseClearance + 220.f, BaseClearance + 330.f, BaseClearance + 440.f, BaseClearance + 550.f };
	const float LandingHeight = Capsule.GetScaledCapsuleHalfHeight() + 4.f;
	const float SpawnHeight = FMath::Max(Def.SpawnZOffsetCm, LandingHeight);
	const FCollisionShape SpawnShape = Capsule.GetCollisionShape();

	for (const float Radius : Radii)
	{
		for (const float AngleDeg : CandidateAngles)
		{
			const FVector Dir = ForwardDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
			const FVector Candidate = ProducerLoc + Dir * Radius;
			FNavLocation Projected;
			if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(150.f, 150.f, 200.f))
				|| Producer.GetHorizontalSurfaceDistance(Projected.Location) < Capsule.GetScaledCapsuleRadius() + 12.f)
			{
				continue;
			}
			const FVector SpawnPos = Projected.Location + FVector(0.f, 0.f, SpawnHeight);
			const FVector LandingPos = Projected.Location + FVector(0.f, 0.f, LandingHeight);
			if (!IsRecruitSlotClear(*World, Capsule, Projected.Location, LandingPos, Reservations)
				|| (SpawnHeight > LandingHeight && World->SweepTestByChannel(SpawnPos, LandingPos, FQuat::Identity, ECC_Pawn, SpawnShape)))
			{
				continue;
			}

			OutTransform = FTransform(ForwardDir.Rotation(), SpawnPos);
			return true;
		}
	}

	return false;
}

bool UIFRecruitmentSubsystem::ComputeNonOverlappingRallyPoint(
	const AIFStructure& Producer,
	const AIFUnitCharacter& Unit,
	int32 SlotIndex,
	FVector& OutRallyLocation,
	float& OutFacingYaw) const
{
	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const UCapsuleComponent* const Capsule = Unit.GetCapsuleComponent();
	if (!IsValid(World) || !IsValid(NavSys) || !IsValid(Capsule))
	{
		return false;
	}
	TArray<FRecruitSlotReservation> Reservations;
	CollectRecruitSlotReservations(*World, Reservations);

	const FVector SpawnLocation = Unit.GetActorLocation();
	const FVector SpawnFeet = SpawnLocation - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight());
	FNavLocation ProjectedSpawn;
	if (!NavSys->ProjectPointToNavigation(SpawnFeet, ProjectedSpawn, FVector(36.f, 36.f, 90.f)))
	{
		return false;
	}

	FVector ForwardDir = (SpawnLocation - Producer.GetActorLocation()).GetSafeNormal2D();
	if (const AIFBarracksStructure* const Barracks = Cast<AIFBarracksStructure>(&Producer);
		IsValid(Barracks) && Barracks->HasRecruitSpawnPoint())
	{
		// Rally outward through the archway instead of away from the producer center.
		ForwardDir = Barracks->GetRecruitSpawnWorldTransform().GetUnitAxis(EAxis::X);
	}
	if (ForwardDir.IsNearlyZero())
	{
		ForwardDir = (FVector::ZeroVector - Producer.GetActorLocation()).GetSafeNormal2D();
	}
	if (ForwardDir.IsNearlyZero())
	{
		ForwardDir = FVector::ForwardVector;
	}
	const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
	OutFacingYaw = ForwardDir.Rotation().Yaw;

	constexpr int32 RallyColumns = 5;
	constexpr int32 RallyRows = 7;
	constexpr int32 TotalRallySlots = RallyColumns * RallyRows;
	const float RallySpacingCm = FMath::Max(120.f, Capsule->GetScaledCapsuleRadius() * 2.f + 24.f);
	const FVector BaseRally = ProjectedSpawn.Location + ForwardDir * 420.f;

	for (int32 Attempt = 0; Attempt < TotalRallySlots; ++Attempt)
	{
		const int32 Idx = (SlotIndex + Attempt) % TotalRallySlots;
		const int32 Row = Idx / RallyColumns;
		const int32 Col = Idx % RallyColumns;
		const float LateralOffset = (static_cast<float>(Col) - 0.5f * static_cast<float>(RallyColumns - 1)) * RallySpacingCm;
		const float ForwardOffset = static_cast<float>(Row) * RallySpacingCm;

		const FVector Candidate = BaseRally + ForwardDir * ForwardOffset + RightDir * LateralOffset;
		FNavLocation Projected;
		if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(38.f, 38.f, 100.f)))
		{
			continue;
		}
		const FVector Center = Projected.Location + FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight() + 4.f);
		FVector NavHit;
		if (IsRecruitSlotClear(*World, *Capsule, Projected.Location, Center, Reservations, &Unit)
			&& !UNavigationSystemV1::NavigationRaycast(World, ProjectedSpawn.Location, Projected.Location, NavHit))
		{
			OutRallyLocation = Projected.Location;
			return true;
		}
	}

	return false;
}

AIFBaseCharacter* UIFRecruitmentSubsystem::SpawnRecruitedUnit(
	UClass* UnitClass,
	uint8 TeamId,
	const FIFUnitProductionDefinition& Def,
	const AIFStructure& Producer,
	const FTransform& SpawnTransform)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return nullptr;
	}

	AIFBaseCharacter* const SpawnedUnit = World->SpawnActorDeferred<AIFBaseCharacter>(
		UnitClass,
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
	if (!IsValid(SpawnedUnit))
	{
		return nullptr;
	}

	SpawnedUnit->SetGenericTeamId(FGenericTeamId(TeamId));
	AIFUnitCharacter* const UnitChar = Cast<AIFUnitCharacter>(SpawnedUnit);
	if (IsValid(UnitChar))
	{
		UnitChar->SetSuppliesUpkeepPerCycle(Def.SuppliesUpkeepPerCycle);
	}
	SpawnedUnit->FinishSpawning(SpawnTransform);
	if (!IsValid(SpawnedUnit))
	{
		return nullptr;
	}

	if (!IsValid(SpawnedUnit->GetController()))
	{
		SpawnedUnit->SpawnDefaultController();
	}

	if (IsValid(UnitChar) && IsValid(&Producer) && Producer.IsStructureAlive())
	{
		int32& RallyCounter = ProducerRallyCounters.FindOrAdd(TObjectKey<const AIFStructure>(&Producer), 0);
		const int32 SlotIdx = RallyCounter++;
		FVector RallyLocation = FVector::ZeroVector;
		float RallyFacingYaw = 0.f;
		if (ComputeNonOverlappingRallyPoint(Producer, *UnitChar, SlotIdx, RallyLocation, RallyFacingYaw))
		{
			if (UIFSquadCommandSubsystem* const SquadCmd = GetWorld() ? GetWorld()->GetSubsystem<UIFSquadCommandSubsystem>() : nullptr; IsValid(SquadCmd))
			{
				FIFTacticalOrder RallyOrder;
				RallyOrder.Source = EIFTacticalOrderSource::SystemAuto;
				RallyOrder.Type = EIFOrderType::MoveTo;
				RallyOrder.TargetLocation = RallyLocation;
				RallyOrder.FacingYaw = RallyFacingYaw;
				AActor* Recipient[1] = { UnitChar };
				SquadCmd->DispatchOrder(FGenericTeamId(TeamId), Recipient, RallyOrder);
			}
		}
	}
	return SpawnedUnit;
}

int32 UIFRecruitmentSubsystem::SpawnStartingWorkersForKeep(AIFStructure* KeepStructure)
{
	if (!IsValid(KeepStructure) || !KeepStructure->IsKeep() || !KeepStructure->IsStructureAlive() || !KeepStructure->IsStructureActive())
	{
		return 0;
	}
	const uint8 TeamId = KeepStructure->GetGenericTeamId().GetId();
	if (TeamId == IFTeamIds::Neutral)
	{
		return 0;
	}

	const UWorld* const World = GetWorld();
	const UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const UIFEconomyConfig* const Config = IsValid(Economy) ? Economy->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	if (!IsValid(Config) || Config->StartingWorkersPerKeep <= 0)
	{
		return 0;
	}

	FIFUnitProductionDefinition Def;
	if (!ResolveUnitDefinition(UIFEconomyConfig::UnitTypeToId(EIFRecruitUnitType::WorkerUnit), Def))
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Recruit] Missing Worker unit definition for starting Keep %s."), *GetNameSafe(KeepStructure));
		return 0;
	}
	UClass* const UnitClass = ResolveUnitClass(TeamId, Def);
	const AIFBaseCharacter* const UnitDefaults = IsValid(UnitClass) && !UnitClass->HasAnyClassFlags(CLASS_Abstract)
		? UnitClass->GetDefaultObject<AIFBaseCharacter>() : nullptr;
	const UCapsuleComponent* const Capsule = IsValid(UnitDefaults) ? UnitDefaults->GetCapsuleComponent() : nullptr;
	if (!IsValid(Capsule))
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Recruit] Missing Worker BP class for Team %u on Keep %s."), TeamId, *GetNameSafe(KeepStructure));
		return 0;
	}

	int32 SpawnedCount = 0;
	for (int32 i = 0; i < Config->StartingWorkersPerKeep; ++i)
	{
		FTransform SpawnTransform;
		if (!ComputeSafeSpawnTransform(*KeepStructure, Def, *Capsule, SpawnTransform))
		{
			continue;
		}
		if (IsValid(SpawnRecruitedUnit(UnitClass, TeamId, Def, *KeepStructure, SpawnTransform)))
		{
			++SpawnedCount;
		}
	}
	UE_LOG(LogIronField, Log, TEXT("[IF-Recruit] Spawned %d/%d starting Worker(s) for Team %u at %s."),
		SpawnedCount, Config->StartingWorkersPerKeep, TeamId, *GetNameSafe(KeepStructure));
	return SpawnedCount;
}

void UIFRecruitmentSubsystem::RefundBundle(uint8 TeamId, const FIFResourceBundle& Bundle)
{
	if (Bundle.IsZero())
	{
		return;
	}

	if (UWorld* const World = GetWorld())
	{
		if (UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>())
		{
			Economy->AddBundle(TeamId, Bundle);
		}
	}
}
