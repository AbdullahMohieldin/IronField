#include "AI/IFCommanderAIController.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AI/Commander/IFCommanderBreachSelector.h"
#include "AI/IFFormationSubsystem.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFCommanderCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Economy/IFEconomyBonusZone.h"
#include "Economy/IFEconomyStructure.h"
#include "Economy/IFEconomySubsystem.h"
#include "Economy/IFGatherNodeComponent.h"
#include "Economy/IFRecruitmentSubsystem.h"
#include "Economy/IFWorker.h"
#include "Economy/IFWorkerSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr TCHAR DefaultCommanderBehaviorTreePath[] = TEXT("/Game/IronField/AI/Commander/BT_Commander.BT_Commander");
	constexpr TCHAR GoldMineDataAssetPath[] = TEXT("/Game/IronField/Structures/Data/DA_Structure_GoldMine.DA_Structure_GoldMine");
	constexpr TCHAR BarracksDataAssetPath[] = TEXT("/Game/IronField/Structures/Data/DA_Structure_Barracks.DA_Structure_Barracks");

	bool IsLocationOrRouteUnsafe(
		const FVector& KeepLoc,
		const FVector& NodeLoc,
		const TArray<AIFBaseCharacter*>& Hostiles,
		float DangerRadiusCm)
	{
		const float DangerRadiusSq = FMath::Square(DangerRadiusCm);
		const FVector MidPoint = FMath::Lerp(KeepLoc, NodeLoc, 0.5f);
		for (const AIFBaseCharacter* const Hostile : Hostiles)
		{
			if (!IsValid(Hostile) || Hostile->IsDead())
			{
				continue;
			}
			const FVector HostileLoc = Hostile->GetActorLocation();
			if (FVector::DistSquared2D(HostileLoc, NodeLoc) <= DangerRadiusSq
				|| FVector::DistSquared2D(HostileLoc, MidPoint) <= DangerRadiusSq)
			{
				return true;
			}
		}
		return false;
	}

	bool IsTerritoryBeingCapturedByHostile(const AIFTerritory& Territory)
	{
		const EIFTerritoryCaptureState State = Territory.GetCaptureState();
		return State == EIFTerritoryCaptureState::Capturing || State == EIFTerritoryCaptureState::Contested;
	}
}

AIFCommanderAIController::AIFCommanderAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

void AIFCommanderAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(InPawn))
	{
		SetGenericTeamId(BaseChar->GetGenericTeamId());
	}
	else
	{
		SetGenericTeamId(FGenericTeamId(IFTeamIds::TeamB));
	}

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}

	CurrentPlan.Reset();
	LastDispatchedOrder.Reset();
	ActiveBreachTarget.Reset();
	MainGroupId = INDEX_NONE;
	bHasBlackboardObjective = false;
	bBlockedFallbackActive = false;

	if (MatchStartTimeSeconds < 0.0)
	{
		if (const UWorld* const World = GetWorld())
		{
			MatchStartTimeSeconds = World->GetTimeSeconds();
		}
	}

	BindStrategicEvents();
	StartCommanderBehaviorTree();
	StartStrategicTimer();
}

void AIFCommanderAIController::OnUnPossess()
{
	StopStrategicTimer();
	UnbindStrategicEvents();
	StopCommanderBehaviorTree(TEXT("UnPossess"));
	StopMovement();

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}

	Super::OnUnPossess();
}

void AIFCommanderAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopStrategicTimer();
	UnbindStrategicEvents();
	Super::EndPlay(EndPlayReason);
}

ETeamAttitude::Type AIFCommanderAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

void AIFCommanderAIController::HandleCommanderDied()
{
	StopMovement();
	StopCommanderBehaviorTree(TEXT("CommanderDied"));
	ClearTransientBlackboardKeys();
	bHasBlackboardObjective = false;
}

void AIFCommanderAIController::HandleCommanderRespawned()
{
	ClearTransientBlackboardKeys();
	bHasBlackboardObjective = false;
	BindStrategicEvents();
	StartCommanderBehaviorTree();
	StartStrategicTimer();

	if (CurrentPlan.IsValidPlan())
	{
		SyncCommanderBlackboardObjective(CurrentPlan, true);
	}
}

void AIFCommanderAIController::StartCommanderBehaviorTree()
{
	if (!IsValid(CommanderBehaviorTree))
	{
		CommanderBehaviorTree = LoadObject<UBehaviorTree>(nullptr, DefaultCommanderBehaviorTreePath);
	}

	if (!IsValid(CommanderBehaviorTree))
	{
		UE_LOG(LogIronField, Warning, TEXT("[IF-Commander] Missing Behavior Tree asset at %s."), DefaultCommanderBehaviorTreePath);
		return;
	}

	if (IsValid(CommanderBehaviorTree->BlackboardAsset))
	{
		UBlackboardComponent* BBComp = GetBlackboardComponent();
		UseBlackboard(CommanderBehaviorTree->BlackboardAsset, BBComp);
	}

	if (UBehaviorTreeComponent* const BTComp = Cast<UBehaviorTreeComponent>(BrainComponent);
		IsValid(BTComp) && BTComp->GetCurrentTree() == CommanderBehaviorTree)
	{
		BTComp->RestartTree();
	}
	else
	{
		RunBehaviorTree(CommanderBehaviorTree);
	}
}

void AIFCommanderAIController::StopCommanderBehaviorTree(const FString& Reason)
{
	if (UBrainComponent* const Brain = GetBrainComponent(); IsValid(Brain))
	{
		Brain->StopLogic(Reason);
	}
}

void AIFCommanderAIController::ClearTransientBlackboardKeys()
{
	UBlackboardComponent* const BB = GetBlackboardComponent();
	if (!IsValid(BB))
	{
		return;
	}

	BB->ClearValue(IFCommanderBBKeys::CombatTarget);
	BB->ClearValue(IFCommanderBBKeys::BlockingStructure);
	BB->ClearValue(IFCommanderBBKeys::BlockingStructureApproachLocation);
	BB->ClearValue(IFCommanderBBKeys::RetreatLocation);
	BB->ClearValue(IFCommanderBBKeys::StrategicObjectiveLocation);
	BB->SetValueAsBool(IFCommanderBBKeys::bShouldRetreat, false);
	BB->SetValueAsBool(IFCommanderBBKeys::bInMeleeRange, false);
	BB->SetValueAsBool(IFCommanderBBKeys::bShouldUseLeapSlam, false);
	BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
}

void AIFCommanderAIController::StartStrategicTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	if (World->GetTimerManager().IsTimerActive(StrategicDecisionTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		StrategicDecisionTimerHandle,
		this,
		&AIFCommanderAIController::TickStrategicDecision,
		FMath::Max(StrategicDecisionIntervalSeconds, 0.5f),
		true,
		0.35f);
}

void AIFCommanderAIController::StopStrategicTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StrategicDecisionTimerHandle);
		World->GetTimerManager().ClearTimer(EmergencyReevalTimerHandle);
		World->GetTimerManager().ClearTimer(EconomyReevalTimerHandle);
	}
}

void AIFCommanderAIController::BindStrategicEvents()
{
	UnbindStrategicEvents();

	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS))
	{
		return;
	}

	for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const Territory = TerrWeak.Get();
		if (!IsValid(Territory))
		{
			continue;
		}

		Territory->OnTerritoryOwnershipChanged.AddUniqueDynamic(
			this, &AIFCommanderAIController::HandleTerritoryOwnershipChanged);
		Territory->OnCaptureProgressChanged.AddUniqueDynamic(
			this, &AIFCommanderAIController::HandleTerritoryCaptureProgressChanged);
		BoundTerritories.Add(Territory);

		if (Territory->GetGenericTeamId().GetId() == IFTeamIds::TeamB)
		{
			if (AIFStructure* const Keep = Territory->GetActiveKeep(); IsValid(Keep) && Keep->IsStructureAlive())
			{
				if (UIFHealthComponent* const KeepHP = Keep->GetHealthComponent())
				{
					KeepHP->OnDamaged.AddUniqueDynamic(this, &AIFCommanderAIController::HandleKeepDamaged);
					BoundKeepHealthComponents.Add(KeepHP);
				}
			}
		}
	}

	if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
	{
		WorkerSubsystem->OnGatherNodeDepleted.AddUniqueDynamic(this, &AIFCommanderAIController::HandleGatherNodeDepleted);
		WorkerSubsystem->OnWorkerBecameIdle.AddUniqueDynamic(this, &AIFCommanderAIController::HandleWorkerBecameIdle);
		WorkerSubsystem->OnWorkerDiedEvent.AddUniqueDynamic(this, &AIFCommanderAIController::HandleWorkerDiedEvent);
		WorkerSubsystem->OnWorkerAssignmentFailed.AddUniqueDynamic(this, &AIFCommanderAIController::HandleWorkerAssignmentFailed);
		bBoundEconomySubsystems = true;
	}

	if (UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>())
	{
		RecruitSubsystem->OnUnitRecruited.AddUniqueDynamic(this, &AIFCommanderAIController::HandleUnitRecruited);
		bBoundEconomySubsystems = true;
	}
}

