#include "AI/IFDuskCommanderAIController.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AI/Commander/IFCommanderBreachSelector.h"
#include "AI/IFFormationSubsystem.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Character/IFSoldierCharacter.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Core/IFLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr TCHAR DefaultCommanderBehaviorTreePath[] = TEXT("/Game/IronField/AI/Commander/BT_DuskCommander.BT_DuskCommander");

	const TCHAR* IntentToString(EIFCommanderGroupIntent Intent)
	{
		switch (Intent)
		{
		case EIFCommanderGroupIntent::DefendKeep: return TEXT("DefendKeep");
		case EIFCommanderGroupIntent::EngageEnemy: return TEXT("EngageEnemy");
		case EIFCommanderGroupIntent::EscortCommander: return TEXT("EscortCommander");
		case EIFCommanderGroupIntent::CaptureFlag: return TEXT("CaptureFlag");
		case EIFCommanderGroupIntent::BreachStructure: return TEXT("BreachStructure");
		case EIFCommanderGroupIntent::SiegeKeep: return TEXT("SiegeKeep");
		case EIFCommanderGroupIntent::AdvanceObjective: return TEXT("AdvanceObjective");
		default: return TEXT("None");
		}
	}
}

AIFDuskCommanderAIController::AIFDuskCommanderAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
}

void AIFDuskCommanderAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (const AIFBaseCharacter* const BaseChar = Cast<AIFBaseCharacter>(InPawn))
	{
		SetGenericTeamId(BaseChar->GetGenericTeamId());
	}
	else
	{
		SetGenericTeamId(FGenericTeamId(IFTeamIds::Dusk));
	}

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(true);
	}

	MainGroupState.Reset();
	DetachmentGroupState.Reset();
	bWasSplitLastTick = false;

	StartCommanderBehaviorTree();
	StartStrategicTimer();
}

void AIFDuskCommanderAIController::OnUnPossess()
{
	StopStrategicTimer();
	StopCommanderBehaviorTree(TEXT("UnPossess"));
	StopMovement();

	if (UPathFollowingComponent* const PathComp = GetPathFollowingComponent())
	{
		PathComp->SetComponentTickEnabled(false);
	}

	Super::OnUnPossess();
}

ETeamAttitude::Type AIFDuskCommanderAIController::GetTeamAttitudeTowards(const AActor& Other) const
{
	return IFTeamUtils::SolveAttitude(GetGenericTeamId(), IFTeamUtils::GetActorTeamId(&Other));
}

void AIFDuskCommanderAIController::HandleCommanderDied()
{
	StopStrategicTimer();
	StopMovement();
	StopCommanderBehaviorTree(TEXT("CommanderDied"));
	ClearTransientBlackboardKeys();
}

void AIFDuskCommanderAIController::HandleCommanderRespawned()
{
	ClearTransientBlackboardKeys();
	StartCommanderBehaviorTree();
	StartStrategicTimer();
}

void AIFDuskCommanderAIController::StartCommanderBehaviorTree()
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

void AIFDuskCommanderAIController::StopCommanderBehaviorTree(const FString& Reason)
{
	if (UBrainComponent* const Brain = GetBrainComponent(); IsValid(Brain))
	{
		Brain->StopLogic(Reason);
	}
}

void AIFDuskCommanderAIController::ClearTransientBlackboardKeys()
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

void AIFDuskCommanderAIController::StartStrategicTimer()
{
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	World->GetTimerManager().SetTimer(
		StrategicDecisionTimerHandle,
		this,
		&AIFDuskCommanderAIController::TickStrategicDecision,
		FMath::Max(StrategicDecisionIntervalSeconds, 0.5f),
		true,
		0.35f);
}

void AIFDuskCommanderAIController::StopStrategicTimer()
{
	if (UWorld* const World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StrategicDecisionTimerHandle);
	}
}

