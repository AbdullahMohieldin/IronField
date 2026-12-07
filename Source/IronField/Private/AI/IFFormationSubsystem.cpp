#include "AI/IFFormationSubsystem.h"

#include "AI/IFSoldierAIController.h"
#include "Castle/IFGateDoor.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFPlayerCharacter.h"
#include "Character/IFSoldierCharacter.h"
#include "Combat/IFCombatComponent.h"
#include "Combat/IFCombatDataAsset.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Core/IFLog.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Stats/IFHealthComponent.h"
#include "Stats/IFStaminaComponent.h"
#include "Tactical/IFFormationSolver.h"

namespace
{
	TAutoConsoleVariable<int32> CVarIFDebugFormations(
		TEXT("if.DebugFormations"),
		0,
		TEXT("Formation debug visualization: 0=Off, 1=Anchors/Paths/Cohesion/Column, 2=Slots/Targets/Tethers."),
		ECVF_Cheat);

	constexpr float DecisionIntervalSeconds = 0.10f;
	constexpr float InitialClusterRadiusCm = 650.f;
	constexpr int32 MaxAutoClusterGroupSize = 16;

	constexpr float DefaultLateralSpacingCm = 105.f;
	constexpr float DefaultRankSpacingCm = 115.f;
	constexpr float DefaultLineAspectRatio = 2.5f;
	constexpr int32 DefaultMinLineColumns = 3;
	constexpr int32 DefaultMaxLineColumns = 10;
	constexpr float DefaultMinCircleRadiusCm = 110.f;
	constexpr float DefaultMaxCircleRadiusCm = 1400.f;

	constexpr float BaseMarchSpeedCmPerSec = 260.f;
	constexpr float AnchorTurnRateDegPerSec = 180.f;
	constexpr float WaypointAdvanceRadiusCm = 55.f;
	constexpr float FinalArrivalRadiusCm = 35.f;

	// Straggler cohesion: throttle anchor speed smoothly when lagging members trail their live slots.
	constexpr float CohesionFreeLagCm = 180.f;
	constexpr float CohesionMaxLagCm = 420.f;
	constexpr float CohesionMinSpeedScale = 0.55f;

	// Chokepoint narrowing: smoothly compress into 2-abreast (gates) or 1-abreast (stairs/walkways).
	constexpr float ChokepointProbeLookaheadCm = 170.f;
	constexpr float ChokepointSafetyMarginCm = 34.f;
	constexpr float StairSlopeDeltaZThresholdCm = 35.f;
	constexpr float ElevatedWalkwayZThresholdCm = 100.f;
	constexpr float ElevatedSeparationSuppressZCm = 115.f;
	constexpr float StairApproachLookaheadCm = 320.f;
	constexpr float SingleFileColumnSpacingCm = 96.f;
	constexpr float WidthScaleInterpRate = 2.8f;
	constexpr float DirectReformMaxDistCm = 450.f;
	constexpr float DefaultCapsuleHalfHeightFallbackCm = 88.f;

	constexpr float HoldLeashRadiusCm = 150.f;
	constexpr float FlankDefenseRadiusCm = 160.f;
	constexpr float FrontRankContactRadiusCm = 200.f;
	constexpr float EngagedFrontRankLeashCm = 260.f;
	constexpr float AttackRepathGoalShiftCm = 250.f;
	constexpr float TargetStickinessSeconds = 1.5f;
	constexpr float ExistingTargetHysteresisBonusCm = 45.f;
	constexpr uint8 SoftMaxAttackersPerTarget = 2;

	const TCHAR* FormationTraitsAssetPath = TEXT("/Game/IronField/AI/DA_FormationTraits.DA_FormationTraits");

	// Friendly spacing & Hero lateral parting / depenetration.
	constexpr float GridCellSizeCm = 160.f;
	constexpr float FriendlySeparationDistCm = 74.f;
	constexpr float MaxVerticalSeparationDistCm = 110.f;
	constexpr float MaxUnitSeparationSpeedCmPerSec = 140.f;
	constexpr float HeroLookaheadSeconds = 0.30f;
	constexpr float HeroLateralPartingSpeedCmPerSec = 270.f;
	constexpr float HeroDepenetrationSpeedCmPerSec = 480.f;
	constexpr float HeroNoClipPaddingCm = 8.f;
	constexpr float HeroCrowdDragExtraMarginCm = 28.f;

	constexpr float MemberStallProgressDistCm = 20.f;
	constexpr float MemberStallRepathSeconds = 1.4f;

	constexpr float MeleeFaceInterpSpeed = 10.f;
	constexpr float MeleeOpeningMaxYawErrorDeg = 35.f;

	FIntPoint ToCellCoord(const FVector& Location)
	{
		return FIntPoint(
			FMath::FloorToInt(Location.X / GridCellSizeCm),
			FMath::FloorToInt(Location.Y / GridCellSizeCm));
	}

	FVector YawToForward2D(float YawDegrees)
	{
		const float Rad = FMath::DegreesToRadians(YawDegrees);
		return FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f);
	}

	FVector ForwardToRight2D(const FVector& Forward)
	{
		return FVector(-Forward.Y, Forward.X, 0.f).GetSafeNormal2D();
	}

	bool ProjectPointToNavFloor(
		const UNavigationSystemV1& NavSys,
		const FVector& Point,
		FNavLocation& OutLocation,
		const FVector& WideExtent,
		const FVector& ElevatedExtent)
	{
		if (Point.Z > ElevatedWalkwayZThresholdCm
			&& NavSys.ProjectPointToNavigation(Point, OutLocation, ElevatedExtent))
		{
			return true;
		}
		return NavSys.ProjectPointToNavigation(Point, OutLocation, WideExtent);
	}

	FVector ResolveNavFloorAnchor(UWorld* World, const FVector& ActorCenterPoint)
	{
		const FVector FootPoint(ActorCenterPoint.X, ActorCenterPoint.Y, ActorCenterPoint.Z - DefaultCapsuleHalfHeightFallbackCm);
		if (const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			FNavLocation Projected;
			if (ProjectPointToNavFloor(*NavSys, FootPoint, Projected, FVector(200.f, 200.f, 250.f), FVector(80.f, 80.f, 75.f)))
			{
				return Projected.Location;
			}
		}
		return FootPoint;
	}

	void SamplePointBehindAnchorAlongPath(
		const FIFOrderGroup& Group,
		float DistanceBackCm,
		FVector& OutPoint,
		FVector& OutForward2D)
	{
		OutPoint = Group.AnchorLocation;
		OutForward2D = YawToForward2D(Group.AnchorFacingYaw);

		if (DistanceBackCm <= KINDA_SMALL_NUMBER || Group.PathPoints.IsEmpty())
		{
			OutPoint -= OutForward2D * DistanceBackCm;
			return;
		}

		float Remaining = DistanceBackCm;
		FVector Cursor = Group.AnchorLocation;
		int32 PrevIdx = FMath::Clamp(Group.CurrentPathIndex - 1, 0, Group.PathPoints.Num() - 1);

		while (PrevIdx >= 0 && Remaining > KINDA_SMALL_NUMBER)
		{
			const FVector& Target = Group.PathPoints[PrevIdx];
			const FVector SegBack = Target - Cursor;
			const float SegLen2D = SegBack.Size2D();
			if (SegLen2D > 1.f)
			{
				OutForward2D = (-SegBack).GetSafeNormal2D();
				if (SegLen2D >= Remaining)
				{
					const float Fraction = Remaining / SegLen2D;
					OutPoint = Cursor + SegBack * Fraction;
					return;
				}
				Remaining -= SegLen2D;
			}
			Cursor = Target;
			--PrevIdx;
		}

		OutPoint = Cursor - OutForward2D * Remaining;
	}

	float ComputeDeterministicStrideScale(const AIFSoldierCharacter* Soldier)
	{
		if (!IsValid(Soldier))
		{
			return 1.f;
		}
		const float Variation = FMath::Clamp(Soldier->GetSpeedVariationPercent(), 0.f, 0.1f);
		const uint32 Hash = GetTypeHash(Soldier->GetUniqueID());
		const float Bias = (static_cast<float>(Hash % 201U) / 100.f) - 1.f;
		return 1.f + Bias * Variation;
	}

	const TCHAR* FormationTypeToString(EIFTacticalFormationType Type)
	{
		switch (Type)
		{
		case EIFTacticalFormationType::Square: return TEXT("Square");
		case EIFTacticalFormationType::Circle: return TEXT("Circle");
		case EIFTacticalFormationType::Line:
		default: return TEXT("Line");
		}
	}

	const TCHAR* MarchStateToString(EIFFormationMarchState State)
	{
		switch (State)
		{
		case EIFFormationMarchState::Marching: return TEXT("Marching");
		case EIFFormationMarchState::PassingChokepoint: return TEXT("Column");
		case EIFFormationMarchState::Engaged: return TEXT("Engaged");
		case EIFFormationMarchState::Blocked: return TEXT("BLOCKED");
		case EIFFormationMarchState::IdleHolding:
		default: return TEXT("Hold");
		}
	}

	void BuildCenterOutwardOrder(int32 Columns, TArray<int32, TInlineAllocator<32>>& OutOrder)
	{
		OutOrder.Reset();
		if (Columns <= 0)
		{
			return;
		}
		const int32 LeftStart = (Columns - 1) / 2;
		const int32 RightStart = LeftStart + 1;
		if (Columns % 2 == 1)
		{
			OutOrder.Add(LeftStart);
			for (int32 Step = 1; OutOrder.Num() < Columns; ++Step)
			{
				if (LeftStart - Step >= 0) { OutOrder.Add(LeftStart - Step); }
				if (LeftStart + Step < Columns) { OutOrder.Add(LeftStart + Step); }
			}
		}
		else
		{
			for (int32 Step = 0; OutOrder.Num() < Columns; ++Step)
			{
				if (LeftStart - Step >= 0) { OutOrder.Add(LeftStart - Step); }
				if (RightStart + Step < Columns) { OutOrder.Add(RightStart + Step); }
			}
		}
	}

	void GenerateLocalSlots(
		EIFTacticalFormationType FormationType,
		int32 Count,
		bool bUseCustomDragWidth,
		float CustomDragWidth,
		float CustomShapeRadius,
		TArray<FIFFormationLocalSlot>& OutSlots)
	{
		OutSlots.Reset();
		if (Count <= 0)
		{
			return;
		}
		OutSlots.Reserve(Count);

		if (Count == 1)
		{
			OutSlots.Add(FIFFormationLocalSlot{ FVector2D::ZeroVector, 0.f, 0, 0 });
			return;
		}

		if (FormationType == EIFTacticalFormationType::Square)
		{
			const float ColSpacing = DefaultLateralSpacingCm * 0.95f;
			const float RowSpacing = DefaultRankSpacingCm * 0.95f;
			const int32 Cols = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count))));
			const int32 Rows = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Count) / static_cast<float>(Cols)));
			const float RowCenter = 0.5f * static_cast<float>(Rows - 1);
			const float ColCenter = 0.5f * static_cast<float>(Cols - 1);

			TArray<int32, TInlineAllocator<32>> ColOrder;
			BuildCenterOutwardOrder(Cols, ColOrder);

			for (int32 Row = 0; Row < Rows && OutSlots.Num() < Count; ++Row)
			{
				const float FwdOffset = (RowCenter - static_cast<float>(Row)) * RowSpacing;
				for (const int32 Col : ColOrder)
				{
					if (OutSlots.Num() >= Count) { break; }
					const float RightOffset = (static_cast<float>(Col) - ColCenter) * ColSpacing;
					OutSlots.Add(FIFFormationLocalSlot{ FVector2D(FwdOffset, RightOffset), 0.f, Row, Col });
				}
			}
			return;
		}

		if (FormationType == EIFTacticalFormationType::Circle)
		{
			const float MinR = DefaultMinCircleRadiusCm;
			const float OuterShare = (Count <= 16) ? static_cast<float>(Count) : (static_cast<float>(Count) * 0.62f);
			const float BaseRadius = (CustomShapeRadius > MinR)
				? FMath::Clamp(CustomShapeRadius, MinR, DefaultMaxCircleRadiusCm)
				: FMath::Clamp((OuterShare * DefaultLateralSpacingCm) / (2.f * PI), MinR, DefaultMaxCircleRadiusCm);

			int32 Remaining = Count;
			int32 RingIdx = 0;
			float CurRadius = BaseRadius;
			while (Remaining > 0 && CurRadius >= DefaultLateralSpacingCm * 0.85f)
			{
				int32 RingCap = 1;
				if (2.f * CurRadius > DefaultLateralSpacingCm)
				{
					const float SinHalf = FMath::Clamp(DefaultLateralSpacingCm / (2.f * CurRadius), 0.f, 1.f);
					RingCap = FMath::Max(1, FMath::FloorToInt(PI / FMath::Asin(SinHalf)));
				}
				const int32 UnitsOnRing = FMath::Min(Remaining, RingCap);
				const float AngleStep = (2.f * PI) / static_cast<float>(UnitsOnRing);
				for (int32 i = 0; i < UnitsOnRing; ++i)
				{
					const float Angle = static_cast<float>(i) * AngleStep;
					const FVector2D LocalPos(FMath::Cos(Angle) * CurRadius, FMath::Sin(Angle) * CurRadius);
					OutSlots.Add(FIFFormationLocalSlot{ LocalPos, FMath::RadiansToDegrees(Angle), RingIdx, i });
				}
				Remaining -= UnitsOnRing;
				CurRadius -= DefaultRankSpacingCm;
				++RingIdx;
			}

			while (OutSlots.Num() < Count)
			{
				OutSlots.Add(FIFFormationLocalSlot{ FVector2D::ZeroVector, 0.f, RingIdx, 0 });
			}
			return;
		}

		// Line formation (default): centered around anchor during travel so front ranks never walk backward.
		int32 Columns = FMath::Clamp(
			FMath::RoundToInt(FMath::Sqrt(static_cast<float>(Count) * DefaultLineAspectRatio)),
			FMath::Min(Count, DefaultMinLineColumns),
			DefaultMaxLineColumns);
		if (bUseCustomDragWidth && CustomDragWidth >= 10.f)
		{
			Columns = FMath::Clamp(FMath::FloorToInt(CustomDragWidth / DefaultLateralSpacingCm) + 1, 1, Count);
		}
		Columns = FMath::Clamp(Columns, 1, Count);

		const int32 Rows = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Count) / static_cast<float>(Columns)));
		const float RowCenter = 0.5f * static_cast<float>(Rows - 1);
		const float ColCenter = 0.5f * static_cast<float>(Columns - 1);
		TArray<int32, TInlineAllocator<32>> ColOrder;
		BuildCenterOutwardOrder(Columns, ColOrder);

		for (int32 Row = 0; OutSlots.Num() < Count; ++Row)
		{
			const float FwdOffset = (RowCenter - static_cast<float>(Row)) * DefaultRankSpacingCm;
			for (const int32 Col : ColOrder)
			{
				if (OutSlots.Num() >= Count) { break; }
				const float RightOffset = (static_cast<float>(Col) - ColCenter) * DefaultLateralSpacingCm;
				OutSlots.Add(FIFFormationLocalSlot{ FVector2D(FwdOffset, RightOffset), 0.f, Row, Col });
			}
		}
	}
}