void AIFCommanderAIController::UnbindStrategicEvents()
{
	if (bBoundEconomySubsystems)
	{
		if (const UWorld* const World = GetWorld())
		{
			if (UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
			{
				WorkerSubsystem->OnGatherNodeDepleted.RemoveDynamic(this, &AIFCommanderAIController::HandleGatherNodeDepleted);
				WorkerSubsystem->OnWorkerBecameIdle.RemoveDynamic(this, &AIFCommanderAIController::HandleWorkerBecameIdle);
				WorkerSubsystem->OnWorkerDiedEvent.RemoveDynamic(this, &AIFCommanderAIController::HandleWorkerDiedEvent);
				WorkerSubsystem->OnWorkerAssignmentFailed.RemoveDynamic(this, &AIFCommanderAIController::HandleWorkerAssignmentFailed);
			}
			if (UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>())
			{
				RecruitSubsystem->OnUnitRecruited.RemoveDynamic(this, &AIFCommanderAIController::HandleUnitRecruited);
			}
		}
		bBoundEconomySubsystems = false;
	}
	for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : BoundTerritories)
	{
		if (AIFTerritory* const Territory = TerrWeak.Get())
		{
			Territory->OnTerritoryOwnershipChanged.RemoveDynamic(
				this, &AIFCommanderAIController::HandleTerritoryOwnershipChanged);
			Territory->OnCaptureProgressChanged.RemoveDynamic(
				this, &AIFCommanderAIController::HandleTerritoryCaptureProgressChanged);
		}
	}
	BoundTerritories.Reset();

	for (const TWeakObjectPtr<UIFHealthComponent>& HealthWeak : BoundKeepHealthComponents)
	{
		if (UIFHealthComponent* const KeepHP = HealthWeak.Get())
		{
			KeepHP->OnDamaged.RemoveDynamic(this, &AIFCommanderAIController::HandleKeepDamaged);
		}
	}
	BoundKeepHealthComponents.Reset();
}

void AIFCommanderAIController::HandleKeepDamaged(AActor*, float DamageAmount)
{
	if (DamageAmount <= 0.f)
	{
		return;
	}
	RequestEmergencyReevaluation();
}

void AIFCommanderAIController::HandleTerritoryOwnershipChanged(
	AIFTerritory* Territory,
	uint8 PreviousTeamId,
	uint8 NewTeamId)
{
	if (PreviousTeamId == IFTeamIds::TeamB || NewTeamId == IFTeamIds::TeamB)
	{
		BindStrategicEvents();
		RequestEmergencyReevaluation();
	}
	else if (IsValid(Territory) && CurrentPlan.TargetTerritory.Get() == Territory)
	{
		RequestEmergencyReevaluation();
	}
}

void AIFCommanderAIController::HandleTerritoryCaptureProgressChanged(
	AIFTerritory* Territory,
	EIFTerritoryCaptureState NewState,
	uint8 CapturingTeamId,
	float)
{
	if (!IsValid(Territory) || Territory->GetGenericTeamId().GetId() != IFTeamIds::TeamB)
	{
		return;
	}

	if ((NewState == EIFTerritoryCaptureState::Capturing || NewState == EIFTerritoryCaptureState::Contested)
		&& CapturingTeamId == IFTeamIds::TeamA)
	{
		RequestEmergencyReevaluation();
	}
}

void AIFCommanderAIController::HandleGatherNodeDepleted(
	UIFGatherNodeComponent*,
	EIFResourceType ResourceType,
	FVector)
{
	UE_LOG(LogIronField, Log, TEXT("[IF-Commander-Econ] Resource node depleted (%s) — scheduling economic re-evaluation."),
		FIFCommanderEconomyEvaluator::ResourceTypeToString(ResourceType));
	RequestEconomyReevaluation();
}

void AIFCommanderAIController::HandleWorkerBecameIdle(AIFWorker*, uint8 TeamId)
{
	if (TeamId == IFTeamIds::TeamB)
	{
		RequestEconomyReevaluation();
	}
}

void AIFCommanderAIController::HandleWorkerDiedEvent(AIFWorker*, uint8 TeamId)
{
	if (TeamId == IFTeamIds::TeamB)
	{
		RequestEconomyReevaluation();
	}
}

void AIFCommanderAIController::HandleWorkerAssignmentFailed(AIFWorker*, uint8 TeamId, UIFGatherNodeComponent*)
{
	if (TeamId == IFTeamIds::TeamB)
	{
		RequestEconomyReevaluation();
	}
}

void AIFCommanderAIController::HandleUnitRecruited(
	uint8 TeamId,
	EIFRecruitUnitType UnitType,
	AIFBaseCharacter* SpawnedUnit)
{
	if (TeamId != IFTeamIds::TeamB || !IsValid(SpawnedUnit))
	{
		return;
	}

	if (UnitType == EIFRecruitUnitType::CombatUnit)
	{
		if (AIFUnitCharacter* const NewUnit = Cast<AIFUnitCharacter>(SpawnedUnit))
		{
			if (const UWorld* const World = GetWorld())
			{
				if (UIFFormationSubsystem* const FormationSubsystem = World->GetSubsystem<UIFFormationSubsystem>())
				{
					if (MainGroupId != INDEX_NONE && FormationSubsystem->HasOrderGroup(MainGroupId))
					{
						if (FormationSubsystem->AddUnitToOrderGroup(MainGroupId, NewUnit))
						{
							UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Recruited unit %s joined persistent MainGroup #%d."),
								*GetNameSafe(NewUnit), MainGroupId);
						}
					}
					else
					{
						RequestEmergencyReevaluation();
					}
				}
			}
		}
	}
	else if (UnitType == EIFRecruitUnitType::Worker)
	{
		RequestEconomyReevaluation();
	}
}

void AIFCommanderAIController::RequestEconomyReevaluation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	const double Elapsed = Now - LastEconomyEvalTimeSeconds;
	if (Elapsed >= static_cast<double>(EmergencyReevalMinIntervalSeconds))
	{
		World->GetTimerManager().ClearTimer(EconomyReevalTimerHandle);
		LastEconomyEvalTimeSeconds = Now;
		if (UIFFormationSubsystem* const FormationSubsystem = World->GetSubsystem<UIFFormationSubsystem>())
		{
			FIFCommanderBattlefieldSnapshot MilitarySnapshot;
			BuildBattlefieldSnapshot(*FormationSubsystem, MilitarySnapshot);
			EvaluateAndExecuteEconomy(MilitarySnapshot);
		}
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(EconomyReevalTimerHandle))
	{
		const float Delay = FMath::Max(0.10f, static_cast<float>(EmergencyReevalMinIntervalSeconds - Elapsed));
		World->GetTimerManager().SetTimer(
			EconomyReevalTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				UWorld* const W = GetWorld();
				if (!IsValid(W))
				{
					return;
				}
				LastEconomyEvalTimeSeconds = W->GetTimeSeconds();
				if (UIFFormationSubsystem* const FormationSubsystem = W->GetSubsystem<UIFFormationSubsystem>())
				{
					FIFCommanderBattlefieldSnapshot MilitarySnapshot;
					BuildBattlefieldSnapshot(*FormationSubsystem, MilitarySnapshot);
					EvaluateAndExecuteEconomy(MilitarySnapshot);
				}
			}),
			Delay,
			false);
	}
}