void AIFDuskCommanderAIController::GatherAliveUnits(
	TArray<AIFSoldierCharacter*>& OutDuskSoldiers,
	TArray<AIFBaseCharacter*>& OutDawnUnits) const
{
	OutDuskSoldiers.Reset();
	OutDawnUnits.Reset();
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	for (TActorIterator<AIFBaseCharacter> It(World); It; ++It)
	{
		AIFBaseCharacter* const Char = *It;
		if (!IsValid(Char) || Char->IsDead())
		{
			continue;
		}

		const uint8 TeamId = Char->GetGenericTeamId().GetId();
		if (TeamId == IFTeamIds::Dusk)
		{
			if (AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(Char))
			{
				OutDuskSoldiers.Add(Soldier);
			}
		}
		else if (TeamId == IFTeamIds::Dawn)
		{
			OutDawnUnits.Add(Char);
		}
	}
}

FVector AIFDuskCommanderAIController::ComputeCentroid(const TArray<AIFSoldierCharacter*>& Soldiers) const
{
	if (Soldiers.IsEmpty())
	{
		return GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector;
	}

	FVector Sum = FVector::ZeroVector;
	for (const AIFSoldierCharacter* const Soldier : Soldiers)
	{
		Sum += Soldier->GetActorLocation();
	}
	return Sum / static_cast<float>(Soldiers.Num());
}

AIFTerritory* AIFDuskCommanderAIController::SelectStrategicObjective(const FVector& CommanderLoc, bool& bOutDefendingOwnKeep) const
{
	bOutDefendingOwnKeep = false;
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS))
	{
		return nullptr;
	}

	AIFTerritory* ThreatenedDuskTerritory = nullptr;
	AIFTerritory* NearestNeutral = nullptr;
	float NearestNeutralDistSq = TNumericLimits<float>::Max();
	AIFTerritory* NearestDawn = nullptr;
	float NearestDawnDistSq = TNumericLimits<float>::Max();

	for (const TWeakObjectPtr<AIFTerritory>& TerritoryWeak : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const Territory = TerritoryWeak.Get();
		if (!IsValid(Territory))
		{
			continue;
		}

		const uint8 OwnerId = Territory->GetGenericTeamId().GetId();
		const float DistSq = FVector::DistSquared2D(CommanderLoc, Territory->GetActorLocation());

		if (OwnerId == IFTeamIds::Dusk)
		{
			if (const AIFStructure* const Keep = Territory->GetActiveKeep(); IsValid(Keep) && Keep->IsStructureAlive())
			{
				const UIFHealthComponent* const KeepHP = Keep->GetHealthComponent();
				if (IsValid(KeepHP) && KeepHP->GetCurrentHealth() < KeepHP->GetMaxHealth() * 0.95f)
				{
					ThreatenedDuskTerritory = Territory;
				}
			}
		}
		else if (OwnerId == IFTeamIds::Neutral)
		{
			if (DistSq < NearestNeutralDistSq)
			{
				NearestNeutralDistSq = DistSq;
				NearestNeutral = Territory;
			}
		}
		else if (OwnerId == IFTeamIds::Dawn)
		{
			if (DistSq < NearestDawnDistSq)
			{
				NearestDawnDistSq = DistSq;
				NearestDawn = Territory;
			}
		}
	}

	if (IsValid(ThreatenedDuskTerritory))
	{
		bOutDefendingOwnKeep = true;
		return ThreatenedDuskTerritory;
	}
	if (IsValid(NearestNeutral))
	{
		return NearestNeutral;
	}
	return NearestDawn;
}