int32 FIFOrderGroup::CountAliveMembers() const
{
	int32 Alive = 0;
	for (const FIFOrderGroupMember& Member : Members)
	{
		if (const AIFSoldierCharacter* const Soldier = Member.Soldier.Get(); IsValid(Soldier) && Soldier->IsAlive())
		{
			++Alive;
		}
	}
	return Alive;
}

void UIFFormationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FormationTraitsAsset = LoadObject<UIFFormationTraitsDataAsset>(nullptr, FormationTraitsAssetPath);
	if (!IsValid(FormationTraitsAsset))
	{
		// Fallback to transient default CDO values if DA_FormationTraits is not yet authored in Content.
		FormationTraitsAsset = NewObject<UIFFormationTraitsDataAsset>(this);
	}
}

FIFFormationTraitEntry UIFFormationSubsystem::GetTraitsForFormation(EIFTacticalFormationType FormationType) const
{
	if (IsValid(FormationTraitsAsset))
	{
		return FormationTraitsAsset->GetTraits(FormationType);
	}

	const UIFFormationTraitsDataAsset* const DefaultTraits = GetDefault<UIFFormationTraitsDataAsset>();
	return DefaultTraits ? DefaultTraits->GetTraits(FormationType) : FIFFormationTraitEntry();
}

float UIFFormationSubsystem::ComputeIncomingDamageMultiplier(const AIFSoldierCharacter* Defender, const AActor* AttackerOrCauser) const
{
	if (!IsValid(Defender) || Defender->IsDead())
	{
		return 1.f;
	}

	const FIFOrderGroup* const Group = FindGroup(Defender->GetOrderGroupId());
	if (!Group)
	{
		return 1.f;
	}

	const FIFFormationTraitEntry Traits = GetTraitsForFormation(Group->FormationType);
	if (!IsValid(AttackerOrCauser) || AttackerOrCauser == Defender)
	{
		return Traits.FrontDamageMultiplier;
	}

	const FVector DefenderForward = Defender->GetActorForwardVector().GetSafeNormal2D();
	const FVector ToAttacker = (AttackerOrCauser->GetActorLocation() - Defender->GetActorLocation()).GetSafeNormal2D();
	if (DefenderForward.IsNearlyZero() || ToAttacker.IsNearlyZero())
	{
		return Traits.FrontDamageMultiplier;
	}

	const float CosThreshold = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Traits.FrontArcHalfAngleDeg, 15.f, 180.f)));
	const float FacingDot = FVector::DotProduct(DefenderForward, ToAttacker);
	return (FacingDot >= CosThreshold) ? Traits.FrontDamageMultiplier : Traits.FlankRearDamageMultiplier;
}

bool UIFFormationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

bool UIFFormationSubsystem::IsTickable() const
{
	if (IsTemplate() || (RegisteredCharacters.IsEmpty() && OrderGroups.IsEmpty()))
	{
		return false;
	}

	const UWorld* const World = GetWorld();
	return IsValid(World) && World->IsGameWorld();
}

TStatId UIFFormationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UIFFormationSubsystem, STATGROUP_Tickables);
}

bool UIFFormationSubsystem::IsValidCombatTarget(const AActor* SourceActor, const AActor* Target)
{
	if (!IsValid(SourceActor) || !IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return false;
	}

	if (const AIFBaseCharacter* const CharacterTarget = Cast<AIFBaseCharacter>(Target))
	{
		if (CharacterTarget->IsDead())
		{
			return false;
		}
	}
	else if (const AIFStructure* const StructureTarget = Cast<AIFStructure>(Target))
	{
		if (!StructureTarget->IsStructureAlive())
		{
			return false;
		}
		// Open gates have no blocking collision and must never be targeted for melee attacks.
		if (const AIFGateDoor* const GateDoor = Cast<AIFGateDoor>(StructureTarget); IsValid(GateDoor) && GateDoor->IsGateOpen())
		{
			return false;
		}
	}
	else if (const UIFHealthComponent* const TargetHealth = Target->FindComponentByClass<UIFHealthComponent>())
	{
		if (TargetHealth->IsDead())
		{
			return false;
		}
	}

	return IFTeamUtils::AreHostile(SourceActor, Target);
}

void UIFFormationSubsystem::RegisterCharacter(AIFBaseCharacter* Character)
{
	if (!IsValid(Character))
	{
		return;
	}

	const bool bExists = RegisteredCharacters.ContainsByPredicate(
		[Character](const TWeakObjectPtr<AIFBaseCharacter>& Ptr) { return Ptr.Get() == Character; });
	if (!bExists)
	{
		RegisteredCharacters.Add(Character);
	}

	if (const AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(Character))
	{
		if (Soldier->GetOrderGroupId() == INDEX_NONE)
		{
			bPendingInitialCluster = true;
		}
	}
}

void UIFFormationSubsystem::UnregisterCharacter(AIFBaseCharacter* Character)
{
	RegisteredCharacters.RemoveAll([Character](const TWeakObjectPtr<AIFBaseCharacter>& Ptr)
	{
		return !Ptr.IsValid() || Ptr.Get() == Character;
	});

	if (AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(Character))
	{
		const int32 GroupId = Soldier->GetOrderGroupId();
		Soldier->SetOrderGroupId(INDEX_NONE);
		if (FIFOrderGroup* const Group = FindGroup(GroupId))
		{
			const int32 Removed = Group->Members.RemoveAll([Soldier](const FIFOrderGroupMember& Member)
			{
				return !Member.Soldier.IsValid() || Member.Soldier.Get() == Soldier;
			});
			if (Removed > 0 && !Group->Members.IsEmpty())
			{
				PromoteBackRankIntoDeadSlots(*Group);
			}
		}
	}
}

FIFOrderGroup* UIFFormationSubsystem::FindGroup(int32 GroupId)
{
	if (GroupId == INDEX_NONE)
	{
		return nullptr;
	}
	return OrderGroups.FindByPredicate([GroupId](const FIFOrderGroup& Group) { return Group.GroupId == GroupId; });
}

const FIFOrderGroup* UIFFormationSubsystem::FindGroup(int32 GroupId) const
{
	if (GroupId == INDEX_NONE)
	{
		return nullptr;
	}
	return OrderGroups.FindByPredicate([GroupId](const FIFOrderGroup& Group) { return Group.GroupId == GroupId; });
}

int32 UIFFormationSubsystem::GetOrderGroupIdForSoldier(const AIFSoldierCharacter* Soldier) const
{
	return IsValid(Soldier) ? Soldier->GetOrderGroupId() : INDEX_NONE;
}

void UIFFormationSubsystem::GetOrderGroupMembers(int32 GroupId, TArray<AIFSoldierCharacter*>& OutMembers) const
{
	OutMembers.Reset();
	const FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group)
	{
		return;
	}

	OutMembers.Reserve(Group->Members.Num());
	for (const FIFOrderGroupMember& Member : Group->Members)
	{
		if (AIFSoldierCharacter* const Soldier = Member.Soldier.Get(); IsValid(Soldier) && Soldier->IsAlive())
		{
			OutMembers.Add(Soldier);
		}
	}
}

void UIFFormationSubsystem::GetTeamOrderGroupIds(FGenericTeamId TeamId, TArray<int32>& OutGroupIds) const
{
	OutGroupIds.Reset();
	for (const FIFOrderGroup& Group : OrderGroups)
	{
		if (Group.TeamId == TeamId && Group.CountAliveMembers() > 0)
		{
			OutGroupIds.Add(Group.GroupId);
		}
	}
}

bool UIFFormationSubsystem::HasOrderGroup(int32 GroupId) const
{
	const FIFOrderGroup* const Group = FindGroup(GroupId);
	return Group != nullptr && Group->CountAliveMembers() > 0;
}

EIFFormationMarchState UIFFormationSubsystem::GetGroupMarchState(int32 GroupId) const
{
	const FIFOrderGroup* const Group = FindGroup(GroupId);
	return Group ? Group->MarchState : EIFFormationMarchState::IdleHolding;
}

EIFFormationOrderType UIFFormationSubsystem::GetGroupOrderType(int32 GroupId) const
{
	const FIFOrderGroup* const Group = FindGroup(GroupId);
	return Group ? Group->OrderType : EIFFormationOrderType::Hold;
}

void UIFFormationSubsystem::ClusterInitialUnassignedSoldiers()
{
	bPendingInitialCluster = false;

	TArray<AIFSoldierCharacter*> Unassigned;
	for (const TWeakObjectPtr<AIFBaseCharacter>& Ptr : RegisteredCharacters)
	{
		AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(Ptr.Get());
		if (IsValid(Soldier) && Soldier->IsAlive() && Soldier->GetOrderGroupId() == INDEX_NONE)
		{
			Unassigned.Add(Soldier);
		}
	}

	if (Unassigned.IsEmpty())
	{
		return;
	}

	const float ClusterRadiusSq = FMath::Square(InitialClusterRadiusCm);
	TArray<bool> Visited;
	Visited.Init(false, Unassigned.Num());

	for (int32 SeedIdx = 0; SeedIdx < Unassigned.Num(); ++SeedIdx)
	{
		if (Visited[SeedIdx])
		{
			continue;
		}

		AIFSoldierCharacter* const Seed = Unassigned[SeedIdx];
		const FGenericTeamId TeamId = Seed->GetGenericTeamId();

		TArray<AIFSoldierCharacter*> GroupMembers;
		TArray<int32> Queue;
		Visited[SeedIdx] = true;
		Queue.Add(SeedIdx);

		for (int32 Head = 0; Head < Queue.Num() && GroupMembers.Num() < MaxAutoClusterGroupSize; ++Head)
		{
			AIFSoldierCharacter* const Current = Unassigned[Queue[Head]];
			GroupMembers.Add(Current);
			const FVector CurLoc = Current->GetActorLocation();

			for (int32 OtherIdx = 0; OtherIdx < Unassigned.Num() && (GroupMembers.Num() + (Queue.Num() - Head - 1)) < MaxAutoClusterGroupSize; ++OtherIdx)
			{
				if (Visited[OtherIdx])
				{
					continue;
				}
				AIFSoldierCharacter* const Candidate = Unassigned[OtherIdx];
				if (Candidate->GetGenericTeamId() != TeamId)
				{
					continue;
				}
				if (FVector::DistSquared2D(CurLoc, Candidate->GetActorLocation()) <= ClusterRadiusSq)
				{
					Visited[OtherIdx] = true;
					Queue.Add(OtherIdx);
				}
			}
		}

		if (!GroupMembers.IsEmpty())
		{
			CreateOrderGroupForSelection(TeamId, GroupMembers, EIFTacticalFormationType::Line);
		}
	}
}

int32 UIFFormationSubsystem::CreateOrderGroupForSelection(
	FGenericTeamId TeamId,
	const TArray<AIFSoldierCharacter*>& Soldiers,
	EIFTacticalFormationType FormationType)
{
	TArray<AIFSoldierCharacter*> ValidSoldiers;
	ValidSoldiers.Reserve(Soldiers.Num());
	for (AIFSoldierCharacter* const Soldier : Soldiers)
	{
		if (IsValid(Soldier) && Soldier->IsAlive() && Soldier->GetGenericTeamId() == TeamId)
		{
			ValidSoldiers.AddUnique(Soldier);
		}
	}

	if (ValidSoldiers.IsEmpty())
	{
		return INDEX_NONE;
	}

	// Detach every selected soldier from any prior active order group and prune empty groups.
	for (AIFSoldierCharacter* const Soldier : ValidSoldiers)
	{
		const int32 OldGroupId = Soldier->GetOrderGroupId();
		Soldier->SetOrderGroupId(INDEX_NONE);
		if (FIFOrderGroup* const OldGroup = FindGroup(OldGroupId))
		{
			OldGroup->Members.RemoveAll([Soldier](const FIFOrderGroupMember& Member)
			{
				return !Member.Soldier.IsValid() || Member.Soldier.Get() == Soldier;
			});
			if (!OldGroup->Members.IsEmpty())
			{
				RebuildLocalSlotsForGroup(*OldGroup, true);
			}
		}
	}

	PruneDeadMembersAndEmptyGroups();

	FVector Centroid = FVector::ZeroVector;
	FVector ForwardSum = FVector::ZeroVector;
	for (const AIFSoldierCharacter* const Soldier : ValidSoldiers)
	{
		Centroid += Soldier->GetActorLocation();
		ForwardSum += Soldier->GetActorForwardVector().GetSafeNormal2D();
	}
	Centroid /= static_cast<float>(ValidSoldiers.Num());
	const FVector FloorAnchor = ResolveNavFloorAnchor(GetWorld(), Centroid);
	const float FacingYaw = ForwardSum.IsNearlyZero() ? 0.f : ForwardSum.GetSafeNormal2D().Rotation().Yaw;

	FIFOrderGroup& NewGroup = OrderGroups.Emplace_GetRef();
	NewGroup.GroupId = NextGroupId++;
	NewGroup.TeamId = TeamId;
	NewGroup.FormationType = FormationType;
	NewGroup.OrderType = EIFFormationOrderType::Hold;
	NewGroup.MarchState = EIFFormationMarchState::IdleHolding;
	NewGroup.AnchorLocation = FloorAnchor;
	NewGroup.AnchorFacingYaw = FacingYaw;
	NewGroup.DestinationLocation = FloorAnchor;
	NewGroup.DestinationFacingYaw = FacingYaw;
	NewGroup.CurrentWidthScale = 1.f;
	NewGroup.CurrentCohesionScale = 1.f;
	NewGroup.Members.Reserve(ValidSoldiers.Num());

	for (int32 i = 0; i < ValidSoldiers.Num(); ++i)
	{
		AIFSoldierCharacter* const Soldier = ValidSoldiers[i];
		Soldier->SetOrderGroupId(NewGroup.GroupId);
		FIFOrderGroupMember& Member = NewGroup.Members.Emplace_GetRef();
		Member.Soldier = Soldier;
		Member.SlotIndex = i;
		Member.UnitState = EIFSoldierUnitState::Settled;
		Member.StrideSpeedScale = ComputeDeterministicStrideScale(Soldier);
		Member.LastProgressLocation = Soldier->GetActorLocation();
	}

	RebuildLocalSlotsForGroup(NewGroup, true);
	return NewGroup.GroupId;
}