void AIFCommanderAIController::RequestEmergencyReevaluation()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	const double Elapsed = Now - LastEmergencyEvalTimeSeconds;
	if (Elapsed >= static_cast<double>(EmergencyReevalMinIntervalSeconds))
	{
		World->GetTimerManager().ClearTimer(EmergencyReevalTimerHandle);
		LastEmergencyEvalTimeSeconds = Now;
		EvaluateAndExecuteStrategy(true);
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(EmergencyReevalTimerHandle))
	{
		const float Delay = FMath::Max(0.05f, static_cast<float>(EmergencyReevalMinIntervalSeconds - Elapsed));
		World->GetTimerManager().SetTimer(
			EmergencyReevalTimerHandle,
			FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (const UWorld* const W = GetWorld())
				{
					LastEmergencyEvalTimeSeconds = W->GetTimeSeconds();
				}
				EvaluateAndExecuteStrategy(true);
			}),
			Delay,
			false);
	}
}

FIFCommanderStrategyConfig AIFCommanderAIController::BuildStrategyConfig() const
{
	FIFCommanderStrategyConfig Config;
	Config.OpeningDefensiveDurationSeconds = OpeningDefensiveDurationSeconds;
	Config.MinPlanCommitSeconds = MinPlanCommitSeconds;
	Config.ThreatEngageRadiusCm = ThreatEngageRadiusCm;
	Config.KeepDefenseAlertRadiusCm = KeepDefenseAlertRadiusCm;
	Config.KeepRecentDamageWindowSeconds = KeepRecentDamageWindowSeconds;
	return Config;
}

