#include "AI/Commander/IFBTService_CommanderTactics.h"

#include "AI/Commander/IFCommanderBTKeys.h"
#include "AI/Commander/IFCommanderBreachSelector.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Castle/IFTerritory.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFDuskCommanderCharacter.h"
#include "Combat/IFPlayerCombatComponent.h"
#include "Combat/IFTeamTypes.h"
#include "Core/IFGameState.h"
#include "Core/IFGameTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"

UIFBTService_CommanderTactics::UIFBTService_CommanderTactics()
{
	NodeName = TEXT("Commander Tactics");
	Interval = 0.25f;
	RandomDeviation = 0.f;
	bCallTickOnSearchStart = true;
	bNotifyBecomeRelevant = true;
}

void UIFBTService_CommanderTactics::InitializeMemory(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, EBTMemoryInit::Type InitType) const
{
	Super::InitializeMemory(OwnerComp, NodeMemory, InitType);

	if (FIFCommanderTacticsMemory* const Mem = reinterpret_cast<FIFCommanderTacticsMemory*>(NodeMemory))
	{
		Mem->LastSampleLocation = FVector::ZeroVector;
		Mem->StallElapsedSeconds = 0.f;
		Mem->bHasSampleLocation = false;
		Mem->bLowHpDecisionMade = false;
		Mem->bInRetreatMode = false;
	}
}

void UIFBTService_CommanderTactics::OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	Super::OnBecomeRelevant(OwnerComp, NodeMemory);

	// Reset per-episode retreat & stall state whenever the BT starts or restarts (e.g. after RespawnAtCastle).
	if (FIFCommanderTacticsMemory* const Mem = reinterpret_cast<FIFCommanderTacticsMemory*>(NodeMemory))
	{
		Mem->LastSampleLocation = FVector::ZeroVector;
		Mem->StallElapsedSeconds = 0.f;
		Mem->bHasSampleLocation = false;
		Mem->bLowHpDecisionMade = false;
		Mem->bInRetreatMode = false;
	}
}