bool UIFFormationSubsystem::AddSoldierToOrderGroup(int32 GroupId, AIFSoldierCharacter* Soldier)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group || !IsValid(Soldier) || Soldier->IsDead() || Soldier->GetGenericTeamId() != Group->TeamId)
	{
		return false;
	}

	if (Soldier->GetOrderGroupId() == GroupId)
	{
		return true;
	}

	// Detach from any previous group without recreating or resetting the target group.
	const int32 OldGroupId = Soldier->GetOrderGroupId();
	if (OldGroupId != INDEX_NONE)
	{
		if (FIFOrderGroup* const OldGroup = FindGroup(OldGroupId))
		{
			OldGroup->Members.RemoveAll([Soldier](const FIFOrderGroupMember& Member)
			{
				return !Member.Soldier.IsValid() || Member.Soldier.Get() == Soldier;
			});
			if (!OldGroup->Members.IsEmpty())
			{
				RebuildLocalSlotsForGroup(*OldGroup, true);
			}
		}
	}

	Soldier->SetOrderGroupId(GroupId);
	const int32 NewSlotIndex = Group->Members.Num();

	FIFOrderGroupMember& NewMember = Group->Members.Emplace_GetRef();
	NewMember.Soldier = Soldier;
	NewMember.SlotIndex = NewSlotIndex;
	NewMember.UnitState = EIFSoldierUnitState::MovingToSlot;
	NewMember.StrideSpeedScale = ComputeDeterministicStrideScale(Soldier);
	NewMember.LastProgressLocation = Soldier->GetActorLocation();

	GenerateLocalSlots(
		Group->FormationType,
		Group->Members.Num(),
		Group->bUseCustomDragWidth,
		Group->CustomDragWidth,
		Group->CustomShapeRadius,
		Group->LocalSlots);

	if (Group->bUseResolvedWorldSlots)
	{
		FIFFormationSlot ExtraSlot;
		ExtraSlot.Location = ComputeSlotWorldPosition(*Group, NewSlotIndex);
		ExtraSlot.FacingYaw = Group->AnchorFacingYaw;
		Group->ResolvedWorldSlots.Add(ExtraSlot);
	}

	PruneDeadMembersAndEmptyGroups();
	return true;
}

void UIFFormationSubsystem::PruneDeadMembersAndEmptyGroups()
{
	for (int32 GroupIdx = OrderGroups.Num() - 1; GroupIdx >= 0; --GroupIdx)
	{
		FIFOrderGroup& Group = OrderGroups[GroupIdx];
		bool bAnyRemoved = false;
		for (int32 MemberIdx = Group.Members.Num() - 1; MemberIdx >= 0; --MemberIdx)
		{
			AIFSoldierCharacter* const Soldier = Group.Members[MemberIdx].Soldier.Get();
			if (!IsValid(Soldier) || Soldier->IsDead() || Soldier->GetOrderGroupId() != Group.GroupId)
			{
				Group.Members.RemoveAtSwap(MemberIdx, EAllowShrinking::No);
				bAnyRemoved = true;
			}
		}

		if (Group.Members.IsEmpty())
		{
			OrderGroups.RemoveAtSwap(GroupIdx, EAllowShrinking::No);
		}
		else if (bAnyRemoved)
		{
			PromoteBackRankIntoDeadSlots(Group);
		}
	}
}

void UIFFormationSubsystem::RebuildLocalSlotsForGroup(FIFOrderGroup& Group, bool bReassignWithHungarian)
{
	const int32 Count = Group.Members.Num();
	GenerateLocalSlots(
		Group.FormationType,
		Count,
		Group.bUseCustomDragWidth,
		Group.CustomDragWidth,
		Group.CustomShapeRadius,
		Group.LocalSlots);

	if (Count <= 0 || Group.LocalSlots.Num() < Count)
	{
		return;
	}

	if (!bReassignWithHungarian)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			Group.Members[i].SlotIndex = i;
		}
		return;
	}

	TArray<FVector> SoldierLocs;
	TArray<FIFFormationSlot> WorldSlots;
	SoldierLocs.Reserve(Count);
	WorldSlots.Reserve(Count);

	for (int32 i = 0; i < Count; ++i)
	{
		const AIFSoldierCharacter* const Soldier = Group.Members[i].Soldier.Get();
		SoldierLocs.Add(IsValid(Soldier) ? Soldier->GetActorLocation() : Group.AnchorLocation);

		FIFFormationSlot Slot;
		Slot.Location = ComputeSlotWorldPosition(Group, i);
		Slot.FacingYaw = ComputeSlotWorldFacingYaw(Group, i);
		WorldSlots.Add(Slot);
	}

	TArray<int32> Assignment;
	FIFFormationSolver::AssignSoldiersToSlots(SoldierLocs, WorldSlots, Assignment);
	for (int32 i = 0; i < Count && i < Assignment.Num(); ++i)
	{
		Group.Members[i].SlotIndex = Assignment[i];
	}
}

void UIFFormationSubsystem::PromoteBackRankIntoDeadSlots(FIFOrderGroup& Group)
{
	const int32 Count = Group.Members.Num();
	if (Count <= 0)
	{
		return;
	}

	GenerateLocalSlots(
		Group.FormationType,
		Count,
		Group.bUseCustomDragWidth,
		Group.CustomDragWidth,
		Group.CustomShapeRadius,
		Group.LocalSlots);

	if (Group.bUseResolvedWorldSlots && Group.ResolvedWorldSlots.Num() > Count)
	{
		Group.ResolvedWorldSlots.SetNum(Count);
	}

	RebuildLocalSlotsForGroup(Group, true);
}

float UIFFormationSubsystem::ComputeFullFormationHalfWidth(const FIFOrderGroup& Group) const
{
	float MaxAbsRight = 50.f;
	for (const FIFFormationLocalSlot& Slot : Group.LocalSlots)
	{
		MaxAbsRight = FMath::Max(MaxAbsRight, FMath::Abs(Slot.LocalOffset.Y));
	}
	return MaxAbsRight + 35.f;
}

FVector UIFFormationSubsystem::ComputeSlotWorldPosition(const FIFOrderGroup& Group, int32 SlotIndex) const
{
	if (Group.bUseResolvedWorldSlots && Group.ResolvedWorldSlots.IsValidIndex(SlotIndex))
	{
		return Group.ResolvedWorldSlots[SlotIndex].Location;
	}
	if (!Group.LocalSlots.IsValidIndex(SlotIndex))
	{
		return Group.AnchorLocation;
	}

	const FVector Forward = YawToForward2D(Group.AnchorFacingYaw);
	const FVector Right = ForwardToRight2D(Forward);

	// During narrow chokepoints (open gates, stairs, walkways), morph smoothly into a 1-abreast or 2-abreast column
	// sampled along the actual path polyline so trailing units follow stair landings and 90-degree corners cleanly.
	if (Group.CurrentWidthScale < 0.72f && Group.Members.Num() > 1)
	{
		const float ColumnAlpha = FMath::Clamp((0.72f - Group.CurrentWidthScale) / 0.42f, 0.f, 1.f);
		const int32 ColCols = Group.bUseSingleFileColumn ? 1 : 2;
		const int32 ColRow = SlotIndex / ColCols;
		const int32 ColIdx = SlotIndex % ColCols;
		const float ColLateral = (ColCols == 2) ? ((ColIdx == 0 ? -0.5f : 0.5f) * 64.f) : 0.f;
		const float DistanceBack = static_cast<float>(ColRow) * (Group.bUseSingleFileColumn ? SingleFileColumnSpacingCm : 86.f);

		FVector ColumnPoint = Group.AnchorLocation;
		FVector ColumnForward = Forward;
		SamplePointBehindAnchorAlongPath(Group, DistanceBack, ColumnPoint, ColumnForward);
		const FVector ColumnRight = ForwardToRight2D(ColumnForward);
		const FVector ColumnWorldPos = ColumnPoint + ColumnRight * ColLateral;

		const FIFFormationLocalSlot& BaseSlot = Group.LocalSlots[SlotIndex];
		const FVector FormationWorldPos = Group.AnchorLocation
			+ Forward * BaseSlot.LocalOffset.X
			+ Right * (BaseSlot.LocalOffset.Y * FMath::Clamp(Group.CurrentWidthScale, 0.25f, 1.f));
		return FMath::Lerp(FormationWorldPos, ColumnWorldPos, ColumnAlpha);
	}

	const FIFFormationLocalSlot& LocalSlot = Group.LocalSlots[SlotIndex];
	const float ScaledRight = LocalSlot.LocalOffset.Y * FMath::Clamp(Group.CurrentWidthScale, 0.25f, 1.f);
	return Group.AnchorLocation + Forward * LocalSlot.LocalOffset.X + Right * ScaledRight;
}

float UIFFormationSubsystem::ComputeSlotWorldFacingYaw(const FIFOrderGroup& Group, int32 SlotIndex) const
{
	if (Group.bUseResolvedWorldSlots && Group.ResolvedWorldSlots.IsValidIndex(SlotIndex))
	{
		return Group.ResolvedWorldSlots[SlotIndex].FacingYaw;
	}
	if (!Group.LocalSlots.IsValidIndex(SlotIndex))
	{
		return Group.AnchorFacingYaw;
	}
	return FRotator::NormalizeAxis(Group.AnchorFacingYaw + Group.LocalSlots[SlotIndex].LocalFacingOffsetDeg);
}

bool UIFFormationSubsystem::ComputeGroupAnchorPath(const FVector& Start, const FVector& Goal, TArray<FVector>& OutPathPoints) const
{
	OutPathPoints.Reset();
	UWorld* const World = GetWorld();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ANavigationData* const NavData = IsValid(NavSys) ? NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
	if (!IsValid(World) || !IsValid(NavSys) || !IsValid(NavData))
	{
		OutPathPoints.Add(Goal);
		return true;
	}

	FNavLocation ProjectedStart;
	FNavLocation ProjectedGoal;
	if (!ProjectPointToNavFloor(*NavSys, Start, ProjectedStart, FVector(200.f, 200.f, 250.f), FVector(80.f, 80.f, 75.f))
		|| !ProjectPointToNavFloor(*NavSys, Goal, ProjectedGoal, FVector(200.f, 200.f, 250.f), FVector(80.f, 80.f, 75.f)))
	{
		return false;
	}

	FPathFindingQuery Query(
		World,
		*NavData,
		ProjectedStart.Location,
		ProjectedGoal.Location,
		UNavigationQueryFilter::GetQueryFilter(*NavData, World, nullptr));
	// Reject partial paths so formations never march into the outside face of a closed wall or gate.
	Query.SetAllowPartialPaths(false);

	const FPathFindingResult Result = NavSys->FindPathSync(Query, EPathFindingMode::Regular);
	if (!Result.IsSuccessful() || !Result.Path.IsValid() || Result.Path->IsPartial() || Result.Path->GetPathPoints().IsEmpty())
	{
		return false;
	}

	const TArray<FNavPathPoint>& NavPoints = Result.Path->GetPathPoints();
	OutPathPoints.Reserve(NavPoints.Num());
	for (const FNavPathPoint& Pt : NavPoints)
	{
		OutPathPoints.Add(Pt.Location);
	}
	return true;
}

void UIFFormationSubsystem::EvaluateChokepointNarrowing(FIFOrderGroup& Group, const FVector& ForwardDir, float DecisionDt)
{
	UWorld* const World = GetWorld();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!IsValid(World) || !IsValid(NavSys) || Group.Members.Num() <= 1)
	{
		Group.CurrentWidthScale = 1.f;
		Group.bUseSingleFileColumn = false;
		return;
	}

	const float FullHalfWidth = ComputeFullFormationHalfWidth(Group);
	const float ProbeHalfSpan = FMath::Max(FullHalfWidth + ChokepointSafetyMarginCm, 140.f);
	const FVector RightDir = ForwardToRight2D(ForwardDir);

	// Check if anchor or upcoming path segment climbs stairs or traverses an elevated walkway deck.
	bool bOnStairsOrWalkway = (Group.AnchorLocation.Z > ElevatedWalkwayZThresholdCm);
	if (Group.PathPoints.IsValidIndex(Group.CurrentPathIndex))
	{
		const FVector& NextPt = Group.PathPoints[Group.CurrentPathIndex];
		const FVector& PrevPt = Group.PathPoints.IsValidIndex(Group.CurrentPathIndex - 1)
			? Group.PathPoints[Group.CurrentPathIndex - 1]
			: Group.AnchorLocation;
		if (FMath::Abs(NextPt.Z - PrevPt.Z) > StairSlopeDeltaZThresholdCm
			|| NextPt.Z > ElevatedWalkwayZThresholdCm)
		{
			bOnStairsOrWalkway = true;
		}
		if (Group.PathPoints.IsValidIndex(Group.CurrentPathIndex + 1))
		{
			const FVector& LookaheadPt = Group.PathPoints[Group.CurrentPathIndex + 1];
			if (FVector::DistSquared2D(Group.AnchorLocation, NextPt) < FMath::Square(StairApproachLookaheadCm)
				&& (FMath::Abs(LookaheadPt.Z - NextPt.Z) > StairSlopeDeltaZThresholdCm
					|| LookaheadPt.Z > ElevatedWalkwayZThresholdCm))
			{
				bOnStairsOrWalkway = true;
			}
		}
	}

	auto MeasureCorridorClearWidth = [&](const FVector& SampleOrigin, bool& bOutTwoSidedPinch) -> float
	{
		bOutTwoSidedPinch = false;
		FNavLocation ProjectedOrigin;
		if (!ProjectPointToNavFloor(*NavSys, SampleOrigin, ProjectedOrigin, FVector(90.f, 90.f, 180.f), FVector(65.f, 65.f, 75.f)))
		{
			return ProbeHalfSpan * 2.f;
		}

		FVector HitLeft = FVector::ZeroVector;
		FVector HitRight = FVector::ZeroVector;
		const bool bHitLeft = UNavigationSystemV1::NavigationRaycast(
			World, ProjectedOrigin.Location, ProjectedOrigin.Location - RightDir * ProbeHalfSpan, HitLeft);
		const bool bHitRight = UNavigationSystemV1::NavigationRaycast(
			World, ProjectedOrigin.Location, ProjectedOrigin.Location + RightDir * ProbeHalfSpan, HitRight);

		bOutTwoSidedPinch = bHitLeft && bHitRight;
		const float LeftClear = bHitLeft ? FVector::Dist2D(ProjectedOrigin.Location, HitLeft) : ProbeHalfSpan;
		const float RightClear = bHitRight ? FVector::Dist2D(ProjectedOrigin.Location, HitRight) : ProbeHalfSpan;
		return (LeftClear + RightClear) - (2.f * ChokepointSafetyMarginCm);
	};

	bool bPinchHere = false;
	bool bPinchAhead = false;
	const float WidthHere = MeasureCorridorClearWidth(Group.AnchorLocation, bPinchHere);
	const float WidthAhead = MeasureCorridorClearWidth(Group.AnchorLocation + ForwardDir * ChokepointProbeLookaheadCm, bPinchAhead);
	const float MinClearWidth = FMath::Min(WidthHere, WidthAhead);
	const bool bInTwoSidedChokepoint = bPinchHere || bPinchAhead;

	float TargetWidthScale = 1.f;
	bool bWantSingleFile = bOnStairsOrWalkway;

	if (bOnStairsOrWalkway || (bInTwoSidedChokepoint && MinClearWidth < 110.f))
	{
		TargetWidthScale = 0.20f;
		bWantSingleFile = true;
	}
	else if (bInTwoSidedChokepoint && MinClearWidth < (FullHalfWidth * 2.f))
	{
		TargetWidthScale = FMath::Clamp(MinClearWidth / FMath::Max(FullHalfWidth * 2.f, 100.f), 0.30f, 1.f);
	}

	const bool bWasSingleFile = Group.bUseSingleFileColumn;
	Group.bUseSingleFileColumn = bWantSingleFile;

	// When entering strict single-file mode (stairs/narrow ramps), order soldiers sequentially by distance
	// to the stair/chokepoint entry so they file in strictly one-by-one without side-by-side racing.
	if (bWantSingleFile && !bWasSingleFile && Group.Members.Num() > 1)
	{
		const FVector EntryRef = Group.PathPoints.IsValidIndex(Group.CurrentPathIndex)
			? Group.PathPoints[Group.CurrentPathIndex]
			: Group.AnchorLocation;

		TArray<int32, TInlineAllocator<32>> MemberOrder;
		MemberOrder.Reserve(Group.Members.Num());
		for (int32 i = 0; i < Group.Members.Num(); ++i)
		{
			MemberOrder.Add(i);
		}
		MemberOrder.Sort([&Group, &EntryRef](int32 A, int32 B)
		{
			const AIFSoldierCharacter* const SolA = Group.Members[A].Soldier.Get();
			const AIFSoldierCharacter* const SolB = Group.Members[B].Soldier.Get();
			const float DistA = IsValid(SolA) ? FVector::DistSquared2D(SolA->GetActorLocation(), EntryRef) : TNumericLimits<float>::Max();
			const float DistB = IsValid(SolB) ? FVector::DistSquared2D(SolB->GetActorLocation(), EntryRef) : TNumericLimits<float>::Max();
			return DistA < DistB;
		});
		for (int32 Rank = 0; Rank < MemberOrder.Num(); ++Rank)
		{
			Group.Members[MemberOrder[Rank]].SlotIndex = Rank;
		}
	}

	const float InterpRate = bOnStairsOrWalkway ? (WidthScaleInterpRate * 2.5f) : WidthScaleInterpRate;
	Group.CurrentWidthScale = FMath::FInterpConstantTo(Group.CurrentWidthScale, TargetWidthScale, DecisionDt, InterpRate);
	if (Group.CurrentWidthScale < 0.72f)
	{
		Group.MarchState = EIFFormationMarchState::PassingChokepoint;
	}
	else if (Group.MarchState == EIFFormationMarchState::PassingChokepoint)
	{
		Group.MarchState = EIFFormationMarchState::Marching;
	}
}