void AIFCommanderAIController::BuildBattlefieldSnapshot(
	UIFFormationSubsystem& FormationSubsystem,
	FIFCommanderBattlefieldSnapshot& OutSnapshot) const
{
	OutSnapshot = FIFCommanderBattlefieldSnapshot();

	const UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	OutSnapshot.WorldTimeSeconds = World->GetTimeSeconds();
	OutSnapshot.bInOpeningPhase = OpeningDefensiveDurationSeconds > 0.f
		&& MatchStartTimeSeconds >= 0.0
		&& (OutSnapshot.WorldTimeSeconds - MatchStartTimeSeconds) < static_cast<double>(OpeningDefensiveDurationSeconds);

	const AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	OutSnapshot.bCommanderAlive = IsValid(Commander) && Commander->IsAlive();
	if (OutSnapshot.bCommanderAlive)
	{
		OutSnapshot.CommanderLocation = Commander->GetActorLocation();
		if (const UBlackboardComponent* const BB = GetBlackboardComponent(); IsValid(BB))
		{
			OutSnapshot.bCommanderRetreating = BB->GetValueAsBool(IFCommanderBBKeys::bShouldRetreat);
		}
	}

	// Gather alive TeamB units and TeamA combatants (explicitly excluding civilian workers).
	for (TActorIterator<AIFBaseCharacter> It(World); It; ++It)
	{
		AIFBaseCharacter* const Char = *It;
		if (!IsValid(Char) || Char->IsDead())
		{
			continue;
		}

		const uint8 TeamId = Char->GetGenericTeamId().GetId();
		if (TeamId == IFTeamIds::TeamB)
		{
			if (AIFUnitCharacter* const Unit = Cast<AIFUnitCharacter>(Char))
			{
				OutSnapshot.AliveFriendlyUnits.Add(Unit);
			}
		}
		else if (TeamId == IFTeamIds::TeamA)
		{
			if (!Char->IsA<AIFWorker>())
			{
				OutSnapshot.AliveEnemyCombatants.Add(Char);
			}
		}
	}

	// Army centroid and cohesion spread.
	if (!OutSnapshot.AliveFriendlyUnits.IsEmpty())
	{
		FVector Sum = FVector::ZeroVector;
		for (const AIFUnitCharacter* const Unit : OutSnapshot.AliveFriendlyUnits)
		{
			Sum += Unit->GetActorLocation();
		}
		OutSnapshot.ArmyCentroid = Sum / static_cast<float>(OutSnapshot.AliveFriendlyUnits.Num());

		float SpreadSum = 0.f;
		for (const AIFUnitCharacter* const Unit : OutSnapshot.AliveFriendlyUnits)
		{
			SpreadSum += FVector::Dist2D(Unit->GetActorLocation(), OutSnapshot.ArmyCentroid);
		}
		OutSnapshot.ArmyAverageSpreadCm = SpreadSum / static_cast<float>(OutSnapshot.AliveFriendlyUnits.Num());
	}
	else if (OutSnapshot.bCommanderAlive)
	{
		OutSnapshot.ArmyCentroid = OutSnapshot.CommanderLocation;
	}

	OutSnapshot.bHasMainGroup = (MainGroupId != INDEX_NONE) && FormationSubsystem.HasOrderGroup(MainGroupId);
	if (OutSnapshot.bHasMainGroup)
	{
		OutSnapshot.MainGroupMarchState = FormationSubsystem.GetGroupMarchState(MainGroupId);
		OutSnapshot.MainGroupOrderType = FormationSubsystem.GetGroupOrderType(MainGroupId);
	}

	const FVector RefLocation = !OutSnapshot.AliveFriendlyUnits.IsEmpty()
		? OutSnapshot.ArmyCentroid
		: OutSnapshot.CommanderLocation;

	// Evaluate territories: Keep defense, non-Keep territory defense, neutral expansion, and TeamA Keeps.
	if (const AIFGameState* const GS = World->GetGameState<AIFGameState>(); IsValid(GS))
	{
		float BestPrimaryKeepDistSq = TNumericLimits<float>::Max();
		float BestNeutralScore = -TNumericLimits<float>::Max();
		float BestUnfortifiedDistSq = TNumericLimits<float>::Max();
		float BestEnemyKeepDistSq = TNumericLimits<float>::Max();
		float BestKeepInvaderDistSq = TNumericLimits<float>::Max();
		float BestTerrInvaderDistSq = TNumericLimits<float>::Max();

		TArray<UIFGatherNodeComponent*> RegisteredNodesForExpansion;
		if (const UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>())
		{
			WorkerSubsystem->GetRegisteredGatherNodes(RegisteredNodesForExpansion);
		}

		for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
		{
			AIFTerritory* const Territory = TerrWeak.Get();
			if (!IsValid(Territory))
			{
				continue;
			}

			const uint8 OwnerId = Territory->GetGenericTeamId().GetId();
			const float DistSq = FVector::DistSquared2D(RefLocation, Territory->GetActorLocation());

			if (OwnerId == IFTeamIds::TeamB)
			{
				AIFStructure* const Keep = Territory->GetActiveKeep();
				const bool bHasStandingKeep = IsValid(Keep) && Keep->IsStructureAlive();
				const bool bFlagThreatened = IsTerritoryBeingCapturedByHostile(*Territory);

				if (bHasStandingKeep)
				{
					if (DistSq < BestPrimaryKeepDistSq)
					{
						BestPrimaryKeepDistSq = DistSq;
						OutSnapshot.PrimaryFriendlyKeepTerritory = Territory;
						OutSnapshot.PrimaryFriendlyKeep = Keep;
						if (const UIFHealthComponent* const KeepHP = Keep->GetHealthComponent())
						{
							OutSnapshot.FriendlyKeepHealthPercent = KeepHP->GetHealthPercent();
							OutSnapshot.SecondsSinceFriendlyKeepDamaged = KeepHP->GetTimeSinceLastDamage();
						}
					}

					const UIFHealthComponent* const KeepHP = Keep->GetHealthComponent();
					const bool bRecentlyDamaged = IsValid(KeepHP)
						&& KeepHP->GetTimeSinceLastDamage() <= KeepRecentDamageWindowSeconds;
					const FVector KeepAnchor = Keep->GetActorLocation();

					int32 LocalInvaders = 0;
					AIFBaseCharacter* LocalNearestInvader = nullptr;
					float LocalNearestDistSq = TNumericLimits<float>::Max();
					for (AIFBaseCharacter* const EnemyCombatant : OutSnapshot.AliveEnemyCombatants)
					{
						const FVector TeamALoc = EnemyCombatant->GetActorLocation();
						const float InvDistSq = FVector::DistSquared2D(KeepAnchor, TeamALoc);
						if (Territory->ContainsPoint2D(TeamALoc) || InvDistSq <= FMath::Square(KeepDefenseAlertRadiusCm))
						{
							++LocalInvaders;
							if (InvDistSq < LocalNearestDistSq)
							{
								LocalNearestDistSq = InvDistSq;
								LocalNearestInvader = EnemyCombatant;
							}
						}
					}

					if (bRecentlyDamaged || bFlagThreatened || LocalInvaders > 0)
					{
						OutSnapshot.ThreatenedKeepTerritory = Territory;
						OutSnapshot.bKeepRecentlyDamaged |= bRecentlyDamaged;
						OutSnapshot.bKeepFlagThreatened |= bFlagThreatened;
						OutSnapshot.KeepInvaderCount += LocalInvaders;
						if (IsValid(LocalNearestInvader) && LocalNearestDistSq < BestKeepInvaderDistSq)
						{
							BestKeepInvaderDistSq = LocalNearestDistSq;
							OutSnapshot.NearestKeepInvader = LocalNearestInvader;
						}
					}
				}
				else
				{
					const FVector FlagAnchor = Territory->GetFlagWorldLocation();
					int32 LocalInvaders = 0;
					AIFBaseCharacter* LocalNearestInvader = nullptr;
					float LocalNearestDistSq = TNumericLimits<float>::Max();
					for (AIFBaseCharacter* const EnemyCombatant : OutSnapshot.AliveEnemyCombatants)
					{
						const FVector TeamALoc = EnemyCombatant->GetActorLocation();
						if (Territory->ContainsPoint2D(TeamALoc))
						{
							++LocalInvaders;
							const float InvDistSq = FVector::DistSquared2D(FlagAnchor, TeamALoc);
							if (InvDistSq < LocalNearestDistSq)
							{
								LocalNearestDistSq = InvDistSq;
								LocalNearestInvader = EnemyCombatant;
							}
						}
					}

					if (bFlagThreatened || LocalInvaders > 0)
					{
						if (!OutSnapshot.ThreatenedNonKeepTerritory.IsValid() || bFlagThreatened)
						{
							OutSnapshot.ThreatenedNonKeepTerritory = Territory;
						}
						OutSnapshot.bNonKeepFlagThreatened |= bFlagThreatened;
						OutSnapshot.TerritoryInvaderCount += LocalInvaders;
						if (IsValid(LocalNearestInvader) && LocalNearestDistSq < BestTerrInvaderDistSq)
						{
							BestTerrInvaderDistSq = LocalNearestDistSq;
							OutSnapshot.NearestTerritoryInvader = LocalNearestInvader;
						}
					}
				}
			}
			else if (OwnerId == IFTeamIds::Neutral)
			{
				const float DistCm = FMath::Sqrt(DistSq);
				int32 LocalResourceValue = 0;
				const FVector TerrLoc = Territory->GetActorLocation();
				for (const UIFGatherNodeComponent* const Node : RegisteredNodesForExpansion)
				{
					const AActor* const NodeOwner = IsValid(Node) ? Node->GetOwner() : nullptr;
					if (!IsValid(NodeOwner) || !Node->IsDepletable())
					{
						continue;
					}
					const FVector NodeLoc = NodeOwner->GetActorLocation();
					if (Territory->ContainsPoint2D(NodeLoc) || FVector::DistSquared2D(TerrLoc, NodeLoc) <= FMath::Square(1400.f))
					{
						LocalResourceValue += Node->GetRemainingResourceAmount();
					}
				}
				const float ResourceBonus = FMath::Clamp(static_cast<float>(LocalResourceValue) / 500.f, 0.f, 0.45f);
				const float NeutralScore = ResourceBonus - (DistCm / 12000.f);
				if (NeutralScore > BestNeutralScore)
				{
					BestNeutralScore = NeutralScore;
					OutSnapshot.BestNeutralTerritory = Territory;
					OutSnapshot.BestNeutralDistCm = DistCm;
				}
			}
			else if (OwnerId == IFTeamIds::TeamA)
			{
				if (AIFStructure* const EnemyKeep = Territory->GetActiveKeep();
					IsValid(EnemyKeep) && EnemyKeep->IsStructureAlive())
				{
					const float KeepDistSq = FVector::DistSquared2D(RefLocation, EnemyKeep->GetActorLocation());
					if (KeepDistSq < BestEnemyKeepDistSq)
					{
						BestEnemyKeepDistSq = KeepDistSq;
						OutSnapshot.BestEnemyKeepTerritory = Territory;
						OutSnapshot.BestEnemyKeep = EnemyKeep;
						OutSnapshot.BestEnemyKeepDistCm = FMath::Sqrt(KeepDistSq);
					}
				}
				else if (DistSq < BestUnfortifiedDistSq)
				{
					BestUnfortifiedDistSq = DistSq;
					OutSnapshot.BestUnfortifiedEnemyTerritory = Territory;
					OutSnapshot.BestUnfortifiedEnemyDistCm = FMath::Sqrt(DistSq);
				}
			}
		}
	}

	// Strictly bounded local combat threat scan (never FLT_MAX).
	const float BoundedRadiusSq = FMath::Square(ThreatEngageRadiusCm);
	float BestThreatDistSq = BoundedRadiusSq;
	for (AIFBaseCharacter* const EnemyCombatant : OutSnapshot.AliveEnemyCombatants)
	{
		const FVector TeamALoc = EnemyCombatant->GetActorLocation();
		const float DistFromArmySq = FVector::DistSquared2D(RefLocation, TeamALoc);
		const float DistFromCommanderSq = OutSnapshot.bCommanderAlive
			? FVector::DistSquared2D(OutSnapshot.CommanderLocation, TeamALoc)
			: TNumericLimits<float>::Max();
		const float MinDistSq = FMath::Min(DistFromArmySq, DistFromCommanderSq);

		if (MinDistSq <= BoundedRadiusSq)
		{
			++OutSnapshot.LocalEnemyThreatCount;
			if (MinDistSq < BestThreatDistSq)
			{
				BestThreatDistSq = MinDistSq;
				OutSnapshot.NearestLocalEnemyThreat = EnemyCombatant;
				OutSnapshot.NearestLocalEnemyThreatDistCm = FMath::Sqrt(MinDistSq);
			}
		}
	}
}

bool AIFCommanderAIController::EnsureMainOrderGroup(
	UIFFormationSubsystem& FormationSubsystem,
	const TArray<AIFUnitCharacter*>& AliveFriendlyUnits,
	EIFTacticalFormationType DefaultFormation)
{
	if (AliveFriendlyUnits.IsEmpty())
	{
		MainGroupId = INDEX_NONE;
		LastDispatchedOrder.Reset();
		return false;
	}

	// Keep the existing persistent MainGroup intact across casualties;
	// UIFFormationSubsystem::PruneDeadMembersAndEmptyGroups() shrinks it in place.
	if (MainGroupId != INDEX_NONE && FormationSubsystem.HasOrderGroup(MainGroupId))
	{
		return true;
	}

	MainGroupId = FormationSubsystem.CreateOrderGroupForSelection(
		FGenericTeamId(IFTeamIds::TeamB),
		AliveFriendlyUnits,
		DefaultFormation);
	LastDispatchedOrder.Reset();
	return MainGroupId != INDEX_NONE;
}

AIFStructure* AIFCommanderAIController::FindBlockingStructureForMainGroup(
	const FVector& GroupCentroid,
	const FVector& GoalLocation,
	const AIFStructure* ExcludedStructure) const
{
	UWorld* const World = GetWorld();
	const APawn* const CommanderPawn = GetPawn();
	if (!IsValid(World) || !IsValid(CommanderPawn))
	{
		return nullptr;
	}

	return IFCommanderBreach::SelectBestBlockingStructure(
		*World,
		*CommanderPawn,
		*this,
		GroupCentroid,
		GoalLocation,
		ActiveBreachTarget.Get(),
		false,
		ExcludedStructure);
}

