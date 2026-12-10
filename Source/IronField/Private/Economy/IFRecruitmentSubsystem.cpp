#include "Economy/IFRecruitmentSubsystem.h"

#include "AI/IFSquadCommandSubsystem.h"
#include "AI/IFUnitAIController.h"
#include "AIController.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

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

void UIFRecruitmentSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	const UIFEconomySubsystem* const Economy = InWorld.GetSubsystem<UIFEconomySubsystem>();
	const UIFEconomyConfig* const Config = IsValid(Economy) ? Economy->GetEconomyConfig() : GetDefault<UIFEconomyConfig>();
	if (!IsValid(Config))
	{
		return;
	}

	TArray<FIFUnitProductionDefinition> AllDefs;
	Config->GetAllUnitProductionDefinitions(AllDefs);

	TArray<FSoftObjectPath> UnitPaths;
	for (const FIFUnitProductionDefinition& Def : AllDefs)
	{
		if (!Def.TeamAUnitClass.IsNull() && !IsValid(Def.TeamAUnitClass.Get()))
		{
			UnitPaths.AddUnique(Def.TeamAUnitClass.ToSoftObjectPath());
		}
		if (!Def.TeamBUnitClass.IsNull() && !IsValid(Def.TeamBUnitClass.Get()))
		{
			UnitPaths.AddUnique(Def.TeamBUnitClass.ToSoftObjectPath());
		}
	}

	if (!UnitPaths.IsEmpty())
	{
		UnitClassPreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(UnitPaths);
	}
}

void UIFRecruitmentSubsystem::Deinitialize()
{
	if (UnitClassPreloadHandle.IsValid())
	{
		UnitClassPreloadHandle->CancelHandle();
		UnitClassPreloadHandle.Reset();
	}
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
		QueueState->Entries.RemoveAt(0);
		if (QueueState->Entries.IsEmpty())
		{
			ProducerQueues.Remove(ProducerKey);
		}

		FIFUnitProductionDefinition Def;
		AIFBaseCharacter* SpawnedUnit = nullptr;
		if (ResolveUnitDefinition(Completed.UnitId, Def))
		{
			SpawnedUnit = SpawnRecruitedUnit(TeamId, Def, *Producer);
		}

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
	FTransform& OutTransform) const
{
	const UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	const FVector ProducerLoc = Producer.GetActorLocation();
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
	const float Radii[] = { BaseClearance, BaseClearance + 110.f, BaseClearance + 220.f };

	auto IsLocationClearOfUnits = [World](const FVector& Pos, float MinSpacingCm) -> bool
	{
		if (!IsValid(World))
		{
			return true;
		}
		const float MinSq = FMath::Square(MinSpacingCm);
		for (TActorIterator<AIFBaseCharacter> It(World); It; ++It)
		{
			const AIFBaseCharacter* const Char = *It;
			if (!IsValid(Char) || !Char->IsAlive())
			{
				continue;
			}
			if (FMath::Abs(Char->GetActorLocation().Z - Pos.Z) < 160.f
				&& FVector::DistSquared2D(Char->GetActorLocation(), Pos) < MinSq)
			{
				return false;
			}
			if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char))
			{
				if (const AIFUnitAIController* const UnitAI = Unit->GetUnitController(); IsValid(UnitAI))
				{
					const FVector Dest = UnitAI->GetAssignedSlot();
					if (FMath::Abs(Dest.Z - Pos.Z) < 160.f && FVector::DistSquared2D(Dest, Pos) < MinSq)
					{
						return false;
					}
				}
			}
		}
		return true;
	};

	for (const float Radius : Radii)
	{
		for (const float AngleDeg : CandidateAngles)
		{
			const FVector Dir = ForwardDir.RotateAngleAxis(AngleDeg, FVector::UpVector);
			const FVector Candidate = ProducerLoc + Dir * Radius;
			if (Producer.GetHorizontalSurfaceDistance(Candidate) < 70.f)
			{
				continue;
			}

			FVector SpawnPos(Candidate.X, Candidate.Y, ProducerLoc.Z + Def.SpawnZOffsetCm);
			if (IsValid(NavSys))
			{
				FNavLocation Projected;
				if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(120.f, 120.f, 200.f)))
				{
					continue;
				}
				if (Producer.GetHorizontalSurfaceDistance(Projected.Location) < 60.f)
				{
					continue;
				}
				SpawnPos = FVector(Projected.Location.X, Projected.Location.Y, Projected.Location.Z + Def.SpawnZOffsetCm);
			}

			if (!IsLocationClearOfUnits(SpawnPos, 85.f))
			{
				continue;
			}

			OutTransform = FTransform(ForwardDir.Rotation(), SpawnPos);
			return true;
		}
	}

	if (const AIFTerritory* const OwningTerritory = Producer.GetOwningTerritory(); IsValid(OwningTerritory))
	{
		OutTransform = OwningTerritory->GetHeroRespawnTransform();
		return true;
	}

	return false;
}