float UIFFormationSubsystem::ComputeCohesionSpeedScale(const FIFOrderGroup& Group) const
{
	if (Group.Members.Num() <= 1)
	{
		return 1.f;
	}

	TArray<float, TInlineAllocator<32>> Lags;
	Lags.Reserve(Group.Members.Num());

	for (const FIFOrderGroupMember& Member : Group.Members)
	{
		const AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
		if (!IsValid(Soldier) || Soldier->IsDead())
		{
			continue;
		}
		const FVector SlotPos = ComputeSlotWorldPosition(Group, Member.SlotIndex);
		const float Lag = FVector::Dist2D(Soldier->GetActorLocation(), SlotPos);
		// Exclude extreme outliers (> 900 cm) so one temporarily detoured unit cannot freeze the entire army.
		if (Lag < 900.f)
		{
			Lags.Add(Lag);
		}
	}

	if (Lags.IsEmpty())
	{
		return 1.f;
	}

	Lags.Sort();
	const int32 PercentileIdx = FMath::Clamp(FMath::FloorToInt(static_cast<float>(Lags.Num() - 1) * 0.80f), 0, Lags.Num() - 1);
	const float Lag80 = Lags[PercentileIdx];

	if (Lag80 <= CohesionFreeLagCm)
	{
		return 1.f;
	}
	const float Alpha = FMath::Clamp((Lag80 - CohesionFreeLagCm) / FMath::Max(CohesionMaxLagCm - CohesionFreeLagCm, 1.f), 0.f, 1.f);
	return FMath::Lerp(1.f, CohesionMinSpeedScale, Alpha);
}

bool UIFFormationSubsystem::IsStructureReachableForMelee(const FVector& FromLocation, const AIFStructure& Structure) const
{
	const FVector SurfacePt = Structure.GetClosestSurfacePoint(FromLocation);
	if (FMath::Abs(SurfacePt.Z - FromLocation.Z) <= 130.f)
	{
		return true;
	}

	const FVector ApproachPt = Structure.GetSpreadCombatApproachPoint(FromLocation, 28.f, 0.f);
	TArray<FVector> TempPath;
	return ComputeGroupAnchorPath(FromLocation, ApproachPt, TempPath);
}

bool UIFFormationSubsystem::SolveStructureFaceSlots(const FIFOrderGroup& Group, const AIFStructure& Structure, TArray<FIFFormationSlot>& OutSlots) const
{
	OutSlots.Reset();
	const int32 Count = Group.Members.Num();
	if (Count <= 0)
	{
		return false;
	}

	const FTransform StructXf = Structure.GetActorTransform();
	const FVector LocalAnchor = StructXf.InverseTransformPosition(Group.AnchorLocation);
	const FVector Extent = Structure.GetFootprintExtent();
	const float OutsideX = FMath::Abs(LocalAnchor.X) - Extent.X;
	const float OutsideY = FMath::Abs(LocalAnchor.Y) - Extent.Y;

	FVector FaceNormal = FVector::ZeroVector;
	float FaceSpan = FMath::Max(Extent.X, Extent.Y) * 2.f;
	if (OutsideX > OutsideY)
	{
		const float SignX = (LocalAnchor.X >= 0.f) ? 1.f : -1.f;
		FaceNormal = StructXf.TransformVectorNoScale(FVector(SignX, 0.f, 0.f)).GetSafeNormal2D();
		FaceSpan = Extent.Y * 2.f;
	}
	else
	{
		const float SignY = (LocalAnchor.Y >= 0.f) ? 1.f : -1.f;
		FaceNormal = StructXf.TransformVectorNoScale(FVector(0.f, SignY, 0.f)).GetSafeNormal2D();
		FaceSpan = Extent.X * 2.f;
	}

	if (FaceNormal.IsNearlyZero())
	{
		FaceNormal = (Group.AnchorLocation - Structure.GetClosestSurfacePoint2D(Group.AnchorLocation)).GetSafeNormal2D();
	}
	if (FaceNormal.IsNearlyZero())
	{
		FaceNormal = -YawToForward2D(Group.AnchorFacingYaw);
	}

	const FVector FaceTangent = ForwardToRight2D(FaceNormal);
	const FVector FaceAnchor = Structure.GetClosestSurfacePoint2D(
		Structure.GetActorLocation() + FaceNormal * (FMath::Max(Extent.X, Extent.Y) + 250.f));

	constexpr float BaseStandOffCm = 38.f;
	constexpr float LateralSpacingCm = 82.f;
	constexpr float RankSpacingCm = 86.f;

	// Spread soldiers across the full accessible face width and adjacent flanks in shallow ranks
	// (never collapsing back ranks into a narrow perpendicular column).
	const int32 FrontCols = FMath::Clamp(
		FMath::FloorToInt((FaceSpan + 110.f) / LateralSpacingCm) + 1,
		FMath::Min(Count, 3),
		FMath::Min(Count, 7));
	const int32 BackCols = FMath::Clamp(
		FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count) * 2.2f)),
		FrontCols,
		FMath::Min(Count, 7));

	UWorld* const World = GetWorld();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	OutSlots.Reserve(Count);
	int32 RankIdx = 0;
	while (OutSlots.Num() < Count)
	{
		const int32 RankCap = (RankIdx == 0) ? FrontCols : BackCols;
		const int32 ColsInRank = FMath::Min(RankCap, Count - OutSlots.Num());
		const float StandOff = BaseStandOffCm + static_cast<float>(RankIdx) * RankSpacingCm;

		TArray<int32, TInlineAllocator<32>> ColOrder;
		BuildCenterOutwardOrder(ColsInRank, ColOrder);

		for (const int32 Col : ColOrder)
		{
			if (OutSlots.Num() >= Count)
			{
				break;
			}

			const float LateralOffset = (static_cast<float>(Col) - 0.5f * static_cast<float>(ColsInRank - 1)) * LateralSpacingCm;
			FVector CandidatePos = FaceAnchor + FaceNormal * StandOff + FaceTangent * LateralOffset;

			if (IsValid(NavSys))
			{
				FNavLocation Projected;
				if (NavSys->ProjectPointToNavigation(CandidatePos, Projected, FVector(90.f, 90.f, 180.f))
					&& FVector::DotProduct(Projected.Location - FaceAnchor, FaceNormal) > -10.f)
				{
					CandidatePos = Projected.Location;
				}
				else if (NavSys->ProjectPointToNavigation(FaceAnchor + FaceNormal * StandOff, Projected, FVector(120.f, 120.f, 180.f)))
				{
					CandidatePos = Projected.Location;
				}
			}

			const FVector ToSurface = (Structure.GetClosestSurfacePoint2D(CandidatePos) - CandidatePos).GetSafeNormal2D();
			FIFFormationSlot Slot;
			Slot.Location = CandidatePos;
			Slot.FacingYaw = ToSurface.IsNearlyZero() ? (-FaceNormal).Rotation().Yaw : ToSurface.Rotation().Yaw;
			OutSlots.Add(Slot);
		}

		++RankIdx;
	}
	return !OutSlots.IsEmpty();
}

bool UIFFormationSubsystem::IssueGroupMoveOrder(
	int32 GroupId,
	const FVector& AnchorPoint,
	const FVector& DragEndPoint,
	bool bIsDrag,
	const FVector& FallbackForward,
	EIFTacticalFormationType FormationType,
	FVector& OutFormationCenter)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	UWorld* const World = GetWorld();
	if (!Group || !IsValid(World) || Group->Members.IsEmpty())
	{
		return false;
	}

	FIFFormationSolveParams Params;
	Params.FormationType = FormationType;
	Params.UnitCount = Group->Members.Num();
	Params.AnchorPoint = AnchorPoint;
	Params.DragEndPoint = DragEndPoint;
	Params.bIsDrag = bIsDrag;
	Params.SquadCentroid = Group->AnchorLocation;
	Params.CameraForward = FallbackForward;
	Params.LateralSpacing = DefaultLateralSpacingCm;
	Params.RankSpacing = DefaultRankSpacingCm;
	Params.LineAspectRatio = DefaultLineAspectRatio;
	Params.MinLineColumns = DefaultMinLineColumns;
	Params.MaxLineColumns = DefaultMaxLineColumns;
	Params.MinShapeRadius = DefaultMinCircleRadiusCm;
	Params.MaxShapeRadius = DefaultMaxCircleRadiusCm;

	TArray<FIFFormationSlot> DestSlots;
	OutFormationCenter = AnchorPoint;
	if (!FIFFormationSolver::SolveFormation(World, Params, DestSlots, OutFormationCenter))
	{
		return false;
	}

	Group->FormationType = FormationType;
	Group->OrderType = EIFFormationOrderType::Move;
	Group->OrderTargetActor.Reset();
	Group->OrderTargetGroupId = INDEX_NONE;
	Group->bUseCustomDragWidth = bIsDrag && (FormationType == EIFTacticalFormationType::Line);
	Group->CustomDragWidth = bIsDrag ? FVector::Dist2D(AnchorPoint, DragEndPoint) : 0.f;
	Group->CustomShapeRadius = (bIsDrag && FormationType == EIFTacticalFormationType::Circle)
		? FVector::Dist2D(AnchorPoint, DragEndPoint) : 0.f;
	// Compute canonical destination formation forward directly from order geometry (never from DestSlots[0],
	// which can shift if candidate 0 was rejected near an obstacle or in a Circle ring).
	FVector DestForward = (OutFormationCenter - Group->AnchorLocation).GetSafeNormal2D();
	if (FVector::DistSquared2D(OutFormationCenter, Group->AnchorLocation) < FMath::Square(50.f))
	{
		DestForward = FallbackForward.GetSafeNormal2D();
	}
	if (bIsDrag)
	{
		const FVector DragVec = (DragEndPoint - AnchorPoint).GetSafeNormal2D();
		if (!DragVec.IsNearlyZero()
			&& (FormationType == EIFTacticalFormationType::Line || FormationType == EIFTacticalFormationType::Square))
		{
			// Standard Total War / Mount & Blade convention: drag Left-to-Right = front rank, face perpendicular forward.
			DestForward = FVector(DragVec.Y, -DragVec.X, 0.f).GetSafeNormal2D();
		}
	}
	const float ResolvedDestYaw = DestForward.IsNearlyZero() ? Group->AnchorFacingYaw : DestForward.Rotation().Yaw;

	Group->DestinationLocation = OutFormationCenter;
	Group->DestinationFacingYaw = ResolvedDestYaw;
	Group->ResolvedWorldSlots = MoveTemp(DestSlots);
	Group->CurrentWidthScale = 1.f;
	Group->bUseSingleFileColumn = false;
	Group->CurrentCohesionScale = 1.f;

	for (FIFOrderGroupMember& Member : Group->Members)
	{
		Member.CombatTarget.Reset();
		Member.TargetLockedUntilTime = 0.f;
		Member.bHasIssuedMoveGoal = false;
		Member.StallElapsedSeconds = 0.f;
	}

	if (!ComputeGroupAnchorPath(Group->AnchorLocation, Group->DestinationLocation, Group->PathPoints))
	{
		Group->MarchState = EIFFormationMarchState::Blocked;
		Group->CurrentPathIndex = 0;
		Group->bUseResolvedWorldSlots = false;
		for (FIFOrderGroupMember& Member : Group->Members)
		{
			if (AIFSoldierCharacter* const Soldier = Member.Soldier.Get())
			{
				if (AIFSoldierAIController* const AI = Soldier->GetSoldierController())
				{
					AI->CommandStopMovement();
				}
			}
		}
		UE_LOG(LogIronField, Log, TEXT("[IF-Formation] OrderGroup #%d Move order BLOCKED (no complete path)."), Group->GroupId);
		return true;
	}

	// Short unobstructed local move (<= 450 cm): step directly into final projected destination slots without a travel phase.
	const float DirectDist = FVector::Dist2D(Group->AnchorLocation, Group->DestinationLocation);
	const bool bSameElevation = FMath::Abs(Group->AnchorLocation.Z - Group->DestinationLocation.Z) <= StairSlopeDeltaZThresholdCm;
	if (DirectDist <= DirectReformMaxDistCm && Group->PathPoints.Num() <= 2 && bSameElevation)
	{
		Group->AnchorLocation = Group->DestinationLocation;
		Group->AnchorFacingYaw = Group->DestinationFacingYaw;
		Group->bUseResolvedWorldSlots = true;
		Group->CurrentPathIndex = Group->PathPoints.Num();
		Group->MarchState = EIFFormationMarchState::Marching;
		RebuildLocalSlotsForGroup(*Group, true);
		return true;
	}

	// Anchor starts at current centroid and marches along PathPoints while keeping formation cohesion.
	Group->bUseResolvedWorldSlots = false;
	Group->CurrentPathIndex = (Group->PathPoints.Num() > 1) ? 1 : 0;
	if (Group->PathPoints.IsValidIndex(Group->CurrentPathIndex))
	{
		const FVector InitDir = (Group->PathPoints[Group->CurrentPathIndex] - Group->AnchorLocation).GetSafeNormal2D();
		if (!InitDir.IsNearlyZero())
		{
			Group->AnchorFacingYaw = InitDir.Rotation().Yaw;
		}
	}
	Group->MarchState = EIFFormationMarchState::Marching;
	RebuildLocalSlotsForGroup(*Group, true);
	return true;
}