void AIFCommanderAIController::SyncCommanderBlackboardObjective(
	const FIFCommanderStrategicPlan& Plan,
	bool bPlanChanged)
{
	UBlackboardComponent* const BB = GetBlackboardComponent();
	const AIFCommanderCharacter* const Commander = Cast<AIFCommanderCharacter>(GetPawn());
	if (!IsValid(BB) || !IsValid(Commander) || Commander->IsDead())
	{
		return;
	}

	if (!Plan.IsValidPlan())
	{
		BB->ClearValue(IFCommanderBBKeys::StrategicObjectiveLocation);
		bHasBlackboardObjective = false;
		return;
	}

	const FVector NewObjectiveLoc = Plan.ObjectiveLocation;
	const bool bLocationShifted = !bHasBlackboardObjective
		|| FVector::DistSquared2D(LastBlackboardObjectiveLocation, NewObjectiveLoc) > FMath::Square(250.f);

	if (bPlanChanged || bLocationShifted)
	{
		BB->SetValueAsVector(IFCommanderBBKeys::StrategicObjectiveLocation, NewObjectiveLoc);
		LastBlackboardObjectiveLocation = NewObjectiveLoc;
		bHasBlackboardObjective = true;

		// Cancel stale strategic MoveTo immediately if Commander is walking without a higher-priority task.
		const bool bBusyWithHigherPriority = BB->GetValueAsBool(IFCommanderBBKeys::bShouldRetreat)
			|| IsValid(BB->GetValueAsObject(IFCommanderBBKeys::CombatTarget))
			|| IsValid(BB->GetValueAsObject(IFCommanderBBKeys::BlockingStructure));
		if (!bBusyWithHigherPriority && GetMoveStatus() == EPathFollowingStatus::Moving)
		{
			StopMovement();
		}
	}
}

void AIFCommanderAIController::DispatchGroupAttackIfNeeded(
	UIFFormationSubsystem& FormationSubsystem,
	const FIFCommanderBattlefieldSnapshot& Snapshot,
	AActor* TargetActor,
	EIFTacticalFormationType Formation,
	bool bIsBreachRecovery)
{
	if (!IsValid(TargetActor) || !EnsureMainOrderGroup(FormationSubsystem, Snapshot.AliveFriendlyUnits, Formation))
	{
		return;
	}

	const EIFFormationMarchState LiveMarchState = FormationSubsystem.GetGroupMarchState(MainGroupId);
	const EIFFormationOrderType LiveOrderType = FormationSubsystem.GetGroupOrderType(MainGroupId);
	const EIFFormationOrderType ExpectedOrderType = Cast<AIFStructure>(TargetActor)
		? EIFFormationOrderType::AttackStructure
		: EIFFormationOrderType::AttackTarget;

	const bool bAlreadyExecutingSame = LastDispatchedOrder.bHasOrder
		&& LastDispatchedOrder.PlanType == CurrentPlan.Type
		&& LastDispatchedOrder.TargetActor.Get() == TargetActor
		&& LastDispatchedOrder.Formation == Formation
		&& LastDispatchedOrder.bIsBreachRecovery == bIsBreachRecovery
		&& LiveMarchState != EIFFormationMarchState::Blocked
		&& LiveOrderType != EIFFormationOrderType::Hold;

	if (bAlreadyExecutingSame)
	{
		return;
	}

	if (FormationSubsystem.IssueGroupAttackOrder(MainGroupId, TargetActor, Formation))
	{
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] MainForce (%d units) -> %s%s [%s] (Formation=%d)."),
			Snapshot.AliveFriendlyUnits.Num(),
			FIFCommanderStrategicEvaluator::PlanToString(CurrentPlan.Type),
			bIsBreachRecovery ? TEXT(" [Breach]") : TEXT(""),
			*GetNameSafe(TargetActor),
			static_cast<int32>(Formation));

		LastDispatchedOrder.PlanType = CurrentPlan.Type;
		LastDispatchedOrder.OrderType = ExpectedOrderType;
		LastDispatchedOrder.TargetActor = TargetActor;
		LastDispatchedOrder.Destination = TargetActor->GetActorLocation();
		LastDispatchedOrder.Formation = Formation;
		LastDispatchedOrder.bIsBreachRecovery = bIsBreachRecovery;
		LastDispatchedOrder.bHasOrder = true;
		bBlockedFallbackActive = false;
	}
}

void AIFCommanderAIController::DispatchGroupMoveIfNeeded(
	UIFFormationSubsystem& FormationSubsystem,
	const FIFCommanderBattlefieldSnapshot& Snapshot,
	const FVector& Destination,
	const FVector& ForwardDir,
	EIFTacticalFormationType Formation)
{
	if (!EnsureMainOrderGroup(FormationSubsystem, Snapshot.AliveFriendlyUnits, Formation))
	{
		return;
	}

	const EIFFormationMarchState LiveMarchState = FormationSubsystem.GetGroupMarchState(MainGroupId);
	const EIFFormationOrderType LiveOrderType = FormationSubsystem.GetGroupOrderType(MainGroupId);
	const bool bAlreadyArrivedAndHolding = (LiveOrderType == EIFFormationOrderType::Hold)
		&& FVector::DistSquared2D(Snapshot.ArmyCentroid, Destination) <= FMath::Square(320.f);

	const bool bAlreadyExecutingSame = LastDispatchedOrder.bHasOrder
		&& LastDispatchedOrder.PlanType == CurrentPlan.Type
		&& LastDispatchedOrder.OrderType == EIFFormationOrderType::Move
		&& !LastDispatchedOrder.bIsBreachRecovery
		&& LastDispatchedOrder.Formation == Formation
		&& FVector::DistSquared2D(LastDispatchedOrder.Destination, Destination) <= FMath::Square(250.f)
		&& LiveMarchState != EIFFormationMarchState::Blocked
		&& (LiveOrderType == EIFFormationOrderType::Move || bAlreadyArrivedAndHolding);

	if (bAlreadyExecutingSame)
	{
		return;
	}

	FVector OutCenter = Destination;
	const FVector SafeForward = ForwardDir.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : ForwardDir.GetSafeNormal2D();
	if (FormationSubsystem.IssueGroupMoveOrder(MainGroupId, Destination, Destination, false, SafeForward, Formation, OutCenter))
	{
		const EIFFormationMarchState PostState = FormationSubsystem.GetGroupMarchState(MainGroupId);
		if (PostState == EIFFormationMarchState::Blocked)
		{
			// Do not record a blocked Move as healthy; allow breach/fallback logic to recover cleanly.
			LastDispatchedOrder.bHasOrder = false;
			return;
		}

		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] MainForce (%d units) -> %s @ %s (Formation=%d)."),
			Snapshot.AliveFriendlyUnits.Num(),
			FIFCommanderStrategicEvaluator::PlanToString(CurrentPlan.Type),
			*Destination.ToCompactString(),
			static_cast<int32>(Formation));

		LastDispatchedOrder.PlanType = CurrentPlan.Type;
		LastDispatchedOrder.OrderType = EIFFormationOrderType::Move;
		LastDispatchedOrder.TargetActor.Reset();
		LastDispatchedOrder.Destination = Destination;
		LastDispatchedOrder.Formation = Formation;
		LastDispatchedOrder.bIsBreachRecovery = false;
		LastDispatchedOrder.bHasOrder = true;
		bBlockedFallbackActive = false;
	}
}