void UIFBTService_CommanderTactics::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	AAIController* const AIController = OwnerComp.GetAIOwner();
	UBlackboardComponent* const BB = OwnerComp.GetBlackboardComponent();
	AIFDuskCommanderCharacter* const Commander = IsValid(AIController) ? Cast<AIFDuskCommanderCharacter>(AIController->GetPawn()) : nullptr;
	UWorld* const World = IsValid(Commander) ? Commander->GetWorld() : nullptr;

	if (!IsValid(AIController) || !IsValid(BB) || !IsValid(Commander) || Commander->IsDead() || !IsValid(World))
	{
		return;
	}

	const AIFGameState* const GS = World->GetGameState<AIFGameState>();
	if (IsValid(GS) && GS->GetMatchResult() != EIFGameResult::None)
	{
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldRetreat, false);
		BB->SetValueAsBool(IFCommanderBBKeys::bInMeleeRange, false);
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldUseLeapSlam, false);
		BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, false);
		BB->ClearValue(IFCommanderBBKeys::CombatTarget);
		BB->ClearValue(IFCommanderBBKeys::BlockingStructure);
		BB->ClearValue(IFCommanderBBKeys::BlockingStructureApproachLocation);
		AIController->StopMovement();
		return;
	}

	const UIFPlayerCombatComponent* const Combat = Commander->GetCommanderCombatComponent();
	const UIFHealthComponent* const Health = Commander->GetHealthComponent();
	const UIFStaminaComponent* const Stamina = Commander->GetStaminaComponent();
	const FVector SelfLoc = Commander->GetActorLocation();

	// Track movement stalls while actively navigating toward a goal.
	bool bIsStalled = false;
	if (FIFCommanderTacticsMemory* const Mem = reinterpret_cast<FIFCommanderTacticsMemory*>(NodeMemory))
	{
		const bool bIsMoving = (AIController->GetMoveStatus() == EPathFollowingStatus::Moving);
		const bool bBusyInCombat = IsValid(Combat) && (Combat->IsAttacking() || Combat->IsBlocking());
		if (bIsMoving && !bBusyInCombat)
		{
			if (Mem->bHasSampleLocation && FVector::Dist2D(SelfLoc, Mem->LastSampleLocation) < StallDistanceThresholdCm)
			{
				Mem->StallElapsedSeconds += DeltaSeconds;
				bIsStalled = (Mem->StallElapsedSeconds >= StallDetectSeconds);
			}
			else
			{
				Mem->StallElapsedSeconds = 0.f;
			}
			Mem->LastSampleLocation = SelfLoc;
			Mem->bHasSampleLocation = true;
		}
		else
		{
			Mem->StallElapsedSeconds = 0.f;
			Mem->LastSampleLocation = SelfLoc;
			Mem->bHasSampleLocation = true;
		}
	}

	// 1. Scan nearby hostile characters via fast pawn-channel sphere overlap.
	TArray<FOverlapResult> Overlaps;
	const FCollisionObjectQueryParams PawnQuery = IFCollision::MakePawnObjectQueryParams();
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(IFCommanderTacticsScan), false, Commander);

	AIFBaseCharacter* NearestHostile = nullptr;
	float NearestDistSq = TNumericLimits<float>::Max();
	int32 ClusteredEnemiesNearSelf = 0;
	bool bAdjacentEnemySwinging = false;

	if (World->OverlapMultiByObjectType(
		Overlaps,
		SelfLoc,
		FQuat::Identity,
		PawnQuery,
		FCollisionShape::MakeSphere(CombatDetectRadiusCm),
		QueryParams))
	{
		for (const FOverlapResult& Hit : Overlaps)
		{
			AIFBaseCharacter* const Candidate = Cast<AIFBaseCharacter>(Hit.GetActor());
			if (!IsValid(Candidate) || Candidate == Commander || Candidate->IsDead() || !IFTeamUtils::AreHostile(Commander, Candidate))
			{
				continue;
			}
			if (FMath::Abs(Candidate->GetActorLocation().Z - SelfLoc.Z) > 220.f)
			{
				continue;
			}

			const float DistSq = FVector::DistSquared2D(SelfLoc, Candidate->GetActorLocation());
			if (DistSq < NearestDistSq)
			{
				NearestDistSq = DistSq;
				NearestHostile = Candidate;
			}

			if (DistSq <= FMath::Square(320.f))
			{
				++ClusteredEnemiesNearSelf;
				if (const UIFCombatComponent* const EnemyCombat = Candidate->GetCombatComponent();
					IsValid(EnemyCombat) && EnemyCombat->IsAttacking())
				{
					bAdjacentEnemySwinging = true;
				}
			}
		}
	}

	const float DistToHostile = IsValid(NearestHostile) ? FMath::Sqrt(NearestDistSq) : TNumericLimits<float>::Max();
	bool bInMelee = IsValid(NearestHostile) && (DistToHostile <= MeleeEngageRangeCm);
	if (bInMelee)
	{
		// Verify no solid enemy structure stands directly between Commander and melee target.
		FHitResult MeleeLosHit;
		FCollisionQueryParams LosParams(SCENE_QUERY_STAT(IFCommanderMeleeLOS), false, Commander);
		LosParams.AddIgnoredActor(NearestHostile);
		if (World->LineTraceSingleByChannel(
			MeleeLosHit,
			SelfLoc + FVector(0.f, 0.f, 65.f),
			NearestHostile->GetActorLocation() + FVector(0.f, 0.f, 65.f),
			ECC_Visibility,
			LosParams))
		{
			if (AIFStructure* const WallHit = Cast<AIFStructure>(MeleeLosHit.GetActor());
				IsValid(IFCommanderBreach::ResolveValidEnemyStructure(*Commander, SelfLoc, WallHit)))
			{
				bInMelee = false;
			}
		}
	}

	BB->SetValueAsObject(IFCommanderBBKeys::CombatTarget, NearestHostile);
	BB->SetValueAsBool(IFCommanderBBKeys::bInMeleeRange, bInMelee);

	// 2. Probabilistic low-HP retreat with hysteresis (< 25% roll once -> hold until >= 60%),
	//    standing Keep requirement, and Last Stand when already defending the only owned Keep territory.
	const float HealthPct = (IsValid(Health) && Health->GetMaxHealth() > 0.f)
		? (Health->GetCurrentHealth() / Health->GetMaxHealth())
		: 1.f;

	FIFCommanderTacticsMemory* const TacticsMem = reinterpret_cast<FIFCommanderTacticsMemory*>(NodeMemory);
	if (TacticsMem)
	{
		if (HealthPct >= RetreatRecoveryHealthPercent)
		{
			TacticsMem->bLowHpDecisionMade = false;
			TacticsMem->bInRetreatMode = false;
		}
		else if (HealthPct < RetreatHealthPercent && !TacticsMem->bLowHpDecisionMade && IsValid(NearestHostile))
		{
			TacticsMem->bLowHpDecisionMade = true;
			TacticsMem->bInRetreatMode = (FMath::FRand() <= RetreatChance);
		}
	}

	bool bShouldRetreat = false;
	if (TacticsMem && TacticsMem->bInRetreatMode && IsValid(GS))
	{
		const FGenericTeamId OwnTeam = Commander->GetGenericTeamId();
		const AIFTerritory* const CurrentTerritory = GS->FindTerritoryAtLocation(SelfLoc);
		const bool bInsideOwnKeepTerritory = IsValid(CurrentTerritory)
			&& CurrentTerritory->GetGenericTeamId() == OwnTeam
			&& CurrentTerritory->HasActiveKeep();

		const AIFTerritory* RetreatTerritory = nullptr;
		if (bInsideOwnKeepTerritory)
		{
			// Look for a different owned territory with a standing Keep if currently under attack at this Keep.
			if (IsValid(NearestHostile))
			{
				float BestOtherDistSq = TNumericLimits<float>::Max();
				for (const TWeakObjectPtr<AIFTerritory>& TerrWeak : GS->GetRegisteredTerritories())
				{
					const AIFTerritory* const Candidate = TerrWeak.Get();
					if (IsValid(Candidate)
						&& Candidate != CurrentTerritory
						&& Candidate->GetGenericTeamId() == OwnTeam
						&& Candidate->HasActiveKeep())
					{
						const float DistSq = FVector::DistSquared2D(SelfLoc, Candidate->GetActorLocation());
						if (DistSq < BestOtherDistSq)
						{
							BestOtherDistSq = DistSq;
							RetreatTerritory = Candidate;
						}
					}
				}
				// If no other owned Keep territory exists, stay and defend this Keep (Last Stand — do not run in circles).
			}
			else
			{
				// Safe inside our own Keep territory with no immediate enemy: hold at Keep to heal until >= 60% HP.
				RetreatTerritory = CurrentTerritory;
			}
		}
		else
		{
			RetreatTerritory = GS->FindNearestOwnedTerritoryWithKeep(OwnTeam, SelfLoc);
		}

		if (IsValid(RetreatTerritory))
		{
			const FVector SafePos = RetreatTerritory->GetHeroRespawnTransform().GetLocation();
			bShouldRetreat = true;
			BB->SetValueAsVector(IFCommanderBBKeys::RetreatLocation, SafePos);
		}
	}
	BB->SetValueAsBool(IFCommanderBBKeys::bShouldRetreat, bShouldRetreat);
	if (!bShouldRetreat)
	{
		BB->ClearValue(IFCommanderBBKeys::RetreatLocation);
	}

	// 3. Blocking enemy structure evaluation (only when not retreating and not already in melee with a hostile).
	AIFStructure* const PrevBlockingStruct = Cast<AIFStructure>(BB->GetValueAsObject(IFCommanderBBKeys::BlockingStructure));
	AIFStructure* BlockingStruct = nullptr;
	FVector ApproachLoc = FVector::ZeroVector;
	if (!bShouldRetreat && !bInMelee)
	{
		bool bHasGoal = false;
		FVector GoalLoc = FVector::ZeroVector;
		if (IsValid(NearestHostile))
		{
			GoalLoc = NearestHostile->GetActorLocation();
			bHasGoal = true;
		}
		else if (BB->IsVectorValueSet(IFCommanderBBKeys::StrategicObjectiveLocation))
		{
			GoalLoc = BB->GetValueAsVector(IFCommanderBBKeys::StrategicObjectiveLocation);
			bHasGoal = true;
		}

		if (bHasGoal)
		{
			BlockingStruct = IFCommanderBreach::SelectBestBlockingStructure(
				*World,
				*Commander,
				*AIController,
				SelfLoc,
				GoalLoc,
				PrevBlockingStruct,
				bIsStalled);
			if (IsValid(BlockingStruct))
			{
				ApproachLoc = IFCommanderBreach::ComputeStructureApproachLocation(*World, SelfLoc, *BlockingStruct, 36.f);
				// Avoid micro-jitter on MoveTo when sticking to the same blocking structure.
				if (BlockingStruct == PrevBlockingStruct && BB->IsVectorValueSet(IFCommanderBBKeys::BlockingStructureApproachLocation))
				{
					const FVector PrevApproach = BB->GetValueAsVector(IFCommanderBBKeys::BlockingStructureApproachLocation);
					if (FVector::DistSquared2D(PrevApproach, ApproachLoc) <= FMath::Square(60.f))
					{
						ApproachLoc = PrevApproach;
					}
				}
			}
		}
	}

	if (IsValid(BlockingStruct))
	{
		BB->SetValueAsObject(IFCommanderBBKeys::BlockingStructure, BlockingStruct);
		BB->SetValueAsVector(IFCommanderBBKeys::BlockingStructureApproachLocation, ApproachLoc);
	}
	else
	{
		BB->ClearValue(IFCommanderBBKeys::BlockingStructure);
		BB->ClearValue(IFCommanderBBKeys::BlockingStructureApproachLocation);
	}

	// 4. Defensive Shield Block & LeapSlam tactical windows.
	bool bWantBlock = false;
	bool bWantLeapSlam = false;
	if (!bShouldRetreat && !IsValid(BlockingStruct) && IsValid(NearestHostile) && IsValid(Combat))
	{
		if (bAdjacentEnemySwinging
			&& HealthPct < 0.65f
			&& DistToHostile <= MeleeEngageRangeCm + 60.f
			&& Combat->IsIdle()
			&& (!IsValid(Stamina) || Stamina->HasStamina(25.f)))
		{
			bWantBlock = true;
		}

		const bool bLeapRangeOrCluster = (ClusteredEnemiesNearSelf >= 2 && DistToHostile <= LeapSlamMaxRangeCm)
			|| (DistToHostile >= LeapSlamMinRangeCm && DistToHostile <= LeapSlamMaxRangeCm);
		if (bLeapRangeOrCluster
			&& Combat->GetLeapSlamCooldownRemaining() <= 0.f
			&& (Combat->IsIdle() || Combat->IsBlocking())
			&& (!IsValid(Stamina) || Stamina->HasStamina(30.f)))
		{
			bWantLeapSlam = true;
		}
	}

	BB->SetValueAsBool(IFCommanderBBKeys::bShouldBlock, bWantBlock);
	BB->SetValueAsBool(IFCommanderBBKeys::bShouldUseLeapSlam, bWantLeapSlam);
}