bool UIFFormationSubsystem::IssueGroupAttackOrder(
	int32 GroupId,
	AActor* TargetActor,
	EIFTacticalFormationType FormationType)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group || Group->Members.IsEmpty() || !IsValid(TargetActor))
	{
		return false;
	}

	AIFSoldierCharacter* const LeadSoldier = Group->Members[0].Soldier.Get();
	if (!IsValid(LeadSoldier))
	{
		return false;
	}

	AActor* ResolvedTarget = TargetActor;
	if (AIFStructure* const TargetStruct = Cast<AIFStructure>(ResolvedTarget))
	{
		if (const AIFGateDoor* const GateDoor = Cast<AIFGateDoor>(TargetStruct); IsValid(GateDoor) && GateDoor->IsGateOpen())
		{
			return false;
		}
		if (!IsStructureReachableForMelee(Group->AnchorLocation, *TargetStruct))
		{
			AIFStructure* const Host = TargetStruct->GetHostStructure();
			if (IsValid(Host) && IsValidCombatTarget(LeadSoldier, Host))
			{
				ResolvedTarget = Host;
			}
			else
			{
				Group->MarchState = EIFFormationMarchState::Blocked;
				return false;
			}
		}
	}

	if (!IsValidCombatTarget(LeadSoldier, ResolvedTarget))
	{
		return false;
	}

	Group->FormationType = FormationType;
	Group->bUseCustomDragWidth = false;
	Group->CustomDragWidth = 0.f;
	Group->CustomShapeRadius = 0.f;
	Group->OrderTargetActor = ResolvedTarget;
	Group->OrderTargetGroupId = INDEX_NONE;
	Group->CurrentWidthScale = 1.f;
	Group->bUseSingleFileColumn = false;

	for (FIFOrderGroupMember& Member : Group->Members)
	{
		Member.CombatTarget.Reset();
		Member.TargetLockedUntilTime = 0.f;
		Member.bHasIssuedMoveGoal = false;
		Member.StallElapsedSeconds = 0.f;
	}

	if (const AIFStructure* const Structure = Cast<AIFStructure>(ResolvedTarget))
	{
		Group->OrderType = EIFFormationOrderType::AttackStructure;
		SolveStructureFaceSlots(*Group, *Structure, Group->ResolvedWorldSlots);
		Group->bUseResolvedWorldSlots = !Group->ResolvedWorldSlots.IsEmpty();
		Group->DestinationLocation = Group->bUseResolvedWorldSlots
			? Group->ResolvedWorldSlots[0].Location
			: Structure->GetClosestSurfacePoint2D(Group->AnchorLocation);
		const FVector ToStruct = (Structure->GetActorLocation() - Group->AnchorLocation).GetSafeNormal2D();
		Group->AnchorFacingYaw = ToStruct.IsNearlyZero() ? Group->AnchorFacingYaw : ToStruct.Rotation().Yaw;
		Group->DestinationFacingYaw = Group->AnchorFacingYaw;

		RebuildLocalSlotsForGroup(*Group, true);
		if (!ComputeGroupAnchorPath(Group->AnchorLocation, Group->DestinationLocation, Group->PathPoints))
		{
			Group->MarchState = EIFFormationMarchState::Blocked;
			return true;
		}
		Group->CurrentPathIndex = (Group->PathPoints.Num() > 1) ? 1 : 0;
		Group->MarchState = EIFFormationMarchState::Marching;
		return true;
	}

	if (const AIFSoldierCharacter* const EnemySoldier = Cast<AIFSoldierCharacter>(ResolvedTarget))
	{
		const int32 EnemyGroupId = EnemySoldier->GetOrderGroupId();
		if (EnemyGroupId != INDEX_NONE && FindGroup(EnemyGroupId) != nullptr)
		{
			Group->OrderType = EIFFormationOrderType::AttackGroup;
			Group->OrderTargetGroupId = EnemyGroupId;
		}
		else
		{
			Group->OrderType = EIFFormationOrderType::AttackTarget;
		}
	}
	else
	{
		Group->OrderType = EIFFormationOrderType::AttackTarget;
	}

	Group->bUseResolvedWorldSlots = false;
	Group->ResolvedWorldSlots.Reset();
	const FVector ToTarget = (ResolvedTarget->GetActorLocation() - Group->AnchorLocation).GetSafeNormal2D();
	Group->AnchorFacingYaw = ToTarget.IsNearlyZero() ? Group->AnchorFacingYaw : ToTarget.Rotation().Yaw;
	Group->DestinationLocation = ResolvedTarget->GetActorLocation();
	Group->DestinationFacingYaw = Group->AnchorFacingYaw;
	RebuildLocalSlotsForGroup(*Group, true);

	if (!ComputeGroupAnchorPath(Group->AnchorLocation, Group->DestinationLocation, Group->PathPoints))
	{
		Group->MarchState = EIFFormationMarchState::Blocked;
		return true;
	}

	Group->CurrentPathIndex = (Group->PathPoints.Num() > 1) ? 1 : 0;
	Group->MarchState = EIFFormationMarchState::Marching;
	return true;
}

bool UIFFormationSubsystem::IssueGroupHoldOrder(int32 GroupId)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group || Group->Members.IsEmpty())
	{
		return false;
	}

	FVector Centroid = FVector::ZeroVector;
	int32 Alive = 0;
	for (const FIFOrderGroupMember& Member : Group->Members)
	{
		if (const AIFSoldierCharacter* const Soldier = Member.Soldier.Get(); IsValid(Soldier) && Soldier->IsAlive())
		{
			Centroid += Soldier->GetActorLocation();
			++Alive;
		}
	}
	if (Alive > 0)
	{
		Group->AnchorLocation = ResolveNavFloorAnchor(GetWorld(), Centroid / static_cast<float>(Alive));
	}

	Group->OrderType = EIFFormationOrderType::Hold;
	Group->MarchState = EIFFormationMarchState::IdleHolding;
	Group->OrderTargetActor.Reset();
	Group->OrderTargetGroupId = INDEX_NONE;
	Group->bUseResolvedWorldSlots = false;
	Group->ResolvedWorldSlots.Reset();
	Group->PathPoints.Reset();
	Group->CurrentPathIndex = 0;
	Group->CurrentWidthScale = 1.f;
	Group->bUseSingleFileColumn = false;
	Group->CurrentCohesionScale = 1.f;
	RebuildLocalSlotsForGroup(*Group, true);
	return true;
}

bool UIFFormationSubsystem::IssueGroupFollowOrder(int32 GroupId, AActor* TargetActor, float FollowDistance)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group || Group->Members.IsEmpty() || !IsValid(TargetActor))
	{
		return false;
	}

	Group->OrderType = EIFFormationOrderType::Follow;
	Group->MarchState = EIFFormationMarchState::Marching;
	Group->OrderTargetActor = TargetActor;
	Group->OrderTargetGroupId = INDEX_NONE;
	Group->FollowDistance = FMath::Max(FollowDistance, 120.f);
	Group->bUseResolvedWorldSlots = false;
	Group->ResolvedWorldSlots.Reset();
	Group->CurrentWidthScale = 1.f;
	Group->bUseSingleFileColumn = false;
	RebuildLocalSlotsForGroup(*Group, true);
	return true;
}

bool UIFFormationSubsystem::SetGroupFormation(int32 GroupId, EIFTacticalFormationType FormationType)
{
	FIFOrderGroup* const Group = FindGroup(GroupId);
	if (!Group)
	{
		return false;
	}

	Group->FormationType = FormationType;
	Group->bUseCustomDragWidth = false;
	Group->bUseResolvedWorldSlots = false;
	Group->ResolvedWorldSlots.Reset();
	RebuildLocalSlotsForGroup(*Group, true);
	return true;
}