AIFTerritory* AIFDuskCommanderAIController::FindUnownedCaptureTerritory(const FVector& ReferenceLoc) const
{
	const UWorld* const World = GetWorld();
	const AIFGameState* const GS = IsValid(World) ? World->GetGameState<AIFGameState>() : nullptr;
	if (!IsValid(GS))
	{
		return nullptr;
	}

	AIFTerritory* BestNeutral = nullptr;
	float BestNeutralDistSq = TNumericLimits<float>::Max();
	AIFTerritory* BestUnfortifiedDawn = nullptr;
	float BestUnfortifiedDistSq = TNumericLimits<float>::Max();

	for (const TWeakObjectPtr<AIFTerritory>& TerritoryWeak : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const Territory = TerritoryWeak.Get();
		if (!IsValid(Territory))
		{
			continue;
		}

		const uint8 OwnerId = Territory->GetGenericTeamId().GetId();
		const float DistSq = FVector::DistSquared2D(ReferenceLoc, Territory->GetActorLocation());
		if (OwnerId == IFTeamIds::Neutral)
		{
			if (DistSq < BestNeutralDistSq)
			{
				BestNeutralDistSq = DistSq;
				BestNeutral = Territory;
			}
		}
		else if (OwnerId == IFTeamIds::Dawn && !Territory->HasActiveKeep())
		{
			if (DistSq < BestUnfortifiedDistSq)
			{
				BestUnfortifiedDistSq = DistSq;
				BestUnfortifiedDawn = Territory;
			}
		}
	}

	return IsValid(BestNeutral) ? BestNeutral : BestUnfortifiedDawn;
}

AIFBaseCharacter* AIFDuskCommanderAIController::FindNearestDawnThreat(
	const TArray<AIFBaseCharacter*>& DawnUnits,
	const FVector& ReferenceLoc,
	float MaxRadiusCm) const
{
	const float MaxDistSq = FMath::Square(MaxRadiusCm);
	AIFBaseCharacter* BestThreat = nullptr;
	float BestDistSq = MaxDistSq;

	for (AIFBaseCharacter* const DawnUnit : DawnUnits)
	{
		if (!IsValid(DawnUnit) || DawnUnit->IsDead())
		{
			continue;
		}

		const float DistSq = FVector::DistSquared2D(ReferenceLoc, DawnUnit->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestThreat = DawnUnit;
		}
	}

	return BestThreat;
}

AIFStructure* AIFDuskCommanderAIController::FindBlockingStructureForGroup(
	const FVector& GroupCentroid,
	const FVector& GoalLocation,
	AIFStructure* CurrentBreachTarget,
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
		CurrentBreachTarget,
		false,
		ExcludedStructure);
}

bool AIFDuskCommanderAIController::EnsureGroupMembership(
	UIFFormationSubsystem& FormationSubsystem,
	FIFCommanderGroupOrderState& GroupState,
	const TArray<AIFSoldierCharacter*>& DesiredMembers,
	EIFTacticalFormationType DefaultFormation)
{
	if (DesiredMembers.IsEmpty())
	{
		GroupState.Reset();
		return false;
	}

	bool bNeedRecreate = (GroupState.GroupId == INDEX_NONE);
	if (!bNeedRecreate)
	{
		TArray<AIFSoldierCharacter*> ExistingMembers;
		FormationSubsystem.GetOrderGroupMembers(GroupState.GroupId, ExistingMembers);
		if (ExistingMembers.Num() != DesiredMembers.Num())
		{
			bNeedRecreate = true;
		}
		else
		{
			for (AIFSoldierCharacter* const Soldier : DesiredMembers)
			{
				if (!ExistingMembers.Contains(Soldier))
				{
					bNeedRecreate = true;
					break;
				}
			}
		}
	}

	if (bNeedRecreate)
	{
		GroupState.GroupId = FormationSubsystem.CreateOrderGroupForSelection(
			FGenericTeamId(IFTeamIds::Dusk),
			DesiredMembers,
			DefaultFormation);
		// Force next order to apply cleanly onto the freshly created group.
		GroupState.LastIntent = EIFCommanderGroupIntent::None;
		GroupState.LastTargetActor.Reset();
		GroupState.LastMemberCount = DesiredMembers.Num();
	}

	return GroupState.GroupId != INDEX_NONE;
}