void AIFCommanderAIController::DispatchGroupHoldIfNeeded(
	UIFFormationSubsystem& FormationSubsystem,
	const FIFCommanderBattlefieldSnapshot& Snapshot)
{
	if (!EnsureMainOrderGroup(FormationSubsystem, Snapshot.AliveFriendlyUnits, EIFTacticalFormationType::Line))
	{
		return;
	}

	if (LastDispatchedOrder.bHasOrder
		&& LastDispatchedOrder.OrderType == EIFFormationOrderType::Hold
		&& FormationSubsystem.GetGroupOrderType(MainGroupId) == EIFFormationOrderType::Hold)
	{
		return;
	}

	if (FormationSubsystem.IssueGroupHoldOrder(MainGroupId))
	{
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] MainForce (%d units) -> Hold (fallback for %s)."),
			Snapshot.AliveFriendlyUnits.Num(),
			FIFCommanderStrategicEvaluator::PlanToString(CurrentPlan.Type));

		LastDispatchedOrder.PlanType = CurrentPlan.Type;
		LastDispatchedOrder.OrderType = EIFFormationOrderType::Hold;
		LastDispatchedOrder.TargetActor.Reset();
		LastDispatchedOrder.Destination = Snapshot.ArmyCentroid;
		LastDispatchedOrder.Formation = EIFTacticalFormationType::Line;
		LastDispatchedOrder.bIsBreachRecovery = false;
		LastDispatchedOrder.bHasOrder = true;
	}
}

void AIFCommanderAIController::ExecuteCurrentPlan(
	UIFFormationSubsystem& FormationSubsystem,
	const FIFCommanderBattlefieldSnapshot& Snapshot)
{
	if (!CurrentPlan.IsValidPlan() || Snapshot.AliveFriendlyUnits.IsEmpty())
	{
		return;
	}

	const FVector GoalLoc = CurrentPlan.ObjectiveLocation;
	const AIFStructure* const ExcludedKeep = (CurrentPlan.Type == EIFCommanderStrategicPlan::AttackKeep)
		? Cast<AIFStructure>(CurrentPlan.TargetActor.Get())
		: nullptr;

	// Check for blocking walls/gates before or during Blocked march recovery without discarding CurrentPlan.
	AIFStructure* BlockingWall = FindBlockingStructureForMainGroup(Snapshot.ArmyCentroid, GoalLoc, ExcludedKeep);
	if (IsValid(BlockingWall))
	{
		ActiveBreachTarget = BlockingWall;
		DispatchGroupAttackIfNeeded(
			FormationSubsystem,
			Snapshot,
			BlockingWall,
			EIFTacticalFormationType::Square,
			true);
		return;
	}
	ActiveBreachTarget.Reset();

	// If the group is Blocked with no breachable enemy structure, avoid repeatedly issuing the same blocked order.
	if (Snapshot.bHasMainGroup && Snapshot.MainGroupMarchState == EIFFormationMarchState::Blocked)
	{
		if (!bBlockedFallbackActive)
		{
			bBlockedFallbackActive = true;
			DispatchGroupHoldIfNeeded(FormationSubsystem, Snapshot);
		}
		return;
	}

	switch (CurrentPlan.Type)
	{
	case EIFCommanderStrategicPlan::DefendKeep:
	{
		const EIFTacticalFormationType Formation = (Snapshot.KeepInvaderCount >= 4)
			? EIFTacticalFormationType::Square
			: EIFTacticalFormationType::Line;
		if (AActor* const Target = CurrentPlan.TargetActor.Get(); IsValid(Target))
		{
			DispatchGroupAttackIfNeeded(FormationSubsystem, Snapshot, Target, Formation, false);
		}
		else
		{
			DispatchGroupMoveIfNeeded(
				FormationSubsystem, Snapshot, GoalLoc, GoalLoc - Snapshot.ArmyCentroid, Formation);
		}
		break;
	}

	case EIFCommanderStrategicPlan::DefendTerritory:
	{
		const EIFTacticalFormationType Formation = (Snapshot.TerritoryInvaderCount >= 4)
			? EIFTacticalFormationType::Square
			: EIFTacticalFormationType::Line;
		if (AActor* const Target = CurrentPlan.TargetActor.Get(); IsValid(Target))
		{
			DispatchGroupAttackIfNeeded(FormationSubsystem, Snapshot, Target, Formation, false);
		}
		else
		{
			DispatchGroupMoveIfNeeded(
				FormationSubsystem, Snapshot, GoalLoc, GoalLoc - Snapshot.ArmyCentroid, Formation);
		}
		break;
	}

	case EIFCommanderStrategicPlan::Regroup:
	{
		FVector ForwardDir = (FVector::ZeroVector - GoalLoc).GetSafeNormal2D();
		if (ForwardDir.IsNearlyZero())
		{
			ForwardDir = FVector(-1.f, 0.f, 0.f);
		}
		DispatchGroupMoveIfNeeded(
			FormationSubsystem, Snapshot, GoalLoc, ForwardDir, EIFTacticalFormationType::Line);
		break;
	}

	case EIFCommanderStrategicPlan::CaptureTerritory:
	{
		const bool bCloseToFlag = FVector::DistSquared2D(Snapshot.ArmyCentroid, GoalLoc) <= FMath::Square(450.f);
		DispatchGroupMoveIfNeeded(
			FormationSubsystem,
			Snapshot,
			GoalLoc,
			GoalLoc - Snapshot.ArmyCentroid,
			bCloseToFlag ? EIFTacticalFormationType::Circle : EIFTacticalFormationType::Line);
		break;
	}

	case EIFCommanderStrategicPlan::EngageArmy:
	{
		if (AActor* const Target = CurrentPlan.TargetActor.Get(); IsValid(Target))
		{
			DispatchGroupAttackIfNeeded(
				FormationSubsystem, Snapshot, Target, EIFTacticalFormationType::Line, false);
		}
		break;
	}

	case EIFCommanderStrategicPlan::AttackKeep:
	{
		if (AActor* const KeepTarget = CurrentPlan.TargetActor.Get(); IsValid(KeepTarget))
		{
			DispatchGroupAttackIfNeeded(
				FormationSubsystem, Snapshot, KeepTarget, EIFTacticalFormationType::Square, false);
		}
		break;
	}

	default:
		break;
	}
}

void AIFCommanderAIController::TickStrategicDecision()
{
	EvaluateAndExecuteStrategy(false);
}

void AIFCommanderAIController::EvaluateAndExecuteStrategy(bool bEmergencyTriggered)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	UIFFormationSubsystem* const FormationSubsystem = World->GetSubsystem<UIFFormationSubsystem>();
	if (!IsValid(FormationSubsystem))
	{
		return;
	}

	FIFCommanderBattlefieldSnapshot Snapshot;
	BuildBattlefieldSnapshot(*FormationSubsystem, Snapshot);

	const FIFCommanderStrategyConfig Config = BuildStrategyConfig();
	Snapshot.EconomicExpansionBonus = CachedEconomicExpansionBonus;
	const FIFCommanderStrategicPlan PreviousPlan = CurrentPlan;
	CurrentPlan = FIFCommanderStrategicEvaluator::Evaluate(Snapshot, PreviousPlan, Config, bEmergencyTriggered);

	const bool bPlanChanged = !PreviousPlan.MatchesObjective(CurrentPlan);
	if (bPlanChanged && CurrentPlan.IsValidPlan())
	{
		bBlockedFallbackActive = false;
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Plan -> %s (Score=%.2f, Units=%d, LocalThreats=%d)."),
			FIFCommanderStrategicEvaluator::PlanToString(CurrentPlan.Type),
			CurrentPlan.Score,
			Snapshot.AliveFriendlyUnits.Num(),
			Snapshot.LocalEnemyThreatCount);
	}

	SyncCommanderBlackboardObjective(CurrentPlan, bPlanChanged);

	if (!Snapshot.AliveFriendlyUnits.IsEmpty())
	{
		ExecuteCurrentPlan(*FormationSubsystem, Snapshot);
	}
	else
	{
		MainGroupId = INDEX_NONE;
		LastDispatchedOrder.Reset();
		ActiveBreachTarget.Reset();
	}

	EvaluateAndExecuteEconomy(Snapshot);
}