void UIFFormationSubsystem::Tick(float DeltaTime)
{
	const float Dt = FMath::Min(DeltaTime, 0.05f);
	if (Dt <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	if (bPendingInitialCluster)
	{
		ClusterInitialUnassignedSoldiers();
	}

	PruneDeadMembersAndEmptyGroups();

	const UWorld* const World = GetWorld();
	const float Now = IsValid(World) ? World->GetTimeSeconds() : 0.f;

	bool bAnyUnitSep = false;
	bool bAnyHero = false;
	bool bAnyIdleUnit = false;
	BuildSpatialHash(bAnyUnitSep, bAnyHero, bAnyIdleUnit);

	DecisionAccumulatorSeconds += Dt;
	if (DecisionAccumulatorSeconds >= DecisionIntervalSeconds)
	{
		const float DecisionDt = DecisionAccumulatorSeconds;
		DecisionAccumulatorSeconds = 0.f;
		UpdateGroupDecisions(Now, DecisionDt);
	}

	TickActiveMeleeAttacks(Now, Dt);
	RunFriendlySeparationAndHeroParting(Dt, bAnyUnitSep, bAnyHero, bAnyIdleUnit);

	if (CVarIFDebugFormations.GetValueOnGameThread() > 0)
	{
		DrawFormationDebug();
	}
}

void UIFFormationSubsystem::BuildSpatialHash(bool& bOutAnyUnitSep, bool& bOutAnyHero, bool& bOutAnyIdleUnit)
{
	bOutAnyUnitSep = false;
	bOutAnyHero = false;
	bOutAnyIdleUnit = false;

	CachedUnits.Reset();
	CachedUnits.Reserve(RegisteredCharacters.Num());

	for (int32 i = RegisteredCharacters.Num() - 1; i >= 0; --i)
	{
		AIFBaseCharacter* const Char = RegisteredCharacters[i].Get();
		if (!IsValid(Char))
		{
			RegisteredCharacters.RemoveAtSwap(i, EAllowShrinking::No);
			continue;
		}
		if (Char->IsDead())
		{
			continue;
		}

		FUnitSnapshot Snap;
		Snap.Character = Char;
		Snap.Location = Char->GetActorLocation();
		const FVector Vel = Char->GetVelocity();
		Snap.Velocity2D = FVector(Vel.X, Vel.Y, 0.f);
		Snap.CapsuleRadius = IsValid(Char->GetCapsuleComponent())
			? Char->GetCapsuleComponent()->GetScaledCapsuleRadius()
			: 28.f;
		Snap.TeamId = Char->GetGenericTeamId().GetId();
		Snap.SeparationParity = static_cast<uint8>(Char->GetUniqueID() & 1U);
		Snap.bIsHero = Char->IsCommanderHero();

		if (Snap.bIsHero)
		{
			bOutAnyHero = true;
			Snap.bHeroMoving = (Snap.Velocity2D.SizeSquared2D() > 25.f)
				|| (Char->GetLastMovementInputVector().SizeSquared2D() > 0.01f);
		}
		else if (const AIFSoldierCharacter* const Soldier = Cast<AIFSoldierCharacter>(Char))
		{
			const UIFCombatComponent* const Combat = Soldier->GetCombatComponent();
			const bool bMidSwing = IsValid(Combat) && Combat->IsAttacking();
			if (!bMidSwing)
			{
				const bool bMoving = Snap.Velocity2D.SizeSquared2D() > 25.f;
				const FIFOrderGroup* const OwnGroup = FindGroup(Soldier->GetOrderGroupId());
				const bool bInSingleFileColumn = (OwnGroup != nullptr) && OwnGroup->bUseSingleFileColumn;
				const bool bOnStairsOrElevated = (Snap.Location.Z > ElevatedSeparationSuppressZCm);
				// Suppress lateral friendly separation on stairs/narrow single-file ramps so soldiers never shove
				// each other sideways off the narrow WallStairs NavMesh strip.
				Snap.bReceivesUnitSeparation = bMoving && !bInSingleFileColumn && !bOnStairsOrElevated;
				Snap.bReceivesHeroParting = true;
				bOutAnyUnitSep |= Snap.bReceivesUnitSeparation;
				bOutAnyIdleUnit |= !bMoving;
			}
		}

		CachedUnits.Add(Snap);
	}

	SpatialCellHead.Reset();
	NextUnitInCell.SetNumUninitialized(CachedUnits.Num(), EAllowShrinking::No);
	for (int32 Idx = 0; Idx < CachedUnits.Num(); ++Idx)
	{
		int32& Head = SpatialCellHead.FindOrAdd(ToCellCoord(CachedUnits[Idx].Location), INDEX_NONE);
		NextUnitInCell[Idx] = Head;
		Head = Idx;
	}
}

void UIFFormationSubsystem::UpdateGroupDecisions(float Now, float DecisionDt)
{
	ActiveAttackerCounts.Reset();
	for (const FIFOrderGroup& Group : OrderGroups)
	{
		for (const FIFOrderGroupMember& Member : Group.Members)
		{
			if (AActor* const Target = Member.CombatTarget.Get(); IsValid(Target))
			{
				uint8& Count = ActiveAttackerCounts.FindOrAdd(TObjectKey<AActor>(Target), 0);
				if (Count < 255)
				{
					++Count;
				}
			}
		}
	}

	for (FIFOrderGroup& Group : OrderGroups)
	{
		UpdateGroupMarchAndOrders(Group, Now, DecisionDt);
		UpdateGroupMemberCombatAndMove(Group, Now, DecisionDt);
	}
}

void UIFFormationSubsystem::UpdateGroupMarchAndOrders(FIFOrderGroup& Group, float, float DecisionDt)
{
	if (Group.Members.IsEmpty() || Group.MarchState == EIFFormationMarchState::Blocked)
	{
		return;
	}

	// Single-path anchor marching with cohesion throttling and chokepoint/gate/stair column narrowing.
	if (Group.OrderType == EIFFormationOrderType::Move)
	{
		if (Group.bUseResolvedWorldSlots)
		{
			Group.CurrentWidthScale = FMath::FInterpConstantTo(Group.CurrentWidthScale, 1.f, DecisionDt, WidthScaleInterpRate);
			Group.bUseSingleFileColumn = false;
			Group.CurrentCohesionScale = 1.f;
			return;
		}

		if (!Group.PathPoints.IsValidIndex(Group.CurrentPathIndex))
		{
			Group.AnchorLocation = Group.DestinationLocation;
			Group.AnchorFacingYaw = Group.DestinationFacingYaw;
			Group.bUseResolvedWorldSlots = true;
			Group.CurrentWidthScale = 1.f;
			Group.bUseSingleFileColumn = false;
			Group.CurrentCohesionScale = 1.f;
			RebuildLocalSlotsForGroup(Group, true);
			return;
		}

		// Advance through waypoints that the anchor has already reached.
		while (Group.PathPoints.IsValidIndex(Group.CurrentPathIndex))
		{
			const bool bIsFinal = (Group.CurrentPathIndex == Group.PathPoints.Num() - 1);
			const float AdvanceRadius = bIsFinal ? FinalArrivalRadiusCm : WaypointAdvanceRadiusCm;
			const FVector& Waypoint = Group.PathPoints[Group.CurrentPathIndex];
			if (FVector::DistSquared2D(Group.AnchorLocation, Waypoint) <= FMath::Square(AdvanceRadius)
				&& FMath::Abs(Group.AnchorLocation.Z - Waypoint.Z) <= 90.f)
			{
				++Group.CurrentPathIndex;
				if (bIsFinal)
				{
					Group.AnchorLocation = Group.DestinationLocation;
					Group.AnchorFacingYaw = Group.DestinationFacingYaw;
					Group.bUseResolvedWorldSlots = true;
					Group.CurrentWidthScale = 1.f;
					Group.bUseSingleFileColumn = false;
					Group.CurrentCohesionScale = 1.f;
					RebuildLocalSlotsForGroup(Group, true);
					return;
				}
			}
			else
			{
				break;
			}
		}

		const FVector& ActiveWaypoint = Group.PathPoints[Group.CurrentPathIndex];
		const FVector ToWaypoint = ActiveWaypoint - Group.AnchorLocation;
		const FVector MoveDir2D = ToWaypoint.GetSafeNormal2D();
		if (!MoveDir2D.IsNearlyZero())
		{
			const float TargetYaw = MoveDir2D.Rotation().Yaw;
			const float DeltaYaw = FRotator::NormalizeAxis(TargetYaw - Group.AnchorFacingYaw);
			const float MaxStepYaw = AnchorTurnRateDegPerSec * DecisionDt;
			Group.AnchorFacingYaw = FRotator::NormalizeAxis(Group.AnchorFacingYaw + FMath::Clamp(DeltaYaw, -MaxStepYaw, MaxStepYaw));
			EvaluateChokepointNarrowing(Group, MoveDir2D, DecisionDt);
		}

		const FIFFormationTraitEntry Traits = GetTraitsForFormation(Group.FormationType);
		Group.CurrentCohesionScale = ComputeCohesionSpeedScale(Group);
		const float EffectiveAnchorSpeed = BaseMarchSpeedCmPerSec * Traits.SpeedMultiplier * Group.CurrentCohesionScale;
		const float DistToWaypoint = ToWaypoint.Size2D();
		const float Step2D = FMath::Min(DistToWaypoint, EffectiveAnchorSpeed * DecisionDt);

		if (DistToWaypoint > KINDA_SMALL_NUMBER)
		{
			const float Fraction = Step2D / DistToWaypoint;
			Group.AnchorLocation.X += ToWaypoint.X * Fraction;
			Group.AnchorLocation.Y += ToWaypoint.Y * Fraction;
			Group.AnchorLocation.Z += ToWaypoint.Z * Fraction;
		}
		return;
	}

	if (Group.OrderType == EIFFormationOrderType::Follow)
	{
		AActor* const Followed = Group.OrderTargetActor.Get();
		const AIFBaseCharacter* const FollowedChar = Cast<AIFBaseCharacter>(Followed);
		if (!IsValid(Followed) || (IsValid(FollowedChar) && FollowedChar->IsDead()))
		{
			IssueGroupHoldOrder(Group.GroupId);
			return;
		}

		const FVector FollowedLoc = Followed->GetActorLocation();
		const FVector FollowedFwd = Followed->GetActorForwardVector().GetSafeNormal2D();
		const FVector DesiredAnchor = ResolveNavFloorAnchor(
			GetWorld(),
			FollowedLoc - (FollowedFwd.IsNearlyZero() ? FVector::ForwardVector : FollowedFwd) * Group.FollowDistance);
		if (FVector::DistSquared2D(Group.AnchorLocation, DesiredAnchor) > FMath::Square(90.f))
		{
			Group.AnchorLocation = DesiredAnchor;
			Group.AnchorFacingYaw = Followed->GetActorRotation().Yaw;
			Group.MarchState = EIFFormationMarchState::Marching;
		}
		return;
	}

	if (Group.OrderType == EIFFormationOrderType::AttackGroup || Group.OrderType == EIFFormationOrderType::AttackTarget)
	{
		FVector GoalLoc = FVector::ZeroVector;
		bool bTargetStillValid = false;

		if (Group.OrderType == EIFFormationOrderType::AttackGroup)
		{
			if (const FIFOrderGroup* const EnemyGroup = FindGroup(Group.OrderTargetGroupId); EnemyGroup && EnemyGroup->CountAliveMembers() > 0)
			{
				FVector EnemyCentroid = FVector::ZeroVector;
				int32 AliveCount = 0;
				for (const FIFOrderGroupMember& EnemyMember : EnemyGroup->Members)
				{
					if (const AIFSoldierCharacter* const E = EnemyMember.Soldier.Get(); IsValid(E) && E->IsAlive())
					{
						EnemyCentroid += E->GetActorLocation();
						++AliveCount;
					}
				}
				if (AliveCount > 0)
				{
					GoalLoc = EnemyCentroid / static_cast<float>(AliveCount);
					bTargetStillValid = true;
				}
			}
		}

		if (!bTargetStillValid)
		{
			AActor* const TargetActor = Group.OrderTargetActor.Get();
			AIFSoldierCharacter* const Lead = Group.Members[0].Soldier.Get();
			if (IsValid(Lead) && IsValidCombatTarget(Lead, TargetActor))
			{
				GoalLoc = TargetActor->GetActorLocation();
				bTargetStillValid = true;
			}
		}

		if (!bTargetStillValid)
		{
			IssueGroupHoldOrder(Group.GroupId);
			return;
		}

		const FVector ToEnemy = (GoalLoc - Group.AnchorLocation).GetSafeNormal2D();
		if (!ToEnemy.IsNearlyZero())
		{
			const float DeltaYaw = FRotator::NormalizeAxis(ToEnemy.Rotation().Yaw - Group.AnchorFacingYaw);
			const float MaxStepYaw = AnchorTurnRateDegPerSec * DecisionDt;
			Group.AnchorFacingYaw = FRotator::NormalizeAxis(Group.AnchorFacingYaw + FMath::Clamp(DeltaYaw, -MaxStepYaw, MaxStepYaw));
			EvaluateChokepointNarrowing(Group, ToEnemy, DecisionDt);
		}

		const FVector DesiredBattleLine = GoalLoc - (ToEnemy.IsNearlyZero() ? FVector::ForwardVector : ToEnemy) * 140.f;
		const float DistToLine = FVector::Dist2D(Group.AnchorLocation, DesiredBattleLine);

		// Recompute nav path when enemy group/target moves significantly so attacking formations route around walls/gates.
		if (Group.PathPoints.IsEmpty() || FVector::DistSquared2D(Group.DestinationLocation, DesiredBattleLine) > FMath::Square(AttackRepathGoalShiftCm))
		{
			Group.DestinationLocation = DesiredBattleLine;
			if (ComputeGroupAnchorPath(Group.AnchorLocation, DesiredBattleLine, Group.PathPoints))
			{
				Group.CurrentPathIndex = (Group.PathPoints.Num() > 1) ? 1 : 0;
			}
			else
			{
				Group.PathPoints.Reset();
				Group.CurrentPathIndex = 0;
			}
		}

		const bool bFrontContact = (DistToLine <= FrontRankContactRadiusCm)
			|| HasFrontRankHostileContact(Group, FrontRankContactRadiusCm);
		const FIFFormationTraitEntry Traits = GetTraitsForFormation(Group.FormationType);
		Group.CurrentCohesionScale = ComputeCohesionSpeedScale(Group);
		const float EffectiveSpeed = BaseMarchSpeedCmPerSec * Traits.SpeedMultiplier * Group.CurrentCohesionScale;

		if (bFrontContact)
		{
			Group.MarchState = EIFFormationMarchState::Engaged;
		}
		else
		{
			Group.MarchState = EIFFormationMarchState::Marching;
		}

		if (DistToLine > 60.f)
		{
			while (Group.PathPoints.IsValidIndex(Group.CurrentPathIndex))
			{
				const FVector& Waypoint = Group.PathPoints[Group.CurrentPathIndex];
				if (FVector::DistSquared2D(Group.AnchorLocation, Waypoint) <= FMath::Square(WaypointAdvanceRadiusCm)
					&& FMath::Abs(Group.AnchorLocation.Z - Waypoint.Z) <= 90.f)
				{
					++Group.CurrentPathIndex;
				}
				else
				{
					break;
				}
			}

			const FVector StepTarget = Group.PathPoints.IsValidIndex(Group.CurrentPathIndex)
				? Group.PathPoints[Group.CurrentPathIndex]
				: DesiredBattleLine;
			const FVector ToStep = StepTarget - Group.AnchorLocation;
			const float DistToStep = ToStep.Size2D();
			if (DistToStep > KINDA_SMALL_NUMBER)
			{
				const float Step = FMath::Min(DistToStep, EffectiveSpeed * DecisionDt);
				const float Fraction = Step / DistToStep;
				Group.AnchorLocation.X += ToStep.X * Fraction;
				Group.AnchorLocation.Y += ToStep.Y * Fraction;
				Group.AnchorLocation.Z += ToStep.Z * Fraction;
			}
		}
		return;
	}

	if (Group.OrderType == EIFFormationOrderType::AttackStructure)
	{
		AIFStructure* const Structure = Cast<AIFStructure>(Group.OrderTargetActor.Get());
		AIFSoldierCharacter* const Lead = Group.Members[0].Soldier.Get();
		if (!IsValid(Lead) || !IsValid(Structure) || !IsValidCombatTarget(Lead, Structure))
		{
			IssueGroupHoldOrder(Group.GroupId);
			return;
		}
		Group.MarchState = EIFFormationMarchState::Engaged;
	}
}

bool UIFFormationSubsystem::HasFrontRankHostileContact(const FIFOrderGroup& Group, float ContactRadiusCm) const
{
	const uint8 OwnTeam = Group.TeamId.GetId();
	const float ContactRadiusSq = FMath::Square(ContactRadiusCm);
	const int32 CellSpan = FMath::Max(1, FMath::CeilToInt(ContactRadiusCm / GridCellSizeCm));

	for (const FIFOrderGroupMember& Member : Group.Members)
	{
		const int32 RankIdx = Group.LocalSlots.IsValidIndex(Member.SlotIndex)
			? Group.LocalSlots[Member.SlotIndex].RankIndex
			: 0;
		if (RankIdx != 0)
		{
			continue;
		}

		const AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
		if (!IsValid(Soldier) || Soldier->IsDead())
		{
			continue;
		}

		const FVector SoldierLoc = Soldier->GetActorLocation();
		const FIntPoint CenterCell = ToCellCoord(SoldierLoc);
		for (int32 DX = -CellSpan; DX <= CellSpan; ++DX)
		{
			for (int32 DY = -CellSpan; DY <= CellSpan; ++DY)
			{
				const int32* const HeadPtr = SpatialCellHead.Find(FIntPoint(CenterCell.X + DX, CenterCell.Y + DY));
				if (!HeadPtr)
				{
					continue;
				}
				for (int32 UnitIdx = *HeadPtr; UnitIdx != INDEX_NONE; UnitIdx = NextUnitInCell[UnitIdx])
				{
					const FUnitSnapshot& Other = CachedUnits[UnitIdx];
					if (Other.TeamId == OwnTeam || Other.TeamId == IFTeamIds::Neutral || !IsValid(Other.Character))
					{
						continue;
					}
					if (FMath::Abs(Other.Location.Z - SoldierLoc.Z) > Soldier->GetMaxMeleeVerticalDistance())
					{
						continue;
					}
					if (FVector::DistSquared2D(SoldierLoc, Other.Location) <= ContactRadiusSq
						&& IsValidCombatTarget(Soldier, Other.Character))
					{
						return true;
					}
				}
			}
		}
	}
	return false;
}

AActor* UIFFormationSubsystem::AcquireBestTargetForMember(
	const FIFOrderGroup& Group,
	const FIFOrderGroupMember& Member,
	const FVector& SlotWorldPos,
	float EngageRadius,
	float MaxSlotLeash,
	float Now)
{
	const AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
	if (!IsValid(Soldier))
	{
		return nullptr;
	}

	const float MaxSlotLeashSq = FMath::Square(MaxSlotLeash);
	if (AActor* const Existing = Member.CombatTarget.Get();
		IsValid(Existing) && IsValidCombatTarget(Soldier, Existing))
	{
		const float DistFromSlotSq = FVector::DistSquared2D(SlotWorldPos, Existing->GetActorLocation());
		const float DistToSelf = Soldier->GetHorizontalDistanceToTarget(Existing);
		const float MaxStickDist = FMath::Max(EngageRadius * 1.15f, Soldier->GetMaxMeleeEngagementRange(Existing) + 45.f);
		// Respect strict slot leash even during sticky target lock so holding/back-rank soldiers never scatter.
		if (DistFromSlotSq <= MaxSlotLeashSq && DistToSelf <= MaxStickDist && Now < Member.TargetLockedUntilTime)
		{
			return Existing;
		}
	}

	const uint8 OwnTeam = Group.TeamId.GetId();
	const FVector SoldierLoc = Soldier->GetActorLocation();
	const float EngageRadiusSq = FMath::Square(EngageRadius);
	const int32 CellSpan = FMath::Max(1, FMath::CeilToInt(FMath::Max(EngageRadius, MaxSlotLeash) / GridCellSizeCm));
	const FIntPoint CenterCell = ToCellCoord(SlotWorldPos);

	AActor* BestCandidate = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (int32 DX = -CellSpan; DX <= CellSpan; ++DX)
	{
		for (int32 DY = -CellSpan; DY <= CellSpan; ++DY)
		{
			const int32* const HeadPtr = SpatialCellHead.Find(FIntPoint(CenterCell.X + DX, CenterCell.Y + DY));
			if (!HeadPtr)
			{
				continue;
			}

			for (int32 UnitIdx = *HeadPtr; UnitIdx != INDEX_NONE; UnitIdx = NextUnitInCell[UnitIdx])
			{
				const FUnitSnapshot& Other = CachedUnits[UnitIdx];
				if (Other.TeamId == OwnTeam || Other.TeamId == IFTeamIds::Neutral || !IsValid(Other.Character))
				{
					continue;
				}
				if (FMath::Abs(Other.Location.Z - SoldierLoc.Z) > Soldier->GetMaxMeleeVerticalDistance())
				{
					continue;
				}
				// Enforce strict slot leash so holding and back-rank units never abandon formation to chase.
				if (FVector::DistSquared2D(SlotWorldPos, Other.Location) > MaxSlotLeashSq)
				{
					continue;
				}
				if (FVector::DistSquared2D(SlotWorldPos, Other.Location) > EngageRadiusSq
					&& FVector::DistSquared2D(SoldierLoc, Other.Location) > EngageRadiusSq)
				{
					continue;
				}
				if (!IsValidCombatTarget(Soldier, Other.Character))
				{
					continue;
				}

				const bool bIsExistingTarget = (Other.Character == Member.CombatTarget.Get());
				const uint8 CurrentAttackers = ActiveAttackerCounts.FindRef(TObjectKey<AActor>(Other.Character));
				const uint8 EffectiveAttackers = (bIsExistingTarget && CurrentAttackers > 0)
					? (CurrentAttackers - 1)
					: CurrentAttackers;

				const float SaturationPenalty = (EffectiveAttackers >= SoftMaxAttackersPerTarget)
					? (350.f + static_cast<float>(EffectiveAttackers) * 200.f)
					: (static_cast<float>(EffectiveAttackers) * 95.f);

				const float HysteresisBonus = bIsExistingTarget ? -ExistingTargetHysteresisBonusCm : 0.f;
				const float Score = FVector::Dist2D(SoldierLoc, Other.Location) + SaturationPenalty + HysteresisBonus;
				if (Score < BestScore)
				{
					BestScore = Score;
					BestCandidate = Other.Character;
				}
			}
		}
	}

	return BestCandidate;
}

void UIFFormationSubsystem::UpdateGroupMemberCombatAndMove(FIFOrderGroup& Group, float Now, float DecisionDt)
{
	if (Group.MarchState == EIFFormationMarchState::Blocked)
	{
		return;
	}

	UWorld* const World = GetWorld();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const bool bAnchorStillTraveling = (Group.OrderType == EIFFormationOrderType::Move) && !Group.bUseResolvedWorldSlots;
	bool bAllMembersSettled = !bAnchorStillTraveling;

	for (FIFOrderGroupMember& Member : Group.Members)
	{
		AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
		AIFSoldierAIController* const AI = IsValid(Soldier) ? Soldier->GetSoldierController() : nullptr;
		if (!IsValid(Soldier) || Soldier->IsDead() || !IsValid(AI))
		{
			continue;
		}

		const FVector SoldierLoc = Soldier->GetActorLocation();
		FVector SlotPos = ComputeSlotWorldPosition(Group, Member.SlotIndex);
		if (!Group.bUseResolvedWorldSlots && IsValid(NavSys))
		{
			FNavLocation ProjectedSlot;
			if (ProjectPointToNavFloor(*NavSys, SlotPos, ProjectedSlot, FVector(120.f, 120.f, 220.f), FVector(75.f, 75.f, 80.f)))
			{
				SlotPos = ProjectedSlot.Location;
			}
			else
			{
				// Never issue an off-NavMesh moving slot; fall back to the verified anchor location.
				SlotPos = Group.AnchorLocation;
			}
		}
		const float SlotFacingYaw = ComputeSlotWorldFacingYaw(Group, Member.SlotIndex);

		// Gentle catch-up pacing: slow slightly if ahead of slot, nudge up slightly if trailing, never sprint wildly.
		const float DistToSlot = FVector::Dist2D(SoldierLoc, SlotPos);
		float CatchUpScale = 1.f;
		if (bAnchorStillTraveling)
		{
			if (DistToSlot > 120.f)
			{
				CatchUpScale = 1.08f;
			}
			else if (DistToSlot < 35.f)
			{
				CatchUpScale = FMath::Max(0.85f, Group.CurrentCohesionScale);
			}
		}
		const FIFFormationTraitEntry GroupTraits = GetTraitsForFormation(Group.FormationType);
		Soldier->SetDesiredMoveSpeed(BaseMarchSpeedCmPerSec * GroupTraits.SpeedMultiplier * Member.StrideSpeedScale * CatchUpScale);

		// Structure siege: march to assigned face slot, then attack the structure.
		if (Group.OrderType == EIFFormationOrderType::AttackStructure)
		{
			AIFStructure* const TargetStruct = Cast<AIFStructure>(Group.OrderTargetActor.Get());
			if (IsValid(TargetStruct) && IsValidCombatTarget(Soldier, TargetStruct))
			{
				if (Soldier->IsTargetInMeleeReach(TargetStruct, false) && DistToSlot <= 140.f)
				{
					Member.CombatTarget = TargetStruct;
					Member.UnitState = EIFSoldierUnitState::Attacking;
					AI->CommandStopMovement();
					Member.bHasIssuedMoveGoal = false;
					bAllMembersSettled = false;
					continue;
				}

				Member.CombatTarget = TargetStruct;
				Member.UnitState = EIFSoldierUnitState::ApproachingTarget;
				const bool bNeedsIssue = !Member.bHasIssuedMoveGoal
					|| Member.bMovingToActor
					|| FVector::DistSquared2D(Member.LastIssuedMoveGoal, SlotPos) > FMath::Square(35.f)
					|| AI->GetMoveStatus() == EPathFollowingStatus::Idle;
				if (bNeedsIssue)
				{
					AI->RestoreMovementFacing();
					AI->CommandMoveToLocation(SlotPos, 24.f, false);
					Member.LastIssuedMoveGoal = SlotPos;
					Member.bHasIssuedMoveGoal = true;
					Member.bMovingToActor = false;
				}
				bAllMembersSettled = false;
				continue;
			}
		}

		// Formation-first melee target acquisition:
		// - Active Move march: never scatter en route; only engage once settled at destination within Hold leash.
		// - Hold: strict 150 cm leash around SlotPos so holding formations never break rank.
		// - AttackGroup / AttackTarget: march in formation until front-rank contact (~200 cm);
		//   front rank engages up to 200 cm (260 cm leash); back ranks hold formation and defend flanks/rear (<= 160 cm)
		//   or step forward automatically via PromoteBackRankIntoDeadSlots when front-rank soldiers fall.
		const int32 MemberRank = Group.LocalSlots.IsValidIndex(Member.SlotIndex)
			? Group.LocalSlots[Member.SlotIndex].RankIndex
			: 0;
		const bool bIsAttackOrder = (Group.OrderType == EIFFormationOrderType::AttackGroup
			|| Group.OrderType == EIFFormationOrderType::AttackTarget);
		const bool bCanAcquireTarget = (Group.OrderType != EIFFormationOrderType::Move)
			|| (!bAnchorStillTraveling && DistToSlot <= 110.f);

		float EngageRadius = HoldLeashRadiusCm;
		float MaxSlotLeash = HoldLeashRadiusCm;
		if (bIsAttackOrder)
		{
			if (MemberRank == 0)
			{
				EngageRadius = FrontRankContactRadiusCm;
				MaxSlotLeash = (Group.MarchState == EIFFormationMarchState::Engaged)
					? EngagedFrontRankLeashCm
					: FrontRankContactRadiusCm;
			}
			else
			{
				EngageRadius = FlankDefenseRadiusCm;
				MaxSlotLeash = FlankDefenseRadiusCm;
			}
		}

		AActor* LocalTarget = bCanAcquireTarget
			? AcquireBestTargetForMember(Group, Member, SlotPos, EngageRadius, MaxSlotLeash, Now)
			: nullptr;

		if (IsValid(LocalTarget))
		{
			if (LocalTarget != Member.CombatTarget.Get())
			{
				if (AActor* const Prev = Member.CombatTarget.Get())
				{
					if (uint8* const PrevCount = ActiveAttackerCounts.Find(TObjectKey<AActor>(Prev)); PrevCount && *PrevCount > 0)
					{
						--(*PrevCount);
					}
				}
				uint8& NewCount = ActiveAttackerCounts.FindOrAdd(TObjectKey<AActor>(LocalTarget), 0);
				if (NewCount < 255) { ++NewCount; }

				Member.CombatTarget = LocalTarget;
				Member.TargetLockedUntilTime = Now + TargetStickinessSeconds;
			}

			if (Soldier->IsTargetInMeleeReach(LocalTarget, Member.UnitState == EIFSoldierUnitState::Attacking))
			{
				if (Member.UnitState != EIFSoldierUnitState::Attacking)
				{
					AI->CommandStopMovement();
					Member.bHasIssuedMoveGoal = false;
				}
				Member.UnitState = EIFSoldierUnitState::Attacking;
				bAllMembersSettled = false;
				continue;
			}

			Member.UnitState = EIFSoldierUnitState::ApproachingTarget;
			const bool bNeedsMove = !Member.bHasIssuedMoveGoal
				|| !Member.bMovingToActor
				|| AI->GetMoveStatus() == EPathFollowingStatus::Idle;
			if (bNeedsMove)
			{
				AI->RestoreMovementFacing();
				AI->CommandMoveToActor(LocalTarget, Soldier->GetEffectiveAttackRange(LocalTarget), false);
				Member.LastIssuedMoveGoal = LocalTarget->GetActorLocation();
				Member.bHasIssuedMoveGoal = true;
				Member.bMovingToActor = true;
			}
			bAllMembersSettled = false;
			continue;
		}

		// No active melee target: march smoothly to live formation slot, then stop cleanly and turn to slot facing.
		Member.CombatTarget.Reset();

		// If a friendly Hero is currently standing in or passing through this soldier's slot, let Hero parting
		// push them aside cleanly and resume returning to the slot as soon as the Hero moves clear.
		bool bSlotOccupiedByFriendlyHero = false;
		if (!bAnchorStillTraveling)
		{
			const uint8 OwnTeamId = Group.TeamId.GetId();
			const float HeroClearSq = FMath::Square(HeroPartingLaneRadiusCm);
			for (const FUnitSnapshot& Snap : CachedUnits)
			{
				if (Snap.bIsHero
					&& Snap.TeamId == OwnTeamId
					&& FMath::Abs(Snap.Location.Z - SoldierLoc.Z) <= MaxVerticalSeparationDistCm
					&& FVector::DistSquared2D(Snap.Location, SlotPos) < HeroClearSq)
				{
					bSlotOccupiedByFriendlyHero = true;
					break;
				}
			}
		}

		const float ArrivalDist = bAnchorStillTraveling
			? 22.f
			: ((Member.UnitState == EIFSoldierUnitState::Settled) ? 20.f : 14.f);

		if (!bSlotOccupiedByFriendlyHero && (DistToSlot > ArrivalDist || bAnchorStillTraveling))
		{
			Member.UnitState = EIFSoldierUnitState::MovingToSlot;
			bAllMembersSettled = false;

			if (FVector::DistSquared2D(SoldierLoc, Member.LastProgressLocation) >= FMath::Square(MemberStallProgressDistCm))
			{
				Member.LastProgressLocation = SoldierLoc;
				Member.StallElapsedSeconds = 0.f;
			}
			else
			{
				Member.StallElapsedSeconds += DecisionDt;
			}

			const float ReissueDist = bAnchorStillTraveling ? 45.f : 20.f;
			const bool bStalled = (Member.StallElapsedSeconds >= MemberStallRepathSeconds);
			const bool bGoalShifted = !Member.bHasIssuedMoveGoal
				|| Member.bMovingToActor
				|| FVector::DistSquared2D(Member.LastIssuedMoveGoal, SlotPos) > FMath::Square(ReissueDist);

			if (bGoalShifted || bStalled || AI->GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				AI->RestoreMovementFacing();
				AI->CommandMoveToLocation(SlotPos, bAnchorStillTraveling ? 16.f : 8.f, bAnchorStillTraveling);
				Member.LastIssuedMoveGoal = SlotPos;
				Member.bHasIssuedMoveGoal = true;
				Member.bMovingToActor = false;
				Member.StallElapsedSeconds = 0.f;
			}
		}
		else
		{
			if (Member.UnitState != EIFSoldierUnitState::Settled)
			{
				AI->CommandStopMovement();
				Member.bHasIssuedMoveGoal = false;
				Member.StallElapsedSeconds = 0.f;
				Member.UnitState = EIFSoldierUnitState::Settled;
			}
			if (!bSlotOccupiedByFriendlyHero)
			{
				AI->SetDesiredFacingYaw(SlotFacingYaw);
			}
		}
	}

	if (Group.OrderType == EIFFormationOrderType::Move && bAllMembersSettled)
	{
		Group.OrderType = EIFFormationOrderType::Hold;
		Group.MarchState = EIFFormationMarchState::IdleHolding;
		Group.PathPoints.Reset();
		Group.CurrentPathIndex = 0;
		Group.CurrentWidthScale = 1.f;
		Group.bUseSingleFileColumn = false;
		Group.CurrentCohesionScale = 1.f;
	}
}

void UIFFormationSubsystem::TickActiveMeleeAttacks(float Now, float DeltaTime)
{
	for (FIFOrderGroup& Group : OrderGroups)
	{
		for (FIFOrderGroupMember& Member : Group.Members)
		{
			if (Member.UnitState != EIFSoldierUnitState::Attacking)
			{
				continue;
			}

			AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
			AActor* const Target = Member.CombatTarget.Get();
			if (!IsValid(Soldier) || Soldier->IsDead() || !IsValidCombatTarget(Soldier, Target))
			{
				Member.CombatTarget.Reset();
				Member.UnitState = EIFSoldierUnitState::Settled;
				continue;
			}

			FVector ToTarget = Target->GetActorLocation() - Soldier->GetActorLocation();
			if (const AIFStructure* const Struct = Cast<AIFStructure>(Target))
			{
				ToTarget = Struct->GetClosestSurfacePoint2D(Soldier->GetActorLocation()) - Soldier->GetActorLocation();
			}
			ToTarget.Z = 0.f;

			float YawError = 0.f;
			if (!ToTarget.IsNearlyZero())
			{
				const FRotator CurrentRot = Soldier->GetActorRotation();
				const FRotator DesiredRot(CurrentRot.Pitch, ToTarget.Rotation().Yaw, CurrentRot.Roll);
				const FRotator NewRot = FMath::RInterpTo(CurrentRot, DesiredRot, DeltaTime, MeleeFaceInterpSpeed);
				Soldier->SetActorRotation(NewRot);
				YawError = FMath::Abs(FRotator::NormalizeAxis(DesiredRot.Yaw - NewRot.Yaw));
			}

			UIFCombatComponent* const Combat = Soldier->GetCombatComponent();
			if (!IsValid(Combat) || !Combat->IsCombatReady() || !Combat->IsIdle())
			{
				continue;
			}

			if (Now < Member.NextAttackAllowedTime || YawError > MeleeOpeningMaxYawErrorDeg)
			{
				continue;
			}

			const UIFCombatDataAsset* const CombatData = Combat->GetLoadedCombatData();
			if (!IsValid(CombatData) || CombatData->ComboSteps.IsEmpty())
			{
				continue;
			}

			const int32 StepCount = CombatData->ComboSteps.Num();
			const int32 StepIndex = CombatData->bRandomizeAIComboOpener
				? FMath::RandRange(0, StepCount - 1)
				: (static_cast<int32>(Soldier->GetUniqueID() + static_cast<uint32>(Now * 3.f)) % StepCount);

			const UIFStaminaComponent* const Stamina = Soldier->GetStaminaComponent();
			if (IsValid(Stamina) && !Stamina->HasStamina(CombatData->ComboSteps[StepIndex].StaminaCost))
			{
				continue;
			}

			if (Combat->TryStartAttackStep(StepIndex))
			{
				Member.NextAttackAllowedTime = Now + FMath::Max(CombatData->AIComboBreatherSeconds, 0.25f);
			}
		}
	}
}

void UIFFormationSubsystem::RunFriendlySeparationAndHeroParting(float DeltaTime, bool bAnyUnitSep, bool bAnyHero, bool bAnyIdleUnit)
{
	if (CachedUnits.Num() < 2 || (!bAnyUnitSep && !bAnyHero))
	{
		return;
	}

	UWorld* const World = GetWorld();
	UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const uint8 BatchParity = static_cast<uint8>(GFrameCounter & 1ULL);
	const float SepDt = FMath::Min(DeltaTime * 2.f, 0.1f);

	// Track whether each Hero is actively brushing through friendly soldiers for tactile crowd drag.
	TArray<int32, TInlineAllocator<4>> HeroIndices;
	TArray<bool, TInlineAllocator<4>> HeroBrushingAllies;
	for (int32 i = 0; i < CachedUnits.Num(); ++i)
	{
		if (CachedUnits[i].bIsHero)
		{
			HeroIndices.Add(i);
			HeroBrushingAllies.Add(false);
		}
	}

	for (int32 SelfIdx = 0; SelfIdx < CachedUnits.Num(); ++SelfIdx)
	{
		const FUnitSnapshot& Self = CachedUnits[SelfIdx];
		if (Self.bIsHero)
		{
			continue;
		}

		const bool bRunUnitSep = Self.bReceivesUnitSeparation && (Self.SeparationParity == BatchParity);
		const bool bRunHeroCheck = Self.bReceivesHeroParting && bAnyHero;
		if (!bRunUnitSep && !bRunHeroCheck)
		{
			continue;
		}

		FVector UnitPushAccum = FVector::ZeroVector;
		float UnitMaxStep = 0.f;
		FVector HeroPushVelocity = FVector::ZeroVector;
		float HeroMaxStep = 0.f;

		// 1. Velocity-projected Hero lateral parting + stiff close-range depenetration.
		if (bRunHeroCheck)
		{
			for (int32 h = 0; h < HeroIndices.Num(); ++h)
			{
				const FUnitSnapshot& Hero = CachedUnits[HeroIndices[h]];
				if (Hero.TeamId != Self.TeamId)
				{
					continue;
				}
				if (FMath::Abs(Self.Location.Z - Hero.Location.Z) > MaxVerticalSeparationDistCm)
				{
					continue;
				}

				const FVector FromHero2D(Self.Location.X - Hero.Location.X, Self.Location.Y - Hero.Location.Y, 0.f);
				const float DistToHero = FromHero2D.Size2D();
				const float NoClipDist = Hero.CapsuleRadius + Self.CapsuleRadius + HeroNoClipPaddingCm;
				const float DragTriggerDist = NoClipDist + HeroCrowdDragExtraMarginCm;

				if (Hero.bHeroMoving && DistToHero <= DragTriggerDist)
				{
					HeroBrushingAllies[h] = true;
				}

				// Stiff close-range depenetration prevents mesh clipping when brushing directly against the Hero.
				if (DistToHero < NoClipDist)
				{
					FVector RadialDir;
					if (DistToHero > 1.f)
					{
						RadialDir = FromHero2D / DistToHero;
					}
					else
					{
						const float Angle = static_cast<float>((SelfIdx * 11 + 3) % 16) * (2.f * PI / 16.f);
						RadialDir = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
					}
					const float Deficit = NoClipDist - DistToHero;
					const float Weight = FMath::Clamp(Deficit / NoClipDist, 0.15f, 1.f);
					HeroPushVelocity += RadialDir * (HeroDepenetrationSpeedCmPerSec * Weight);
					HeroMaxStep = FMath::Max(HeroMaxStep, Deficit * 0.65f);
				}

				// Velocity-projected lateral lane parting (~0.30s ahead) so soldiers step aside before overlap.
				if (Hero.bHeroMoving && Hero.Velocity2D.SizeSquared2D() > 25.f)
				{
					const FVector HeroFwd = Hero.Velocity2D.GetSafeNormal2D();
					const FVector HeroRight = ForwardToRight2D(HeroFwd);
					const float LaneLength = Hero.Velocity2D.Size2D() * HeroLookaheadSeconds;

					const float Along = FVector::DotProduct(FromHero2D, HeroFwd);
					const float Lateral = FVector::DotProduct(FromHero2D, HeroRight);
					const float AbsLateral = FMath::Abs(Lateral);

					if (Along >= -Hero.CapsuleRadius && Along <= (LaneLength + Self.CapsuleRadius) && AbsLateral < HeroPartingLaneRadiusCm)
					{
						const float SideSign = (AbsLateral > 4.f)
							? FMath::Sign(Lateral)
							: ((Self.Character->GetUniqueID() & 1U) ? 1.f : -1.f);
						const float LateralDeficit = HeroPartingLaneRadiusCm - AbsLateral;
						const float LaneWeight = FMath::Clamp(LateralDeficit / HeroPartingLaneRadiusCm, 0.2f, 1.f);
						HeroPushVelocity += HeroRight * (SideSign * HeroLateralPartingSpeedCmPerSec * LaneWeight);
						HeroMaxStep = FMath::Max(HeroMaxStep, LateralDeficit * 0.50f);
					}
				}
			}
		}

		// 2. Friendly-to-friendly soft separation during movement/combat.
		if (bRunUnitSep)
		{
			const FIntPoint BaseCell = ToCellCoord(Self.Location);
			for (int32 DX = -1; DX <= 1; ++DX)
			{
				for (int32 DY = -1; DY <= 1; ++DY)
				{
					const int32* const HeadPtr = SpatialCellHead.Find(FIntPoint(BaseCell.X + DX, BaseCell.Y + DY));
					if (!HeadPtr)
					{
						continue;
					}

					for (int32 OtherIdx = *HeadPtr; OtherIdx != INDEX_NONE; OtherIdx = NextUnitInCell[OtherIdx])
					{
						if (OtherIdx == SelfIdx)
						{
							continue;
						}

						const FUnitSnapshot& Other = CachedUnits[OtherIdx];
						if (Other.bIsHero || Other.TeamId != Self.TeamId)
						{
							continue;
						}
						if (FMath::Abs(Self.Location.Z - Other.Location.Z) > MaxVerticalSeparationDistCm)
						{
							continue;
						}

						const FVector Delta2D(Self.Location.X - Other.Location.X, Self.Location.Y - Other.Location.Y, 0.f);
						const float DistSq = Delta2D.SizeSquared2D();
						if (DistSq >= FMath::Square(FriendlySeparationDistCm))
						{
							continue;
						}

						const float Dist = FMath::Sqrt(DistSq);
						FVector Dir2D;
						if (Dist > 1.f)
						{
							Dir2D = Delta2D / Dist;
						}
						else
						{
							const float Angle = static_cast<float>((SelfIdx * 7 + OtherIdx * 13) % 16) * (2.f * PI / 16.f);
							Dir2D = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
						}

						const float OverlapDeficit = FriendlySeparationDistCm - Dist;
						UnitPushAccum += Dir2D * (OverlapDeficit / FriendlySeparationDistCm);
						UnitMaxStep = FMath::Max(UnitMaxStep, OverlapDeficit * 0.45f);
					}
				}
			}
		}

		FVector MoveDelta = FVector::ZeroVector;
		if (!HeroPushVelocity.IsNearlyZero() && HeroMaxStep > 0.25f)
		{
			const float Step = FMath::Min(HeroPushVelocity.Size2D() * DeltaTime, HeroMaxStep);
			MoveDelta += HeroPushVelocity.GetSafeNormal2D() * Step;
		}
		if (!UnitPushAccum.IsNearlyZero() && UnitMaxStep > 0.25f)
		{
			const float Step = FMath::Min(UnitPushAccum.Size2D() * MaxUnitSeparationSpeedCmPerSec * SepDt, UnitMaxStep);
			MoveDelta += UnitPushAccum.GetSafeNormal2D() * Step;
		}

		MoveDelta.Z = 0.f;
		if (MoveDelta.IsNearlyZero())
		{
			continue;
		}

		UCharacterMovementComponent* const MoveComp = Self.Character->GetCharacterMovement();
		if (!IsValid(MoveComp) || MoveComp->IsFalling() || MoveComp->MovementMode == MOVE_None)
		{
			continue;
		}

		if (IsValid(NavSys))
		{
			const UCapsuleComponent* const Capsule = Self.Character->GetCapsuleComponent();
			const float CapsuleHalfHeight = IsValid(Capsule) ? Capsule->GetScaledCapsuleHalfHeight() : 88.f;
			const FVector QueryLoc = (MoveComp->MovementMode == MOVE_NavWalking)
				? FVector(Self.Location.X + MoveDelta.X, Self.Location.Y + MoveDelta.Y, Self.Location.Z - CapsuleHalfHeight)
				: (Self.Location + MoveDelta);

			FNavLocation NavDest;
			if (!NavSys->ProjectPointToNavigation(QueryLoc, NavDest, FVector(28.f, 28.f, 120.f)))
			{
				continue;
			}

			if (MoveComp->MovementMode == MOVE_NavWalking)
			{
				const float MaxVert = FMath::Min(MoveDelta.Size2D() * 1.5f, FMath::Max(MoveComp->MaxStepHeight, 20.f));
				MoveDelta.Z = FMath::Clamp((NavDest.Location.Z + CapsuleHalfHeight) - Self.Location.Z, -MaxVert, MaxVert);
			}
		}

		FHitResult MoveHit;
		MoveComp->SafeMoveUpdatedComponent(MoveDelta, Self.Character->GetActorRotation(), true, MoveHit);
		if (MoveHit.IsValidBlockingHit())
		{
			static_cast<UMovementComponent*>(MoveComp)->SlideAlongSurface(MoveDelta, 1.f - MoveHit.Time, MoveHit.Normal, MoveHit, false);
		}
	}

	// Update smooth Hero crowd drag multiplier (0.87x while brushing through allies, 1.0x when clear).
	for (int32 h = 0; h < HeroIndices.Num(); ++h)
	{
		if (AIFPlayerCharacter* const HeroChar = Cast<AIFPlayerCharacter>(CachedUnits[HeroIndices[h]].Character))
		{
			HeroChar->UpdateCrowdDrag(HeroBrushingAllies[h], DeltaTime);
		}
	}
}

void UIFFormationSubsystem::DrawFormationDebug() const
{
#if ENABLE_DRAW_DEBUG
	UWorld* const World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	const int32 DebugLevel = CVarIFDebugFormations.GetValueOnGameThread();
	for (const FIFOrderGroup& Group : OrderGroups)
	{
		const FColor TeamColor = (Group.TeamId.GetId() == IFTeamIds::Dawn) ? FColor::Cyan : FColor::Orange;
		const FVector AnchorDraw = Group.AnchorLocation + FVector(0.f, 0.f, 25.f);
		const FVector Fwd = YawToForward2D(Group.AnchorFacingYaw);

		DrawDebugSphere(World, AnchorDraw, 26.f, 10, TeamColor, false, 0.f, 0, 2.f);
		DrawDebugDirectionalArrow(World, AnchorDraw, AnchorDraw + Fwd * 150.f, 30.f, TeamColor, false, 0.f, 0, 3.f);

		const FString Label = FString::Printf(
			TEXT("Group #%d [%s | %s | %d | Coh=%.2f W=%.2f]"),
			Group.GroupId,
			FormationTypeToString(Group.FormationType),
			MarchStateToString(Group.MarchState),
			Group.CountAliveMembers(),
			Group.CurrentCohesionScale,
			Group.CurrentWidthScale);
		DrawDebugString(World, AnchorDraw + FVector(0.f, 0.f, 70.f), Label, nullptr,
			(Group.MarchState == EIFFormationMarchState::Blocked) ? FColor::Red : TeamColor, 0.f, true);

		for (int32 i = 0; i + 1 < Group.PathPoints.Num(); ++i)
		{
			DrawDebugLine(
				World,
				Group.PathPoints[i] + FVector(0.f, 0.f, 15.f),
				Group.PathPoints[i + 1] + FVector(0.f, 0.f, 15.f),
				FColor::Yellow,
				false,
				0.f,
				0,
				2.5f);
		}

		if (DebugLevel < 2)
		{
			continue;
		}

		for (int32 SlotIdx = 0; SlotIdx < Group.LocalSlots.Num(); ++SlotIdx)
		{
			const FVector SlotPos = ComputeSlotWorldPosition(Group, SlotIdx) + FVector(0.f, 0.f, 10.f);
			const FColor SlotColor = (Group.LocalSlots[SlotIdx].RankIndex == 0) ? FColor::Green : FColor::Blue;
			DrawDebugCircle(World, SlotPos, 24.f, 12, SlotColor, false, 0.f, 0, 1.5f, FVector::ForwardVector, FVector::RightVector, false);
		}

		for (const FIFOrderGroupMember& Member : Group.Members)
		{
			const AIFSoldierCharacter* const Soldier = Member.Soldier.Get();
			if (!IsValid(Soldier) || Soldier->IsDead())
			{
				continue;
			}
			const FVector SoldierPos = Soldier->GetActorLocation();
			const FVector SlotPos = ComputeSlotWorldPosition(Group, Member.SlotIndex);
			DrawDebugLine(World, SoldierPos, SlotPos + FVector(0.f, 0.f, 10.f), FColor(160, 160, 160), false, 0.f, 0, 1.f);

			if (const AActor* const Target = Member.CombatTarget.Get(); IsValid(Target))
			{
				DrawDebugLine(World, SoldierPos + FVector(0.f, 0.f, 30.f), Target->GetActorLocation() + FVector(0.f, 0.f, 30.f), FColor::Red, false, 0.f, 0, 1.8f);
			}
		}
	}
#endif
}