void AIFDuskCommanderAIController::IssueGroupAttackWithHysteresis(
	UIFFormationSubsystem& FormationSubsystem,
	FIFCommanderGroupOrderState& GroupState,
	const TArray<AIFSoldierCharacter*>& Members,
	EIFCommanderGroupIntent Intent,
	AActor* TargetActor,
	EIFTacticalFormationType Formation,
	const TCHAR* GroupLabel)
{
	if (!IsValid(TargetActor) || !EnsureGroupMembership(FormationSubsystem, GroupState, Members, Formation))
	{
		return;
	}

	if (GroupState.LastIntent == Intent
		&& GroupState.LastTargetActor.Get() == TargetActor
		&& GroupState.LastFormation == Formation
		&& GroupState.LastMemberCount == Members.Num())
	{
		return;
	}

	if (FormationSubsystem.IssueGroupAttackOrder(GroupState.GroupId, TargetActor, Formation))
	{
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] %s (%d soldiers) -> %s [%s] (Formation=%d)."),
			GroupLabel, Members.Num(), IntentToString(Intent), *GetNameSafe(TargetActor), static_cast<int32>(Formation));
		GroupState.LastIntent = Intent;
		GroupState.LastTargetActor = TargetActor;
		GroupState.LastFormation = Formation;
		GroupState.LastMemberCount = Members.Num();
	}
}

void AIFDuskCommanderAIController::IssueGroupMoveWithHysteresis(
	UIFFormationSubsystem& FormationSubsystem,
	FIFCommanderGroupOrderState& GroupState,
	const TArray<AIFSoldierCharacter*>& Members,
	EIFCommanderGroupIntent Intent,
	const FVector& Destination,
	const FVector& ForwardDir,
	EIFTacticalFormationType Formation,
	const TCHAR* GroupLabel)
{
	if (!EnsureGroupMembership(FormationSubsystem, GroupState, Members, Formation))
	{
		return;
	}

	if (GroupState.LastIntent == Intent
		&& GroupState.LastFormation == Formation
		&& GroupState.LastMemberCount == Members.Num()
		&& FVector::DistSquared2D(GroupState.LastMoveLocation, Destination) <= FMath::Square(250.f))
	{
		return;
	}

	FVector OutCenter = Destination;
	const FVector SafeForward = ForwardDir.IsNearlyZero() ? FVector(-1.f, 0.f, 0.f) : ForwardDir.GetSafeNormal2D();
	if (FormationSubsystem.IssueGroupMoveOrder(GroupState.GroupId, Destination, Destination, false, SafeForward, Formation, OutCenter))
	{
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] %s (%d soldiers) -> %s @ %s (Formation=%d)."),
			GroupLabel, Members.Num(), IntentToString(Intent), *Destination.ToCompactString(), static_cast<int32>(Formation));
		GroupState.LastIntent = Intent;
		GroupState.LastTargetActor.Reset();
		GroupState.LastMoveLocation = Destination;
		GroupState.LastFormation = Formation;
		GroupState.LastMemberCount = Members.Num();
	}
}

void AIFDuskCommanderAIController::IssueGroupEscortWithHysteresis(
	UIFFormationSubsystem& FormationSubsystem,
	FIFCommanderGroupOrderState& GroupState,
	const TArray<AIFSoldierCharacter*>& Members,
	AActor* EscortTarget,
	const TCHAR* GroupLabel)
{
	if (!IsValid(EscortTarget) || !EnsureGroupMembership(FormationSubsystem, GroupState, Members, EIFTacticalFormationType::Line))
	{
		return;
	}

	if (GroupState.LastIntent == EIFCommanderGroupIntent::EscortCommander
		&& GroupState.LastTargetActor.Get() == EscortTarget
		&& GroupState.LastMemberCount == Members.Num())
	{
		return;
	}

	if (FormationSubsystem.IssueGroupFollowOrder(GroupState.GroupId, EscortTarget, 260.f))
	{
		UE_LOG(LogIronField, Log, TEXT("[IF-Commander] %s (%d soldiers) -> EscortCommander [%s]."),
			GroupLabel, Members.Num(), *GetNameSafe(EscortTarget));
		GroupState.LastIntent = EIFCommanderGroupIntent::EscortCommander;
		GroupState.LastTargetActor = EscortTarget;
		GroupState.LastFormation = EIFTacticalFormationType::Line;
		GroupState.LastMemberCount = Members.Num();
	}
}