void AIFCommanderAIController::BuildEconomySnapshot(
	const FIFCommanderBattlefieldSnapshot& MilitarySnapshot,
	FIFCommanderEconomySnapshot& OutSnapshot) const
{
	OutSnapshot = FIFCommanderEconomySnapshot();

	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const UIFEconomySubsystem* const Economy = World->GetSubsystem<UIFEconomySubsystem>();
	const UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>();
	const UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>();
	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ANavigationData* const NavData = IsValid(NavSys) ? NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;

	if (IsValid(Economy))
	{
		OutSnapshot.Balances = Economy->GetTeamBalances(IFTeamIds::TeamB);
		OutSnapshot.GoldMineCost = Economy->ResolveStructureCost(EIFStructureType::GoldMine);
		OutSnapshot.BarracksCost = Economy->ResolveStructureCost(EIFStructureType::Barracks);
		OutSnapshot.GoldMineWoodCost = OutSnapshot.GoldMineCost.Wood;
	}
	OutSnapshot.bFoodHasActiveDependency = false;

	OutSnapshot.AliveFriendlyUnits = MilitarySnapshot.AliveFriendlyUnits.Num();
	OutSnapshot.AliveEnemyCombatants = MilitarySnapshot.AliveEnemyCombatants.Num();
	OutSnapshot.bUnderMilitaryEmergency = FIFCommanderStrategicEvaluator::IsEmergencyPlan(CurrentPlan.Type);
	OutSnapshot.PrimaryKeepTerritory = MilitarySnapshot.PrimaryFriendlyKeepTerritory;
	OutSnapshot.PrimaryKeep = MilitarySnapshot.PrimaryFriendlyKeep;
	OutSnapshot.bHasStandingKeep = OutSnapshot.PrimaryKeep.IsValid() && OutSnapshot.PrimaryKeep->IsStructureAlive();

	if (OutSnapshot.bHasStandingKeep)
	{
		OutSnapshot.KeepLocation = OutSnapshot.PrimaryKeep->GetActorLocation();
		FVector ForwardDir = (FVector::ZeroVector - OutSnapshot.KeepLocation).GetSafeNormal2D();
		if (ForwardDir.IsNearlyZero())
		{
			ForwardDir = FVector(-1.f, 0.f, 0.f);
		}
		OutSnapshot.KeepRallyPoint = OutSnapshot.KeepLocation + ForwardDir * 440.f;
	}

	if (IsValid(RecruitSubsystem))
	{
		OutSnapshot.QueuedWorkers = RecruitSubsystem->GetQueuedCount(IFTeamIds::TeamB, EIFRecruitUnitType::Worker);
		OutSnapshot.QueuedCombatUnits = RecruitSubsystem->GetQueuedCount(IFTeamIds::TeamB, EIFRecruitUnitType::CombatUnit);
		OutSnapshot.WorkerRecruitGoldCost = RecruitSubsystem->GetRecruitCostGold(EIFRecruitUnitType::Worker);
		OutSnapshot.CombatUnitRecruitGoldCost = RecruitSubsystem->GetRecruitCostGold(EIFRecruitUnitType::CombatUnit);
	}

	for (TActorIterator<AIFStructure> It(World); It; ++It)
	{
		AIFStructure* const Struct = *It;
		if (!IsValid(Struct) || !Struct->IsStructureAlive() || Struct->GetGenericTeamId().GetId() != IFTeamIds::TeamB)
		{
			continue;
		}
		switch (Struct->GetStructureType())
		{
		case EIFStructureType::GoldMine:
			++OutSnapshot.FriendlyGoldMineCount;
			break;
		case EIFStructureType::Farm:
			++OutSnapshot.FriendlyFarmCount;
			break;
		case EIFStructureType::Barracks:
			++OutSnapshot.FriendlyBarracksCount;
			if (!OutSnapshot.PrimaryBarracks.IsValid())
			{
				OutSnapshot.PrimaryBarracks = Struct;
			}
			break;
		default:
			break;
		}
	}

	const FIFCommanderEconomyConfig EconConfig;
	if (IsValid(WorkerSubsystem))
	{
		WorkerSubsystem->GetTeamWorkers(IFTeamIds::TeamB, OutSnapshot.AliveFriendlyWorkers);
		for (AIFWorker* const Worker : OutSnapshot.AliveFriendlyWorkers)
		{
			const EIFWorkerState State = WorkerSubsystem->GetWorkerState(Worker);
			UIFGatherNodeComponent* const AssignedNode = WorkerSubsystem->GetWorkerAssignedNode(Worker);

			if (State == EIFWorkerState::Idle || State == EIFWorkerState::HoldIdle || !IsValid(AssignedNode))
			{
				if (State == EIFWorkerState::Idle || State == EIFWorkerState::HoldIdle)
				{
					OutSnapshot.IdleWorkers.Add(Worker);
				}
				continue;
			}

			const int32 TypeIdx = FIFCommanderEconomyEvaluator::ResourceTypeToIndex(AssignedNode->GetResourceType());
			++OutSnapshot.AssignedCountByType[TypeIdx];

			const AActor* const NodeOwner = AssignedNode->GetOwner();
			if (IsValid(NodeOwner)
				&& (!AssignedNode->IsAvailableForTeam(IFTeamIds::TeamB)
					|| IsLocationOrRouteUnsafe(OutSnapshot.KeepLocation, NodeOwner->GetActorLocation(), MilitarySnapshot.AliveEnemyCombatants, EconConfig.WorkerDangerRadiusCm)))
			{
				OutSnapshot.UnsafeAssignedWorkers.Add(Worker);
			}
		}

		TArray<UIFGatherNodeComponent*> AllNodes;
		WorkerSubsystem->GetRegisteredGatherNodes(AllNodes);
		for (UIFGatherNodeComponent* const Node : AllNodes)
		{
			if (!IsValid(Node) || !Node->IsAvailableForTeam(IFTeamIds::TeamB))
			{
				continue;
			}

			const AActor* const NodeOwner = Node->GetOwner();
			if (!IsValid(NodeOwner))
			{
				continue;
			}

			FIFCommanderNodeOpportunity Opp;
			Opp.Node = Node;
			Opp.ResourceType = Node->GetResourceType();
			Opp.Location = NodeOwner->GetActorLocation();
			Opp.bIsStructureNode = (Cast<AIFStructure>(NodeOwner) != nullptr);
			Opp.RemainingAmount = Node->IsDepletable() ? Node->GetRemainingResourceAmount() : 9999;
			Opp.EffectiveYield = Node->GetEffectiveYieldPerTrip();
			Opp.AssignedWorkers = Node->GetAssignedWorkerCount();
			Opp.FreeSlots = FMath::Max(0, Node->GetMaxWorkers() - Opp.AssignedWorkers);
			Opp.TravelDistCm = OutSnapshot.bHasStandingKeep
				? FVector::Dist2D(OutSnapshot.KeepLocation, Opp.Location)
				: FVector::Dist2D(MilitarySnapshot.ArmyCentroid, Opp.Location);

			if (IsValid(GS))
			{
				if (const AIFTerritory* const Terr = GS->FindTerritoryAtLocation(Opp.Location); IsValid(Terr))
				{
					const uint8 TerrOwner = Terr->GetGenericTeamId().GetId();
					Opp.bInFriendlyTerritory = (TerrOwner == IFTeamIds::TeamB);
					Opp.bInNeutralTerritory = (TerrOwner == IFTeamIds::Neutral);
				}
			}

			Opp.bUnsafe = IsLocationOrRouteUnsafe(
				OutSnapshot.KeepLocation,
				Opp.Location,
				MilitarySnapshot.AliveEnemyCombatants,
				EconConfig.WorkerDangerRadiusCm + EconConfig.WorkerSafetyHysteresisCm);

			Opp.bReachable = true;
			if (IsValid(NavSys) && IsValid(NavData) && OutSnapshot.bHasStandingKeep)
			{
				const FVector ApproachPt = Node->GetGatherApproachLocation(OutSnapshot.KeepRallyPoint);
				FNavLocation Projected;
				if (!NavSys->ProjectPointToNavigation(ApproachPt, Projected, FVector(150.f, 150.f, 220.f)))
				{
					Opp.bReachable = false;
				}
				else
				{
					FPathFindingQuery Query(this, *NavData, OutSnapshot.KeepRallyPoint, Projected.Location);
					Query.SetAllowPartialPaths(false);
					Opp.bReachable = NavSys->TestPathSync(Query, EPathFindingMode::Regular);
				}
			}

			if (!Opp.bUnsafe && Opp.bReachable)
			{
				if (Opp.bInFriendlyTerritory)
				{
					if (Opp.ResourceType == EIFResourceType::Wood)
					{
						OutSnapshot.SafeFriendlyWoodRemaining += Opp.RemainingAmount;
					}
					else if (Opp.ResourceType == EIFResourceType::Stone)
					{
						OutSnapshot.SafeFriendlyStoneRemaining += Opp.RemainingAmount;
					}
				}
				else if (Opp.RemainingAmount > 0)
				{
					OutSnapshot.bNeutralAreaHasSafeResources = true;
					if (Opp.ResourceType == EIFResourceType::Wood)
					{
						OutSnapshot.SafeNeutralWoodRemaining += Opp.RemainingAmount;
					}
					else if (Opp.ResourceType == EIFResourceType::Stone)
					{
						OutSnapshot.SafeNeutralStoneRemaining += Opp.RemainingAmount;
					}
				}
			}

			OutSnapshot.NodeOpportunities.Add(Opp);
		}
	}
}