bool UIFRecruitmentSubsystem::ComputeNonOverlappingRallyPoint(
	const AIFStructure& Producer,
	const FVector& SpawnLocation,
	int32 SlotIndex,
	FVector& OutRallyLocation,
	float& OutFacingYaw) const
{
	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	FVector ForwardDir = (SpawnLocation - Producer.GetActorLocation()).GetSafeNormal2D();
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
	constexpr float RallySpacingCm = 105.f;
	constexpr float MinOccupantClearanceSq = 82.f * 82.f;
	const FVector BaseRally = SpawnLocation + ForwardDir * 130.f;

	for (int32 Attempt = 0; Attempt < TotalRallySlots; ++Attempt)
	{
		const int32 Idx = (SlotIndex + Attempt) % TotalRallySlots;
		const int32 Row = Idx / RallyColumns;
		const int32 Col = Idx % RallyColumns;
		const float LateralOffset = (static_cast<float>(Col) - 0.5f * static_cast<float>(RallyColumns - 1)) * RallySpacingCm;
		const float ForwardOffset = static_cast<float>(Row) * RallySpacingCm;

		FVector Candidate = BaseRally + ForwardDir * ForwardOffset + RightDir * LateralOffset;
		if (IsValid(NavSys))
		{
			FVector NavHit = FVector::ZeroVector;
			if (IsValid(World) && UNavigationSystemV1::NavigationRaycast(World, SpawnLocation, Candidate, NavHit))
			{
				continue;
			}
			FNavLocation Projected;
			if (!NavSys->ProjectPointToNavigation(Candidate, Projected, FVector(120.f, 120.f, 200.f)))
			{
				continue;
			}
			Candidate = Projected.Location;
		}

		bool bOccupied = false;
		if (IsValid(World))
		{
			for (TActorIterator<AIFBaseCharacter> It(World); It; ++It)
			{
				const AIFBaseCharacter* const Char = *It;
				if (!IsValid(Char) || !Char->IsAlive())
				{
					continue;
				}
				if (FMath::Abs(Char->GetActorLocation().Z - Candidate.Z) < 160.f
					&& FVector::DistSquared2D(Char->GetActorLocation(), Candidate) < MinOccupantClearanceSq)
				{
					bOccupied = true;
					break;
				}
				if (const AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char))
				{
					if (const AIFUnitAIController* const UnitAI = Unit->GetUnitController(); IsValid(UnitAI))
					{
						const FVector Dest = UnitAI->GetAssignedSlot();
						if (FMath::Abs(Dest.Z - Candidate.Z) < 160.f
							&& FVector::DistSquared2D(Dest, Candidate) < MinOccupantClearanceSq)
						{
							bOccupied = true;
							break;
						}
					}
				}
			}
		}

		if (!bOccupied)
		{
			OutRallyLocation = Candidate;
			return true;
		}
	}

	OutRallyLocation = BaseRally;
	return true;
}

AIFBaseCharacter* UIFRecruitmentSubsystem::SpawnRecruitedUnit(
	uint8 TeamId,
	const FIFUnitProductionDefinition& Def,
	const AIFStructure& Producer)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return nullptr;
	}

	FTransform SpawnTransform;
	if (!ComputeSafeSpawnTransform(Producer, Def, SpawnTransform))
	{
		return nullptr;
	}

	const TSoftClassPtr<AIFBaseCharacter>& SoftClass = (TeamId == IFTeamIds::TeamB)
		? Def.TeamBUnitClass
		: Def.TeamAUnitClass;

	UClass* UnitClass = SoftClass.Get();
	if (!IsValid(UnitClass) && !SoftClass.IsNull())
	{
		UnitClass = SoftClass.LoadSynchronous();
	}
	if (!IsValid(UnitClass))
	{
		UnitClass = AIFUnitCharacter::StaticClass();
	}

	AIFBaseCharacter* const SpawnedUnit = World->SpawnActorDeferred<AIFBaseCharacter>(
		UnitClass,
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!IsValid(SpawnedUnit))
	{
		return nullptr;
	}

	SpawnedUnit->SetGenericTeamId(FGenericTeamId(TeamId));
	if (AIFUnitCharacter* const UnitChar = Cast<AIFUnitCharacter>(SpawnedUnit))
	{
		UnitChar->SetSuppliesUpkeepPerCycle(Def.SuppliesUpkeepPerCycle);
	}
	SpawnedUnit->FinishSpawning(SpawnTransform);

	if (!IsValid(SpawnedUnit->GetController()))
	{
		SpawnedUnit->SpawnDefaultController();
	}

	if (AIFUnitCharacter* const UnitChar = Cast<AIFUnitCharacter>(SpawnedUnit))
	{
		int32& RallyCounter = ProducerRallyCounters.FindOrAdd(TObjectKey<const AIFStructure>(&Producer), 0);
		const int32 SlotIdx = RallyCounter++;
		FVector RallyLocation = FVector::ZeroVector;
		float RallyFacingYaw = 0.f;
		if (ComputeNonOverlappingRallyPoint(Producer, SpawnTransform.GetLocation(), SlotIdx, RallyLocation, RallyFacingYaw))
		{
			if (UIFSquadCommandSubsystem* const SquadCmd = World->GetSubsystem<UIFSquadCommandSubsystem>())
			{
				TArray<AIFUnitCharacter*> SingleUnit{ UnitChar };
				SquadCmd->IssueMoveOrder(FGenericTeamId(TeamId), SingleUnit, RallyLocation, RallyFacingYaw, EIFTacticalFormationType::Line, 100.f);
			}
		}
	}

	return SpawnedUnit;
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