void AIFDuskCommanderAIController::TickStrategicDecision()
{
	AIFDuskCommanderCharacter* const Commander = Cast<AIFDuskCommanderCharacter>(GetPawn());
	UWorld* const World = GetWorld();
	if (!IsValid(Commander) || Commander->IsDead() || !IsValid(World))
	{
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (!IsValid(GS) || GS->GetMatchResult() != EIFGameResult::None)
	{
		return;
	}

	const FVector CommanderLoc = Commander->GetActorLocation();
	bool bDefendingOwnKeep = false;
	AIFTerritory* const PrimaryObjective = SelectStrategicObjective(CommanderLoc, bDefendingOwnKeep);
	if (IsValid(PrimaryObjective))
	{
		if (UBlackboardComponent* const BB = GetBlackboardComponent(); IsValid(BB))
		{
			BB->SetValueAsVector(IFCommanderBBKeys::StrategicObjectiveLocation, PrimaryObjective->GetFlagWorldLocation());
		}
	}

	UIFFormationSubsystem* const FormationSubsystem = World->GetSubsystem<UIFFormationSubsystem>();
	if (!IsValid(FormationSubsystem))
	{
		return;
	}

	TArray<AIFSoldierCharacter*> AllDuskSoldiers;
	TArray<AIFBaseCharacter*> AllDawnUnits;
	GatherAliveUnits(AllDuskSoldiers, AllDawnUnits);
	if (AllDuskSoldiers.IsEmpty())
	{
		MainGroupState.Reset();
		DetachmentGroupState.Reset();
		bWasSplitLastTick = false;
		return;
	}

	// Priority 1 — Defend Dusk Keep / Territory:
	// Detect if Dusk Keep is damaged OR any Dawn unit is inside/near a Dusk-owned territory.
	AIFTerritory* ThreatenedDuskTerritory = bDefendingOwnKeep ? PrimaryObjective : nullptr;
	AIFBaseCharacter* NearestInvader = nullptr;
	int32 InvaderCount = 0;

	for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
	{
		AIFTerritory* const DuskTerr = TerrWeak.Get();
		if (!IsValid(DuskTerr) || DuskTerr->GetGenericTeamId().GetId() != IFTeamIds::Dusk)
		{
			continue;
		}

		const FVector TerrAnchor = IsValid(DuskTerr->GetActiveKeep())
			? DuskTerr->GetActiveKeep()->GetActorLocation()
			: DuskTerr->GetActorLocation();

		float BestInvaderDistSq = TNumericLimits<float>::Max();
		for (AIFBaseCharacter* const DawnUnit : AllDawnUnits)
		{
			const bool bInsideDuskTerr = DuskTerr->ContainsPoint2D(DawnUnit->GetActorLocation());
			const float DistSq = FVector::DistSquared2D(TerrAnchor, DawnUnit->GetActorLocation());
			if (bInsideDuskTerr || DistSq <= FMath::Square(KeepDefenseAlertRadiusCm))
			{
				++InvaderCount;
				if (!IsValid(ThreatenedDuskTerritory))
				{
					ThreatenedDuskTerritory = DuskTerr;
				}
				if (DistSq < BestInvaderDistSq)
				{
					BestInvaderDistSq = DistSq;
					NearestInvader = DawnUnit;
				}
			}
		}
	}

	const bool bDuskKeepUnderSiege = IsValid(ThreatenedDuskTerritory) && (bDefendingOwnKeep || InvaderCount > 0);
	if (bDuskKeepUnderSiege)
	{
		if (bWasSplitLastTick)
		{
			UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Merging all %d Dusk soldiers to defend Dusk Keep."), AllDuskSoldiers.Num());
			bWasSplitLastTick = false;
		}
		DetachmentGroupState.Reset();

		if (UBlackboardComponent* const BB = GetBlackboardComponent(); IsValid(BB))
		{
			BB->SetValueAsVector(IFCommanderBBKeys::StrategicObjectiveLocation, ThreatenedDuskTerritory->GetActorLocation());
		}

		const EIFTacticalFormationType DefendFormation = (InvaderCount >= 4)
			? EIFTacticalFormationType::Square
			: EIFTacticalFormationType::Line;

		if (IsValid(NearestInvader))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				AllDuskSoldiers,
				EIFCommanderGroupIntent::DefendKeep,
				NearestInvader,
				DefendFormation,
				TEXT("MainForce"));
		}
		else
		{
			const FVector DefendLoc = ThreatenedDuskTerritory->GetActorLocation();
			IssueGroupMoveWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				AllDuskSoldiers,
				EIFCommanderGroupIntent::DefendKeep,
				DefendLoc,
				DefendLoc - ComputeCentroid(AllDuskSoldiers),
				DefendFormation,
				TEXT("MainForce"));
		}
		return;
	}

	// Priority 4 — Smart Multi-Group Splitting (army >= MinSoldiersForSplit AND two distinct tasks exist):
	AIFTerritory* const CaptureTerritory = FindUnownedCaptureTerritory(CommanderLoc);
	const bool bHasDawnArmyThreat = IsValid(FindNearestDawnThreat(AllDawnUnits, CommanderLoc, ThreatEngageRadiusCm * 1.4f))
		|| IsValid(FindNearestDawnThreat(AllDawnUnits, ComputeCentroid(AllDuskSoldiers), ThreatEngageRadiusCm));
	const bool bCommanderFarFromCapture = IsValid(CaptureTerritory)
		&& FVector::DistSquared2D(CommanderLoc, CaptureTerritory->GetActorLocation()) > FMath::Square(EscortRallyDistanceCm);

	const bool bShouldSplit = (AllDuskSoldiers.Num() >= MinSoldiersForSplit)
		&& IsValid(CaptureTerritory)
		&& (bHasDawnArmyThreat || bCommanderFarFromCapture);

	TArray<AIFSoldierCharacter*> MainSoldiers;
	TArray<AIFSoldierCharacter*> DetachmentSoldiers;

	if (bShouldSplit)
	{
		const FVector CaptureLoc = CaptureTerritory->GetActorLocation();
		TArray<AIFSoldierCharacter*> SortedByCaptureDist = AllDuskSoldiers;
		SortedByCaptureDist.Sort([&CaptureLoc](const AIFSoldierCharacter& A, const AIFSoldierCharacter& B)
		{
			return FVector::DistSquared2D(A.GetActorLocation(), CaptureLoc)
				< FVector::DistSquared2D(B.GetActorLocation(), CaptureLoc);
		});

		const int32 MainCount = FMath::Clamp(
			FMath::RoundToInt(static_cast<float>(SortedByCaptureDist.Num()) * MainForceSplitRatio),
			1,
			SortedByCaptureDist.Num() - 1);
		const int32 DetachCount = SortedByCaptureDist.Num() - MainCount;

		DetachmentSoldiers.Reserve(DetachCount);
		MainSoldiers.Reserve(MainCount);
		for (int32 i = 0; i < SortedByCaptureDist.Num(); ++i)
		{
			if (i < DetachCount)
			{
				DetachmentSoldiers.Add(SortedByCaptureDist[i]);
			}
			else
			{
				MainSoldiers.Add(SortedByCaptureDist[i]);
			}
		}

		if (!bWasSplitLastTick)
		{
			UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Splitting %d Dusk soldiers -> MainForce(%d) + CaptureDetachment(%d) targeting %s."),
				AllDuskSoldiers.Num(), MainSoldiers.Num(), DetachmentSoldiers.Num(), *GetNameSafe(CaptureTerritory));
			bWasSplitLastTick = true;
		}
	}
	else
	{
		if (bWasSplitLastTick)
		{
			UE_LOG(LogIronField, Log, TEXT("[IF-Commander] Merging Dusk army back into 1 unified group (%d soldiers)."), AllDuskSoldiers.Num());
			bWasSplitLastTick = false;
		}
		DetachmentGroupState.Reset();
		MainSoldiers = AllDuskSoldiers;
	}

	// Issue Detachment order (Capture / Hold unowned territory, breaching blocking walls if needed).
	if (!DetachmentSoldiers.IsEmpty() && IsValid(CaptureTerritory))
	{
		const FVector DetachCentroid = ComputeCentroid(DetachmentSoldiers);
		const FVector FlagLoc = CaptureTerritory->GetFlagWorldLocation();
		AIFStructure* const CurrentDetachBreach = (DetachmentGroupState.LastIntent == EIFCommanderGroupIntent::BreachStructure)
			? Cast<AIFStructure>(DetachmentGroupState.LastTargetActor.Get())
			: nullptr;
		if (AIFStructure* const BlockingWall = FindBlockingStructureForGroup(DetachCentroid, FlagLoc, CurrentDetachBreach))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				DetachmentGroupState,
				DetachmentSoldiers,
				EIFCommanderGroupIntent::BreachStructure,
				BlockingWall,
				EIFTacticalFormationType::Square,
				TEXT("Detachment"));
		}
		else if (AIFBaseCharacter* const LocalGuard = FindNearestDawnThreat(AllDawnUnits, FlagLoc, 450.f))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				DetachmentGroupState,
				DetachmentSoldiers,
				EIFCommanderGroupIntent::EngageEnemy,
				LocalGuard,
				EIFTacticalFormationType::Line,
				TEXT("Detachment"));
		}
		else
		{
			const bool bCloseToFlag = FVector::DistSquared2D(DetachCentroid, FlagLoc) <= FMath::Square(450.f);
			IssueGroupMoveWithHysteresis(
				*FormationSubsystem,
				DetachmentGroupState,
				DetachmentSoldiers,
				EIFCommanderGroupIntent::CaptureFlag,
				FlagLoc,
				FlagLoc - DetachCentroid,
				bCloseToFlag ? EIFTacticalFormationType::Circle : EIFTacticalFormationType::Line,
				TEXT("Detachment"));
		}
	}

	// Issue Main Force order (Priorities 2 -> 3 -> 5 -> 6):
	const FVector MainCentroid = ComputeCentroid(MainSoldiers);
	AIFStructure* const CurrentMainBreach = (MainGroupState.LastIntent == EIFCommanderGroupIntent::BreachStructure)
		? Cast<AIFStructure>(MainGroupState.LastTargetActor.Get())
		: nullptr;

	// Locate Dawn Keep (if any) to enforce "engage Dawn defenders before sieging Keep".
	AIFStructure* DawnKeep = nullptr;
	float DawnKeepDistFromMain = TNumericLimits<float>::Max();
	if (IsValid(PrimaryObjective) && PrimaryObjective->GetGenericTeamId().GetId() == IFTeamIds::Dawn)
	{
		if (AIFStructure* const CandidateKeep = PrimaryObjective->GetActiveKeep();
			IsValid(CandidateKeep) && CandidateKeep->IsStructureAlive())
		{
			DawnKeep = CandidateKeep;
			DawnKeepDistFromMain = FVector::Dist2D(MainCentroid, DawnKeep->GetActorLocation());
		}
	}

	// Priority 2 — Engage Nearby Dawn Army / Hero (before any Keep siege).
	AIFBaseCharacter* PrimaryThreat = FindNearestDawnThreat(AllDawnUnits, CommanderLoc, ThreatEngageRadiusCm);
	if (!IsValid(PrimaryThreat))
	{
		const float GroupScanRadius = FMath::Max(ThreatEngageRadiusCm, DawnKeepDistFromMain);
		PrimaryThreat = FindNearestDawnThreat(AllDawnUnits, MainCentroid, GroupScanRadius);
	}

	if (IsValid(PrimaryThreat))
	{
		// Priority 5 — Check if an enemy structure blocks Main Force from reaching the Dawn threat.
		if (AIFStructure* const BlockingWall = FindBlockingStructureForGroup(MainCentroid, PrimaryThreat->GetActorLocation(), CurrentMainBreach))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				MainSoldiers,
				EIFCommanderGroupIntent::BreachStructure,
				BlockingWall,
				EIFTacticalFormationType::Square,
				TEXT("MainForce"));
			return;
		}

		IssueGroupAttackWithHysteresis(
			*FormationSubsystem,
			MainGroupState,
			MainSoldiers,
			EIFCommanderGroupIntent::EngageEnemy,
			PrimaryThreat,
			EIFTacticalFormationType::Line,
			TEXT("MainForce"));
		return;
	}

	// Priority 3 — Escort / Rally with Commander if troops are far from him and no closer threat exists.
	const UBlackboardComponent* const BB = GetBlackboardComponent();
	const bool bCommanderRetreating = IsValid(BB) && BB->GetValueAsBool(IFCommanderBBKeys::bShouldRetreat);
	if (!bCommanderRetreating && FVector::DistSquared2D(MainCentroid, CommanderLoc) > FMath::Square(EscortRallyDistanceCm))
	{
		if (AIFStructure* const BlockingWall = FindBlockingStructureForGroup(MainCentroid, CommanderLoc, CurrentMainBreach))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				MainSoldiers,
				EIFCommanderGroupIntent::BreachStructure,
				BlockingWall,
				EIFTacticalFormationType::Square,
				TEXT("MainForce"));
			return;
		}

		IssueGroupEscortWithHysteresis(*FormationSubsystem, MainGroupState, MainSoldiers, Commander, TEXT("MainForce"));
		return;
	}

	// Priority 6 — Siege Dawn Keep ONLY when no Dawn defenders/Hero are screening in front of it.
	if (IsValid(DawnKeep) && DawnKeepDistFromMain <= 2200.f)
	{
		if (AIFStructure* const BlockingWall = FindBlockingStructureForGroup(MainCentroid, DawnKeep->GetActorLocation(), CurrentMainBreach, DawnKeep))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				MainSoldiers,
				EIFCommanderGroupIntent::BreachStructure,
				BlockingWall,
				EIFTacticalFormationType::Square,
				TEXT("MainForce"));
			return;
		}

		IssueGroupAttackWithHysteresis(
			*FormationSubsystem,
			MainGroupState,
			MainSoldiers,
			EIFCommanderGroupIntent::SiegeKeep,
			DawnKeep,
			EIFTacticalFormationType::Square,
			TEXT("MainForce"));
		return;
	}

	// Fallback — Advance toward primary strategic objective (breaching any blocking wall on the way).
	if (IsValid(PrimaryObjective))
	{
		const FVector ObjectiveLoc = PrimaryObjective->GetFlagWorldLocation();
		if (AIFStructure* const BlockingWall = FindBlockingStructureForGroup(MainCentroid, ObjectiveLoc, CurrentMainBreach))
		{
			IssueGroupAttackWithHysteresis(
				*FormationSubsystem,
				MainGroupState,
				MainSoldiers,
				EIFCommanderGroupIntent::BreachStructure,
				BlockingWall,
				EIFTacticalFormationType::Square,
				TEXT("MainForce"));
			return;
		}

		const bool bHoldingNeutralFlag = (PrimaryObjective->GetGenericTeamId().GetId() == IFTeamIds::Neutral)
			&& FVector::DistSquared2D(MainCentroid, ObjectiveLoc) <= FMath::Square(450.f);
		IssueGroupMoveWithHysteresis(
			*FormationSubsystem,
			MainGroupState,
			MainSoldiers,
			bHoldingNeutralFlag ? EIFCommanderGroupIntent::CaptureFlag : EIFCommanderGroupIntent::AdvanceObjective,
			ObjectiveLoc,
			ObjectiveLoc - MainCentroid,
			bHoldingNeutralFlag ? EIFTacticalFormationType::Circle : EIFTacticalFormationType::Line,
			TEXT("MainForce"));
	}
}