bool AIFCommanderAIController::TryBuildEconomicStructure(
	EIFStructureType StructureType,
	const FIFCommanderEconomySnapshot& Snapshot)
{
	if ((StructureType != EIFStructureType::GoldMine && StructureType != EIFStructureType::Barracks)
		|| !Snapshot.bHasStandingKeep)
	{
		return false;
	}

	UWorld* const World = GetWorld();
	UIFEconomySubsystem* const Economy = IsValid(World) ? World->GetSubsystem<UIFEconomySubsystem>() : nullptr;
	const AIFTerritory* const FriendlyTerr = Snapshot.PrimaryKeepTerritory.Get();
	if (!IsValid(World) || !IsValid(Economy) || !IsValid(FriendlyTerr))
	{
		return false;
	}

	const TCHAR* const AssetPath = (StructureType == EIFStructureType::Barracks)
		? BarracksDataAssetPath
		: GoldMineDataAssetPath;
	UIFStructureDataAsset* const StructureData = LoadObject<UIFStructureDataAsset>(nullptr, AssetPath);
	if (!IsValid(StructureData))
	{
		return false;
	}

	TArray<FVector> CandidateLocations;
	if (StructureType == EIFStructureType::GoldMine)
	{
		// Prefer an EconomyBonusZone matching Gold inside TeamB territory.
		for (TActorIterator<AIFEconomyBonusZone> It(World); It; ++It)
		{
			const AIFEconomyBonusZone* const Zone = *It;
			if (IsValid(Zone)
				&& Zone->GetResourceType() == EIFResourceType::Gold
				&& FriendlyTerr->ContainsPoint2D(Zone->GetActorLocation()))
			{
				CandidateLocations.Add(FVector(Zone->GetActorLocation().X, Zone->GetActorLocation().Y, 0.f));
			}
		}
	}

	// Radial offsets inside TeamB territory away from the Keep.
	const FVector KeepLoc = Snapshot.KeepLocation;
	const FVector Offsets[] =
	{
		FVector(520.f, 520.f, 0.f),
		FVector(520.f, -520.f, 0.f),
		FVector(-520.f, 520.f, 0.f),
		FVector(-520.f, -520.f, 0.f),
		FVector(0.f, 680.f, 0.f),
		FVector(0.f, -680.f, 0.f),
		FVector(-680.f, 0.f, 0.f),
		FVector(680.f, 0.f, 0.f)
	};
	for (const FVector& Offset : Offsets)
	{
		const FVector Candidate(KeepLoc.X + Offset.X, KeepLoc.Y + Offset.Y, 0.f);
		if (FriendlyTerr->ContainsPoint2D(Candidate))
		{
			CandidateLocations.Add(Candidate);
		}
	}

	for (const FVector& CandidateLoc : CandidateLocations)
	{
		EIFPlacementInvalidReason InvalidReason = EIFPlacementInvalidReason::None;
		if (AIFStructure* const Built = Economy->TryPlaceStructureForTeam(
			IFTeamIds::TeamB, StructureData, CandidateLoc, 0.f, InvalidReason);
			IsValid(Built))
		{
			UE_LOG(LogIronField, Log, TEXT("[IF-Commander-Econ] Built %s (%s) at %s."),
				StructureType == EIFStructureType::Barracks ? TEXT("Barracks") : TEXT("GoldMine"),
				*GetNameSafe(Built), *CandidateLoc.ToCompactString());
			return true;
		}
	}

	return false;
}

void AIFCommanderAIController::EvaluateAndExecuteEconomy(const FIFCommanderBattlefieldSnapshot& MilitarySnapshot)
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	UIFWorkerSubsystem* const WorkerSubsystem = World->GetSubsystem<UIFWorkerSubsystem>();
	UIFRecruitmentSubsystem* const RecruitSubsystem = World->GetSubsystem<UIFRecruitmentSubsystem>();

	FIFCommanderEconomySnapshot EconSnapshot;
	BuildEconomySnapshot(MilitarySnapshot, EconSnapshot);

	const FIFCommanderEconomyConfig EconConfig;
	const FIFCommanderEconomyPlan EconPlan = FIFCommanderEconomyEvaluator::Evaluate(EconSnapshot, EconConfig);
	CachedEconomicExpansionBonus = EconPlan.EconomicExpansionBonus;

	// 1. Retreat any workers whose assigned node or route became unsafe.
	if (IsValid(WorkerSubsystem) && !EconPlan.WorkersToRetreat.IsEmpty())
	{
		TArray<AIFWorker*> RetreatList;
		for (const TWeakObjectPtr<AIFWorker>& WorkerWeak : EconPlan.WorkersToRetreat)
		{
			if (AIFWorker* const Worker = WorkerWeak.Get(); IsValid(Worker) && Worker->IsAlive())
			{
				WorkerSubsystem->CancelWorkerAssignment(Worker);
				RetreatList.Add(Worker);
			}
		}
		if (!RetreatList.IsEmpty() && EconSnapshot.bHasStandingKeep)
		{
			WorkerSubsystem->IssueWorkersMoveOrder(RetreatList, EconSnapshot.KeepRallyPoint);
			UE_LOG(LogIronField, Log, TEXT("[IF-Commander-Econ] Cancelled unsafe assignments for %d TeamB workers; retreating to Keep."),
				RetreatList.Num());
		}
	}

	// 2. Execute explicit Commander worker assignments.
	if (IsValid(WorkerSubsystem))
	{
		for (const FIFCommanderWorkerAssignmentOrder& Order : EconPlan.WorkerAssignments)
		{
			AIFWorker* const Worker = Order.Worker.Get();
			UIFGatherNodeComponent* const Node = Order.TargetNode.Get();
			if (IsValid(Worker) && IsValid(Node) && WorkerSubsystem->AssignWorkerToNode(Worker, Node))
			{
				UE_LOG(LogIronField, Log, TEXT("[IF-Commander-Econ] Assigned %s -> %s (%s)."),
					*GetNameSafe(Worker),
					*GetNameSafe(Node->GetOwner()),
					FIFCommanderEconomyEvaluator::ResourceTypeToString(Node->GetResourceType()));
			}
		}
	}

	// 3. Build economic / military production structures if justified and affordable.
	if (EconPlan.bShouldBuildBarracks)
	{
		TryBuildEconomicStructure(EIFStructureType::Barracks, EconSnapshot);
	}
	if (EconPlan.bShouldBuildGoldMine)
	{
		TryBuildEconomicStructure(EIFStructureType::GoldMine, EconSnapshot);
	}

	// 4. Execute recruitment through the shared recruitment subsystem (Barracks -> CombatUnit, Keep -> Worker).
	if (IsValid(RecruitSubsystem))
	{
		if (EconPlan.bShouldRecruitCombatUnit && EconSnapshot.PrimaryBarracks.IsValid())
		{
			RecruitSubsystem->RequestRecruit(IFTeamIds::TeamB, EIFRecruitUnitType::CombatUnit, EconSnapshot.PrimaryBarracks.Get());
		}
		if (EconPlan.bShouldRecruitWorker && EconSnapshot.PrimaryKeep.IsValid())
		{
			RecruitSubsystem->RequestRecruit(IFTeamIds::TeamB, EIFRecruitUnitType::Worker, EconSnapshot.PrimaryKeep.Get());
		}
	}
}
