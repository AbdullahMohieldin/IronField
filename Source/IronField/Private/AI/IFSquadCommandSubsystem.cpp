#include "AI/IFSquadCommandSubsystem.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFNavAreas.h"
#include "AI/IFSiegeEngineAIController.h"
#include "AI/IFUnitAIController.h"
#include "AI/IFWorkerAIController.h"
#include "Algo/Sort.h"
#include "Castle/IFStructure.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "CollisionShape.h"
#include "Combat/IFTeamTypes.h"
#include "Components/CapsuleComponent.h"
#include "Core/IFLog.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Siege/IFSiegeEngine.h"
#include "VisualLogger/VisualLogger.h"

namespace
{
	// Allow adjacent units to arrive at the near edges of their acceptance radii without touching.
	constexpr float SlotClearance = 26.f;
	constexpr float SlotProjectionExtent = 36.f;
	constexpr double GroundLevelMaxZ = 200.0;
	constexpr double GroundSlotMaxProjectionZ = 150.0;
	constexpr float SiegeStandoffClearanceCm = 40.f;
	constexpr float SiegeFallbackRadiusCm = 150.f;
	constexpr float SiegeAgentHeightCm = 450.f;
	constexpr float ClusterSpreadRadius = 450.f;
	constexpr float ClusterTargetLoadPenalty = 180.f;

	IIFOrderableAgent* ResolveOrderableAgent(AActor* Actor)
	{
		if (!IsValid(Actor))
		{
			return nullptr;
		}
		if (APawn* const Pawn = Cast<APawn>(Actor))
		{
			if (IIFOrderableAgent* const ControllerAgent = Cast<IIFOrderableAgent>(Pawn->GetController()))
			{
				return ControllerAgent;
			}
		}
		return Cast<IIFOrderableAgent>(Actor);
	}

	bool IsRecipientAlive(const AActor* Actor)
	{
		if (const AIFBaseCharacter* const Character = Cast<AIFBaseCharacter>(Actor))
		{
			return Character->IsAlive();
		}
		if (const AIFSiegeEngine* const Siege = Cast<AIFSiegeEngine>(Actor))
		{
			return Siege->IsAlive();
		}
		return true;
	}

	FString EnumValueToString(const UEnum* Enum, int64 Value)
	{
		return Enum ? Enum->GetNameStringByValue(Value) : FString::Printf(TEXT("%lld"), Value);
	}

	struct FLayoutSlot
	{
		const FIFFormationMember* Member = nullptr;
		FIFFormationSlot Pose;
	};

	using FLayoutSlots = TArray<FLayoutSlot, TInlineAllocator<64>>;
	using FMemberBand = TArray<const FIFFormationMember*, TInlineAllocator<32>>;

	int32 GetRoleBand(EIFUnitRole Role)
	{
		return (Role == EIFUnitRole::Siege || Role == EIFUnitRole::BatteringRam || Role == EIFUnitRole::SiegeTower) ? 2 : (Role == EIFUnitRole::Ranged ? 1 : 0);
	}

	FVector GetRight(const FVector& Forward)
	{
		return FVector(-Forward.Y, Forward.X, 0.0);
	}

	FVector GetFacing(const FIFFormationPlacementRequest& Request)
	{
		if (Request.bOverrideFacingYaw)
		{
			return FRotator(0.0, Request.OverrideFacingYaw, 0.0).Vector();
		}
		const FVector Drag = (Request.DragEndPoint - Request.AnchorPoint).GetSafeNormal2D();
		if (Request.bIsDrag && !Drag.IsNearlyZero())
		{
			return Request.FormationType == EIFTacticalFormationType::Circle ? Drag : -GetRight(Drag);
		}
		const FVector FromSquad = Request.AnchorPoint - Request.SquadCentroid;
		if (FromSquad.SizeSquared2D() >= FMath::Square(60.0))
		{
			return FromSquad.GetSafeNormal2D();
		}
		const FVector Fallback = Request.FallbackForward.GetSafeNormal2D();
		return Fallback.IsNearlyZero() ? FVector::ForwardVector : Fallback;
	}

	void SortAlong(TArrayView<const FIFFormationMember*> Members, const FVector& Axis)
	{
		Algo::Sort(Members, [&Axis](const FIFFormationMember* A, const FIFFormationMember* B)
		{
			const double AlongA = FVector::DotProduct(A->Feet, Axis);
			const double AlongB = FVector::DotProduct(B->Feet, Axis);
			return AlongA == AlongB ? A->Id < B->Id : AlongA < AlongB;
		});
	}

	void AppendRanks(
		FMemberBand& Band, int32 Columns, float LateralSpacing, float RankSpacing, float WingGap,
		const FVector& Anchor, const FVector& Forward, bool bApproachFromFront,
		float& RankOffset, float& PreviousRankRadius, FLayoutSlots& OutSlots, bool bSortBand = true)
	{
		const FVector Right = GetRight(Forward);
		if (bSortBand)
		{
			SortAlong(Band, bApproachFromFront ? Forward : -Forward);
		}
		for (int32 First = 0; First < Band.Num(); First += Columns)
		{
			const TArrayView<const FIFFormationMember*> Row(Band.GetData() + First, FMath::Min(Columns, Band.Num() - First));
			SortAlong(Row, Right);
			float RowRadius = 0.f;
			float RowWidth = 0.f;
			for (int32 Index = 0; Index < Row.Num(); ++Index)
			{
				RowRadius = FMath::Max(RowRadius, Row[Index]->Radius);
				if (Index > 0)
				{
					RowWidth += FMath::Max(LateralSpacing, Row[Index - 1]->Radius + Row[Index]->Radius + SlotClearance);
				}
			}
			if (PreviousRankRadius > 0.f)
			{
				RankOffset -= FMath::Max(RankSpacing, PreviousRankRadius + RowRadius + SlotClearance);
			}
			PreviousRankRadius = RowRadius;

			float SideOffset = -0.5f * RowWidth;
			for (int32 Index = 0; Index < Row.Num(); ++Index)
			{
				if (Index > 0)
				{
					SideOffset += FMath::Max(LateralSpacing, Row[Index - 1]->Radius + Row[Index]->Radius + SlotClearance);
				}
				const float WingOffset = (Index < Row.Num() / 2 ? -1.f : 1.f) * WingGap;
				const FVector Point = Anchor + Forward * RankOffset + Right * (SideOffset + (Row.Num() > 1 ? WingOffset : 0.f));
				OutSlots.Add({Row[Index], {Point, static_cast<float>(Forward.Rotation().Yaw)}});
			}
		}
	}

	void BuildRing(
		FMemberBand (&Bands)[3], int32 Count, float Spacing, const FIFFormationPlacementRequest& Request,
		const FVector& Forward, FLayoutSlots& OutSlots)
	{
		const double DragRadius = Request.bIsDrag ? FVector::Dist2D(Request.AnchorPoint, Request.DragEndPoint) : Spacing;
		const double Radius = FMath::Max(Spacing / (2.0 * FMath::Sin(PI / Count)), DragRadius);
		const FVector Right = GetRight(Forward);
		const int32 BandCount = static_cast<int32>(!Bands[0].IsEmpty()) + static_cast<int32>(!Bands[1].IsEmpty())
			+ static_cast<int32>(!Bands[2].IsEmpty());
		const bool bMixed = BandCount > 1;
		TArray<double, TInlineAllocator<64>> Angles;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Angles.Add(-PI + (2.0 * PI * Index) / Count);
		}
		if (bMixed)
		{
			// Front to rear; symmetric pairs must have a stable order at the seam.
			Angles.Sort([](double A, double B) { return FMath::Abs(A) == FMath::Abs(B) ? A < B : FMath::Abs(A) < FMath::Abs(B); });
		}

		int32 FirstAngle = 0;
		for (FMemberBand& Band : Bands)
		{
			if (bMixed)
			{
				Algo::Sort(MakeArrayView(Angles.GetData() + FirstAngle, Band.Num()), [](double A, double B)
				{
					return FMath::Sin(A) < FMath::Sin(B);
				});
				SortAlong(Band, Right);
			}
			else
			{
				Algo::Sort(Band, [&](const FIFFormationMember* A, const FIFFormationMember* B)
				{
					const FVector FromCenterA = A->Feet - Request.SquadCentroid;
					const FVector FromCenterB = B->Feet - Request.SquadCentroid;
					const double AngleA = FMath::Atan2(FromCenterA | Right, FromCenterA | Forward);
					const double AngleB = FMath::Atan2(FromCenterB | Right, FromCenterB | Forward);
					return AngleA == AngleB ? A->Id < B->Id : AngleA < AngleB;
				});
			}
			for (int32 Index = 0; Index < Band.Num(); ++Index)
			{
				const double Angle = Angles[FirstAngle + Index];
				const FVector Radial = Forward * FMath::Cos(Angle) + Right * FMath::Sin(Angle);
				OutSlots.Add({Band[Index], {Request.AnchorPoint + Radial * Radius,
					static_cast<float>((bMixed ? Forward : Radial).Rotation().Yaw)}});
			}
			FirstAngle += Band.Num();
		}
	}

	float BuildLayout(
		const FIFFormationPlacementRequest& Request, TConstArrayView<FIFFormationMember> Members,
		const FVector& Forward, FVector& OutAnchor,
		FLayoutSlots& OutSlots)
	{
		float LargestRadius = 0.f;
		FMemberBand Bands[3];
		for (const FIFFormationMember& Member : Members)
		{
			LargestRadius = FMath::Max(LargestRadius, Member.Radius);
			Bands[GetRoleBand(Member.Role)].Add(&Member);
		}
		const int32 Count = Members.Num();
		const float MinimumSpacing = 2.f * LargestRadius + SlotClearance;
		const float Spacing = FMath::Max(Request.LateralSpacing, MinimumSpacing);
		const bool bCircle = Request.FormationType == EIFTacticalFormationType::Circle;
		OutAnchor = Request.bIsDrag && !bCircle ? (Request.AnchorPoint + Request.DragEndPoint) * 0.5 : Request.AnchorPoint;
		OutSlots.Reset(Count);
		if (Count == 1)
		{
			OutSlots.Add({&Members[0], {OutAnchor, static_cast<float>(Forward.Rotation().Yaw)}});
			return MinimumSpacing;
		}

		const bool bApproachFromFront = ((OutAnchor - Request.SquadCentroid) | Forward) < 0.0;
		if (bCircle)
		{
			BuildRing(Bands, Count, Spacing, Request, Forward, OutSlots);
			return MinimumSpacing;
		}

		const bool bSquare = Request.FormationType == EIFTacticalFormationType::Square;
		int32 Columns = bSquare ? FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count)))
			: FMath::Clamp(FMath::RoundToInt(FMath::Sqrt(2.5f * Count)), FMath::Min(Count, 3), FMath::Min(Count, 12));
		float LateralSpacing = Request.LateralSpacing;
		if (Request.bIsDrag)
		{
			const float Width = FVector::Dist2D(Request.AnchorPoint, Request.DragEndPoint);
			if (!bSquare)
			{
				Columns = FMath::Clamp(FMath::RoundToInt(Width / Spacing) + 1, 1, Count);
			}
			if (Columns > 1)
			{
				LateralSpacing = FMath::Clamp(Width / (Columns - 1), LateralSpacing, FMath::Max(LateralSpacing, 155.f));
			}
		}

		float RankOffset = 0.f;
		float PreviousRankRadius = 0.f;
		if (bSquare)
		{
			FMemberBand Merged;
			Merged.Reserve(Count);
			for (FMemberBand& Band : Bands)
			{
				SortAlong(Band, bApproachFromFront ? Forward : -Forward);
				Merged.Append(Band);
			}
			AppendRanks(Merged, Columns, LateralSpacing, FMath::Max(Request.RankSpacing, LateralSpacing),
				0.f, OutAnchor, Forward, bApproachFromFront, RankOffset, PreviousRankRadius, OutSlots, false);
		}
		else
		{
			for (FMemberBand& Band : Bands)
			{
				AppendRanks(Band, Columns, LateralSpacing, Request.RankSpacing,
					0.f, OutAnchor, Forward, bApproachFromFront, RankOffset, PreviousRankRadius, OutSlots);
			}
		}
		if (!Request.bIsDrag)
		{
			for (FLayoutSlot& Slot : OutSlots)
			{
				Slot.Pose.Location -= Forward * (0.5 * RankOffset);
			}
		}
		return MinimumSpacing;
	}

	struct FSlotPlacement
	{
		const UWorld& World;
		const ANavigationData& Navigation;
		const FVector Anchor;
		const float CellSize;
		const ECollisionChannel PawnChannel;
		const bool bClampGroundProjectionZ;
		FIFFormationPlan& Plan;
		FCollisionQueryParams QueryParams;
		TMultiMap<FIntPoint, int32, TInlineSetAllocator<64>> Occupied;

		FSlotPlacement(const UWorld& InWorld, const ANavigationData& InNavigation, const FVector& InAnchor,
			float InCellSize, TConstArrayView<FIFFormationMember> Members, FIFFormationPlan& InPlan,
			bool bInClampGroundProjectionZ)
			: World(InWorld), Navigation(InNavigation), Anchor(InAnchor), CellSize(InCellSize),
			PawnChannel(Members[0].Unit->GetCapsuleComponent()->GetCollisionObjectType()),
			bClampGroundProjectionZ(bInClampGroundProjectionZ), Plan(InPlan),
			QueryParams(SCENE_QUERY_STAT(IFFormationSlot), false)
		{
			for (const FIFFormationMember& Member : Members)
			{
				if (const AIFUnitCharacter* Unit = Member.Unit.Get())
				{
					QueryParams.AddIgnoredActor(Unit);
				}
			}
		}

		FVector GetProjectionExtent(const FVector& Point) const
		{
			// Allow a rank to climb a ramp, while the nav ray rejects slots across barriers.
			const double MaxZ = bClampGroundProjectionZ ? GroundSlotMaxProjectionZ : 190.0;
			return FVector(SlotProjectionExtent, SlotProjectionExtent, FMath::Clamp(FVector::Dist2D(Point, Anchor) * 0.75, 60.0, MaxZ));
		}

		bool TryReserve(const FLayoutSlot& Slot, const FVector& Projected)
		{
			if (FMath::Abs(Projected.Z - Anchor.Z) > 55.0)
			{
				// A 2D nav ray can miss a change of level at the same XY. Check the end polygon on elevated slots.
				FVector Hit;
				FNavigationRaycastAdditionalResults Details;
				if (Navigation.Raycast(Anchor, Projected, Hit, &Details, Navigation.GetDefaultQueryFilter()) || !Details.bIsRayEndInCorridor)
				{
					return false;
				}
			}
			const FIntPoint Cell(FMath::FloorToInt(Projected.X / CellSize), FMath::FloorToInt(Projected.Y / CellSize));
			const FIFFormationMember& Member = *Slot.Member;
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 X = -1; X <= 1; ++X)
				{
					for (auto Entry = Occupied.CreateConstKeyIterator(Cell + FIntPoint(X, Y)); Entry; ++Entry)
					{
						const int32 Index = Entry.Value();
						const FIFFormationMember& Other = Plan.Members[Index];
						const FVector& OtherPoint = Plan.Slots[Index].Location;
						if (FMath::Abs(Projected.Z - OtherPoint.Z) < 2.f * FMath::Max(Member.HalfHeight, Other.HalfHeight)
							&& FVector::DistSquared2D(Projected, OtherPoint) < FMath::Square(Member.Radius + Other.Radius + SlotClearance - 0.5f))
						{
							return false;
						}
					}
				}
			}

			const FCollisionShape Capsule = FCollisionShape::MakeCapsule(Member.Radius, Member.HalfHeight);
			const FVector Center = Projected + FVector(0.0, 0.0, Member.HalfHeight + 5.f);
			if (World.OverlapBlockingTestByChannel(Center, FQuat::Identity, PawnChannel, Capsule, QueryParams))
			{
				// A ramp may touch the lower hemisphere before the capsule reaches its navmesh height.
				FHitResult Floor;
				if (!World.SweepSingleByChannel(Floor, Center + FVector(0.0, 0.0, Member.Radius), Center,
					FQuat::Identity, PawnChannel, Capsule, QueryParams)
					|| !Floor.IsValidBlockingHit() || Floor.ImpactNormal.Z < 0.7 || Cast<APawn>(Floor.GetActor()))
				{
					return false;
				}
			}

			Occupied.Add(Cell, Plan.Slots.Num());
			Plan.Slots.Add({Projected, Slot.Pose.FacingYaw});
			Plan.Members.Add(Member);
			return true;
		}

		bool TryNearbySlot(const FLayoutSlot& Slot, const FVector& Candidate)
		{
			FNavLocation Projected;
			if (!Navigation.ProjectPoint(Candidate, Projected, GetProjectionExtent(Candidate)))
			{
				return false;
			}
			FVector Hit;
			return !Navigation.Raycast(Anchor, Projected.Location, Hit, Navigation.GetDefaultQueryFilter())
				&& TryReserve(Slot, Projected.Location);
		}
	};
}

bool UIFSquadCommandSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && IsValid(World) && World->IsGameWorld();
}

FIFFormationModifiers FIFFormationModifiers::GetForFormation(EIFTacticalFormationType FormationType)
{
	FIFFormationModifiers Mod;
	switch (FormationType)
	{
	case EIFTacticalFormationType::Line:
		Mod.DamageDealtMultiplier = 1.15f;
		Mod.DamageTakenMultiplier = 1.15f;
		Mod.MoveSpeedMultiplier = 1.10f;
		Mod.DisplayName = NSLOCTEXT("IronFieldFormation", "LineName", "LINE");
		Mod.BuffSummaryText = NSLOCTEXT("IronFieldFormation", "LineBuff", "+15% DMG  +10% SPD");
		Mod.DebuffSummaryText = NSLOCTEXT("IronFieldFormation", "LineDebuff", "+15% DMG TAKEN");
		Mod.TooltipText = NSLOCTEXT("IronFieldFormation", "LineTooltip",
			"Line Formation — Offensive Skirmish\nBuffs: +15% Damage Dealt, +10% Move Speed\nDebuff: +15% Damage Taken");
		break;

	case EIFTacticalFormationType::Square:
		Mod.DamageDealtMultiplier = 1.00f;
		Mod.DamageTakenMultiplier = 0.85f;
		Mod.MoveSpeedMultiplier = 0.90f;
		Mod.DisplayName = NSLOCTEXT("IronFieldFormation", "SquareName", "SQUARE");
		Mod.BuffSummaryText = NSLOCTEXT("IronFieldFormation", "SquareBuff", "-15% DMG TAKEN");
		Mod.DebuffSummaryText = NSLOCTEXT("IronFieldFormation", "SquareDebuff", "-10% SPD");
		Mod.TooltipText = NSLOCTEXT("IronFieldFormation", "SquareTooltip",
			"Square Formation — Shield Wall\nBuff: -15% Damage Taken\nDebuff: -10% Move Speed");
		break;

	case EIFTacticalFormationType::Circle:
		Mod.DamageDealtMultiplier = 0.85f;
		Mod.DamageTakenMultiplier = 0.75f;
		Mod.MoveSpeedMultiplier = 0.80f;
		Mod.DisplayName = NSLOCTEXT("IronFieldFormation", "CircleName", "CIRCLE");
		Mod.BuffSummaryText = NSLOCTEXT("IronFieldFormation", "CircleBuff", "-25% DMG TAKEN");
		Mod.DebuffSummaryText = NSLOCTEXT("IronFieldFormation", "CircleDebuff", "-15% DMG  -20% SPD");
		Mod.TooltipText = NSLOCTEXT("IronFieldFormation", "CircleTooltip",
			"Circle Formation — Fortified Defense\nBuff: -25% Damage Taken\nDebuffs: -15% Damage Dealt, -20% Move Speed");
		break;

	default:
		break;
	}
	return Mod;
}

FIFOrderDispatchResult UIFSquadCommandSubsystem::DispatchOrder(
	FGenericTeamId TeamId,
	TConstArrayView<AActor*> Recipients,
	FIFTacticalOrder Order,
	const FIFFormationPlacementRequest* OptionalFormationReq)
{
	if (NextOrderId == 0)
	{
		NextOrderId = 1;
	}
	Order.OrderId = NextOrderId++;
	Order.IssuingTeamId = TeamId.GetId();

	FIFOrderDispatchResult Result;
	Result.OrderId = Order.OrderId;
	Result.ResolvedCenter = Order.TargetLocation;

	struct FResolvedRecipient
	{
		AActor* Actor = nullptr;
		IIFOrderableAgent* Agent = nullptr;
	};

	TSet<AActor*, DefaultKeyFuncs<AActor*>, TInlineSetAllocator<64>> Seen;
	TArray<FResolvedRecipient, TInlineAllocator<64>> Infantry;
	TArray<FResolvedRecipient, TInlineAllocator<16>> SiegeEngines;
	TArray<FResolvedRecipient, TInlineAllocator<16>> Others;

	for (AActor* Actor : Recipients)
	{
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Seen.Contains(Actor))
		{
			++Result.RejectedCount;
			continue;
		}
		Seen.Add(Actor);

		if (IFTeamUtils::GetActorTeamId(Actor) != TeamId || !IsRecipientAlive(Actor))
		{
			++Result.RejectedCount;
			continue;
		}

		IIFOrderableAgent* const Agent = ResolveOrderableAgent(Actor);
		if (!Agent)
		{
			++Result.RejectedCount;
			continue;
		}

		if (Cast<AIFUnitCharacter>(Actor))
		{
			Infantry.Add({ Actor, Agent });
		}
		else if (Cast<AIFSiegeEngine>(Actor))
		{
			SiegeEngines.Add({ Actor, Agent });
		}
		else
		{
			Others.Add({ Actor, Agent });
		}
	}

	FVector ResolvedSum = FVector::ZeroVector;
	auto TryIssue = [&](IIFOrderableAgent* Agent, const FIFTacticalOrder& RecipientOrder)
	{
		if (Agent->CanAcceptOrder(RecipientOrder))
		{
			Agent->ReceiveOrder(RecipientOrder);
			++Result.AcceptedCount;
			ResolvedSum += RecipientOrder.TargetLocation;
		}
		else
		{
			++Result.RejectedCount;
		}
	};

	const bool bIsSpatialMoveOrder = (Order.Type == EIFOrderType::MoveTo
		|| Order.Type == EIFOrderType::AttackMove
		|| Order.Type == EIFOrderType::GuardAnchor);

	if (bIsSpatialMoveOrder && (Infantry.Num() > 1 || OptionalFormationReq != nullptr) && !Infantry.IsEmpty())
	{
		TArray<FIFFormationMember, TInlineAllocator<64>> Members;
		TMap<AActor*, IIFOrderableAgent*, TInlineSetAllocator<64>> AgentByActor;
		FVector Centroid = FVector::ZeroVector;

		for (const FResolvedRecipient& Entry : Infantry)
		{
			AIFUnitCharacter* const Unit = CastChecked<AIFUnitCharacter>(Entry.Actor);
			const UCapsuleComponent* const Capsule = Unit->GetCapsuleComponent();
			const FVector Feet = Unit->GetCharacterMovement()->GetActorFeetLocation();
			Members.Add({ Unit, Feet, Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight(),
				Unit->GetUnitRole(), Unit->GetUniqueID() });
			AgentByActor.Add(Unit, Entry.Agent);
			Centroid += Feet;
		}
		Centroid /= Members.Num();

		FIFFormationPlacementRequest Request;
		if (OptionalFormationReq)
		{
			Request = *OptionalFormationReq;
			if (Request.SquadCentroid.IsNearlyZero())
			{
				Request.SquadCentroid = Centroid;
			}
		}
		else
		{
			Request.AnchorPoint = Order.TargetLocation;
			Request.SquadCentroid = Centroid;
			Request.FormationType = Order.Formation;
			Request.bOverrideFacingYaw = true;
			Request.OverrideFacingYaw = Order.FacingYaw;
		}

		// Clamp vertical slot projection on ground-level destinations so ground orders do not snap onto wall tops.
		const bool bClampGroundZ = (Request.AnchorPoint.Z <= GroundLevelMaxZ);
		FIFFormationPlan Plan;
		if (BuildFormationPlan(Request, Members, Plan, bClampGroundZ))
		{
			for (int32 Index = 0; Index < Plan.Members.Num(); ++Index)
			{
				AActor* const UnitActor = Plan.Members[Index].Unit.Get();
				IIFOrderableAgent** const FoundAgent = AgentByActor.Find(UnitActor);
				if (!FoundAgent || !*FoundAgent)
				{
					++Result.RejectedCount;
					continue;
				}
				FIFTacticalOrder SlotOrder = Order;
				SlotOrder.TargetLocation = Plan.Slots[Index].Location;
				SlotOrder.FacingYaw = Plan.Slots[Index].FacingYaw;
				if (SlotOrder.CohesiveMarchSpeed <= 0.f && Plan.MarchSpeed > 0.f)
				{
					SlotOrder.CohesiveMarchSpeed = Plan.MarchSpeed;
				}
				TryIssue(*FoundAgent, SlotOrder);
				AgentByActor.Remove(UnitActor);
			}
		}

		// Never silently drop units when formation planning fails or leaves unassigned members.
		if (!AgentByActor.IsEmpty())
		{
			FVector FallbackLocation = Order.TargetLocation;
			if (const UNavigationSystemV1* const Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
			{
				if (const ANavigationData* const NavData = Nav->GetDefaultNavDataInstance())
				{
					FNavLocation Projected;
					if (NavData->ProjectPoint(Order.TargetLocation, Projected, FVector(700.f, 700.f, 300.f)))
					{
						FallbackLocation = Projected.Location;
					}
				}
			}

			FIFTacticalOrder FallbackOrder = Order;
			FallbackOrder.TargetLocation = FallbackLocation;
			for (const TPair<AActor*, IIFOrderableAgent*>& Remaining : AgentByActor)
			{
				if (Remaining.Value)
				{
					TryIssue(Remaining.Value, FallbackOrder);
				}
				else
				{
					++Result.RejectedCount;
				}
			}
		}
	}
	else if (Order.Type == EIFOrderType::FollowActor && !Infantry.IsEmpty() && IsValid(Order.TargetActor.Get()))
	{
		AActor* const LeaderActor = Order.TargetActor.Get();
		TArray<FIFFormationMember, TInlineAllocator<64>> Members;
		TMap<AActor*, IIFOrderableAgent*, TInlineSetAllocator<64>> AgentByActor;
		FVector Centroid = FVector::ZeroVector;

		for (const FResolvedRecipient& Entry : Infantry)
		{
			AIFUnitCharacter* const Unit = CastChecked<AIFUnitCharacter>(Entry.Actor);
			const UCapsuleComponent* const Capsule = Unit->GetCapsuleComponent();
			const FVector Feet = Unit->GetCharacterMovement()->GetActorFeetLocation();
			Members.Add({ Unit, Feet, Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight(),
				Unit->GetUnitRole(), Unit->GetUniqueID() });
			AgentByActor.Add(Unit, Entry.Agent);
			Centroid += Feet;
		}
		Centroid /= Members.Num();

		FIFFormationPlacementRequest FollowReq;
		FollowReq.AnchorPoint = LeaderActor->GetActorLocation();
		FollowReq.SquadCentroid = Centroid;
		FollowReq.FormationType = Order.Formation;
		FollowReq.LateralSpacing = 110.f;
		FollowReq.RankSpacing = 118.f;

		FVector Forward = LeaderActor->GetActorForwardVector().GetSafeNormal2D();
		if (Forward.IsNearlyZero())
		{
			Forward = FVector::ForwardVector;
		}
		const FVector Right = GetRight(Forward);
		FLayoutSlots Layout;
		FVector Anchor;
		const float Clearance = BuildLayout(FollowReq, Members, Forward, Anchor, Layout);
		float FrontOffset = 0.f;
		for (const FLayoutSlot& Slot : Layout)
		{
			FrontOffset = FMath::Max(FrontOffset, (Slot.Pose.Location - Anchor) | Forward);
		}
		for (const FLayoutSlot& Slot : Layout)
		{
			AActor* const UnitActor = Slot.Member->Unit.Get();
			IIFOrderableAgent** const FoundAgent = AgentByActor.Find(UnitActor);
			if (!FoundAgent || !*FoundAgent)
			{
				++Result.RejectedCount;
				continue;
			}
			const FVector Delta = Slot.Pose.Location - Anchor;
			FIFTacticalOrder SlotOrder = Order;
			SlotOrder.TargetLocation = FVector((Delta | Forward) - FrontOffset - Clearance * 1.8, Delta | Right, 0.0);
			TryIssue(*FoundAgent, SlotOrder);
			AgentByActor.Remove(UnitActor);
		}
		Result.RejectedCount += AgentByActor.Num();
	}
	else
	{
		for (const FResolvedRecipient& Entry : Infantry)
		{
			TryIssue(Entry.Agent, Order);
		}
	}

	if (!SiegeEngines.IsEmpty())
	{
		if (bIsSpatialMoveOrder)
		{
			const UWorld* const World = GetWorld();
			const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			const ANavigationData* const SiegeNavData = IsValid(NavSys)
				? (NavSys->GetNavDataForProps(FNavAgentProperties(SiegeFallbackRadiusCm, SiegeAgentHeightCm))
					? NavSys->GetNavDataForProps(FNavAgentProperties(SiegeFallbackRadiusCm, SiegeAgentHeightCm))
					: NavSys->GetDefaultNavDataInstance())
				: nullptr;
			const FSharedConstNavQueryFilter GroundOnlyFilter = IsValid(SiegeNavData)
				? UNavigationQueryFilter::GetQueryFilter<UIFNavFilter_GroundOnly>(*SiegeNavData)
				: nullptr;

			const FVector Forward = FRotator(0.0, Order.FacingYaw, 0.0).Vector().GetSafeNormal2D();
			const FVector Right = GetRight(Forward.IsNearlyZero() ? FVector::ForwardVector : Forward);

			float MaxSpacing = (2.f * SiegeFallbackRadiusCm) + SiegeStandoffClearanceCm;
			for (const FResolvedRecipient& Entry : SiegeEngines)
			{
				const AIFSiegeEngine* const Engine = CastChecked<AIFSiegeEngine>(Entry.Actor);
				const float EngineRadius = FMath::Max(Engine->GetCombatRadiusCm(), SiegeFallbackRadiusCm);
				MaxSpacing = FMath::Max(MaxSpacing, (2.f * EngineRadius) + SiegeStandoffClearanceCm);
			}

			for (int32 Index = 0; Index < SiegeEngines.Num(); ++Index)
			{
				const float LateralOffset = (Index - 0.5f * (SiegeEngines.Num() - 1)) * MaxSpacing;
				const FVector CandidateLoc = Order.TargetLocation + Right * LateralOffset;

				FIFTacticalOrder SiegeOrder = Order;
				if (IsValid(SiegeNavData))
				{
					FNavLocation Projected;
					if (!SiegeNavData->ProjectPoint(CandidateLoc, Projected, FVector(SiegeFallbackRadiusCm, SiegeFallbackRadiusCm, GroundSlotMaxProjectionZ), GroundOnlyFilter))
					{
						++Result.RejectedCount;
						continue;
					}
					SiegeOrder.TargetLocation = Projected.Location;
				}
				else
				{
					SiegeOrder.TargetLocation = CandidateLoc;
				}
				TryIssue(SiegeEngines[Index].Agent, SiegeOrder);
			}
		}
		else
		{
			for (const FResolvedRecipient& Entry : SiegeEngines)
			{
				TryIssue(Entry.Agent, Order);
			}
		}
	}

	for (const FResolvedRecipient& Entry : Others)
	{
		TryIssue(Entry.Agent, Order);
	}

	if (Result.AcceptedCount > 0)
	{
		Result.ResolvedCenter = ResolvedSum / Result.AcceptedCount;
	}

#if ENABLE_VISUAL_LOG
	UE_VLOG(
		this,
		LogIronField,
		Log,
		TEXT("DispatchOrder Id=%u Team=%u Source=%s Type=%s Accepted=%d Rejected=%d Center=%s"),
		Order.OrderId,
		Order.IssuingTeamId,
		*EnumValueToString(StaticEnum<EIFTacticalOrderSource>(), static_cast<int64>(Order.Source)),
		*EnumValueToString(StaticEnum<EIFOrderType>(), static_cast<int64>(Order.Type)),
		Result.AcceptedCount,
		Result.RejectedCount,
		*Result.ResolvedCenter.ToCompactString());
#endif

	OnOrderDispatched.Broadcast(Order, Result);
	return Result;
}

FVector UIFSquadCommandSubsystem::SnapshotFormationMembers(
	FGenericTeamId TeamId, TConstArrayView<AIFUnitCharacter*> Units, TArray<FIFFormationMember>& OutMembers)
{
	OutMembers.Reset(Units.Num());
	TSet<AIFUnitCharacter*, DefaultKeyFuncs<AIFUnitCharacter*>, TInlineSetAllocator<64>> Seen;
	FVector Centroid = FVector::ZeroVector;
	for (AIFUnitCharacter* Unit : Units)
	{
		if (!IsValid(Unit) || !Unit->IsAlive() || Unit->GetGenericTeamId() != TeamId
			|| (!IsValid(Unit->GetUnitController()) && !IsValid(Unit->GetWorkerController()))
			|| Seen.Contains(Unit))
		{
			continue;
		}
		Seen.Add(Unit);
		const UCapsuleComponent* Capsule = Unit->GetCapsuleComponent();
		const FVector Feet = Unit->GetCharacterMovement()->GetActorFeetLocation();
		OutMembers.Add({Unit, Feet, Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight(),
			Unit->GetUnitRole(), Unit->GetUniqueID()});
		Centroid += Feet;
	}
	return OutMembers.IsEmpty() ? Centroid : Centroid / OutMembers.Num();
}

bool UIFSquadCommandSubsystem::BuildFormationPlan(
	const FIFFormationPlacementRequest& Request, TConstArrayView<FIFFormationMember> Members, FIFFormationPlan& OutPlan)
{
	return BuildFormationPlan(Request, Members, OutPlan, false);
}

bool UIFSquadCommandSubsystem::BuildFormationPlan(
	const FIFFormationPlacementRequest& Request, TConstArrayView<FIFFormationMember> Members,
	FIFFormationPlan& OutPlan, bool bClampGroundProjectionZ)
{
	OutPlan.Reset();
	const UWorld* World = GetWorld();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const ANavigationData* NavData = IsValid(Nav) ? Nav->GetDefaultNavDataInstance() : nullptr;
	if (!IsValid(NavData) || Members.IsEmpty() || !Members[0].Unit.IsValid())
	{
		return false;
	}

	FLayoutSlots Layout;
	FVector Anchor;
	const FVector Forward = GetFacing(Request);
	const float CellSize = BuildLayout(Request, Members, Forward, Anchor, Layout);
	FNavLocation Surface;
	const double FallbackHeight = bClampGroundProjectionZ ? GroundSlotMaxProjectionZ : (Request.bOverrideFacingYaw ? 350.0 : 75.0);
	const FVector WideExtent(700.f, 700.f, 300.f);
	bool bProjectedAnchor = NavData->ProjectPoint(Anchor, Surface, FVector(60.0, 60.0, 75.0))
		|| NavData->ProjectPoint(Request.AnchorPoint, Surface, FVector(90.0, 90.0, FallbackHeight))
		|| NavData->ProjectPoint(Anchor, Surface, WideExtent);

	if (!bProjectedAnchor)
	{
		const FVector ToCentroid = (Request.SquadCentroid - Anchor).GetSafeNormal2D();
		if (!ToCentroid.IsNearlyZero())
		{
			for (float StepDist = 150.f; StepDist <= 600.f; StepDist += 150.f)
			{
				const FVector SteppedAnchor = Anchor + ToCentroid * StepDist;
				if (NavData->ProjectPoint(SteppedAnchor, Surface, WideExtent))
				{
					bProjectedAnchor = true;
					break;
				}
			}
		}
	}

	if (!bProjectedAnchor)
	{
		return false;
	}

	FSlotPlacement Placement(*World, *NavData, Surface.Location, CellSize, Members, OutPlan, bClampGroundProjectionZ);
	OutPlan.Slots.Reserve(Layout.Num());
	OutPlan.Members.Reserve(Layout.Num());
	ProjectionWork.Reset(Layout.Num());
	RaycastWork.Reset(Layout.Num());
	const FVector Shift = Surface.Location - Anchor;
	for (FLayoutSlot& Slot : Layout)
	{
		Slot.Pose.Location += Shift;
		const FVector Extent = Placement.GetProjectionExtent(Slot.Pose.Location);
		ProjectionWork.Emplace(Slot.Pose.Location, FBox(Slot.Pose.Location - Extent, Slot.Pose.Location + Extent));
	}
	NavData->BatchProjectPoints(ProjectionWork);
	for (const FNavigationProjectionWork& Projection : ProjectionWork)
	{
		if (Projection.bResult)
		{
			RaycastWork.Emplace(Surface.Location, Projection.OutLocation.Location);
		}
	}
	NavData->BatchRaycast(RaycastWork, NavData->GetDefaultQueryFilter());

	TArray<int32, TInlineAllocator<64>> Blocked;
	int32 RayIndex = 0;
	for (int32 Index = 0; Index < Layout.Num(); ++Index)
	{
		const FNavigationProjectionWork& Projection = ProjectionWork[Index];
		if (!Projection.bResult || RaycastWork[RayIndex++].bDidHit || !Placement.TryReserve(Layout[Index], Projection.OutLocation.Location))
		{
			Blocked.Add(Index);
		}
	}

	// Preserve valid ranks, then use a fixed number of nearby seats for each obstructed slot.
	// Each candidate is visited once; crowded clicks never trigger a full layout retry or ring flood.
	const FVector SideStep = GetRight(Forward) * CellSize;
	const FVector BackStep = -Forward * CellSize;
	const FVector Offsets[] = {SideStep, -SideStep, BackStep, BackStep + SideStep, BackStep - SideStep, 2.0 * BackStep};
	int32 OverflowIndex = 0;
	const int32 OverflowBudget = 4 * Blocked.Num();
	TArray<int32, TInlineAllocator<16>> OverflowLanes{0};
	if (!Blocked.IsEmpty())
	{
		const int32 HalfWidth = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Layout.Num()))) / 2);
		for (int32 Sign : {1, -1})
		{
			const FVector End = Surface.Location + SideStep * (Sign * HalfWidth);
			FVector Hit = End;
			NavData->Raycast(Surface.Location, End, Hit, NavData->GetDefaultQueryFilter());
			const int32 Lanes = FMath::Min(HalfWidth, FMath::FloorToInt(FVector::Dist2D(Surface.Location, Hit) / CellSize));
			for (int32 Lane = 1; Lane <= Lanes; ++Lane)
			{
				OverflowLanes.Add(Sign * Lane);
			}
		}
		OverflowLanes.Sort([](int32 A, int32 B) { return FMath::Abs(A) == FMath::Abs(B) ? A > B : FMath::Abs(A) < FMath::Abs(B); });
	}
	for (int32 Index : Blocked)
	{
		const FLayoutSlot& Slot = Layout[Index];
		bool bPlaced = false;
		for (const FVector& Offset : Offsets)
		{
			if (Placement.TryNearbySlot(Slot, Slot.Pose.Location + Offset))
			{
				bPlaced = true;
				break;
			}
		}
		while (!bPlaced && OverflowIndex < OverflowBudget)
		{
			const int32 Row = OverflowIndex / OverflowLanes.Num();
			const int32 Side = OverflowLanes[OverflowIndex % OverflowLanes.Num()];
			++OverflowIndex;
			bPlaced = Placement.TryNearbySlot(Slot, Surface.Location + BackStep * Row + SideStep * Side);
		}
	}

	if (OutPlan.Slots.IsEmpty())
	{
		return false;
	}
	for (const FIFFormationSlot& Slot : OutPlan.Slots)
	{
		OutPlan.Center += Slot.Location;
	}
	OutPlan.FormationType = Request.FormationType;
	OutPlan.Center /= OutPlan.Slots.Num();
	if (!Request.bIsDrag && !Request.bOverrideFacingYaw && OutPlan.Members.Num() > 1)
	{
		OutPlan.MarchSpeed = TNumericLimits<float>::Max();
		for (const FIFFormationMember& Member : OutPlan.Members)
		{
			if (const AIFUnitCharacter* Unit = Member.Unit.Get())
			{
				OutPlan.MarchSpeed = FMath::Min(OutPlan.MarchSpeed, Unit->GetDefaultMoveSpeed());
			}
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::CommitFormationPlan(FGenericTeamId TeamId, const FIFFormationPlan& Plan) const
{
	bool bIssued = false;
	for (int32 Index = 0; Index < Plan.Members.Num(); ++Index)
	{
		AIFUnitCharacter* Unit = Plan.Members[Index].Unit.Get();
		if (IsValid(Unit) && Unit->IsAlive() && Unit->GetGenericTeamId() == TeamId)
		{
			Unit->DetachFromSiegeCrew();
			Unit->SetActiveFormation(Plan.FormationType);
			const FIFFormationSlot& Slot = Plan.Slots[Index];
			if (AIFUnitAIController* Controller = Unit->GetUnitController(); IsValid(Controller))
			{
				Controller->ExecuteMoveOrder(Slot.Location, Slot.FacingYaw, Plan.MarchSpeed, true);
				bIssued = true;
			}
			else if (AIFWorkerAIController* WorkerAI = Unit->GetWorkerController(); IsValid(WorkerAI))
			{
				WorkerAI->OrderMoveToLocation(Slot.Location);
				bIssued = true;
			}
		}
	}
	return bIssued;
}

bool UIFSquadCommandSubsystem::IssueMoveOrder(
	FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units, const FIFFormationPlacementRequest& Request, FVector* OutCenter)
{
	TArray<FIFFormationMember> Members;
	SnapshotFormationMembers(TeamId, Units, Members);
	FIFFormationPlan Plan;
	if (!BuildFormationPlan(Request, Members, Plan) || !CommitFormationPlan(TeamId, Plan))
	{
		return false;
	}
	if (OutCenter)
	{
		*OutCenter = Plan.Center;
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueMoveOrder(
	FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units, const FVector& Location, float FacingYaw,
	EIFTacticalFormationType Formation, float Spacing)
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = Location;
	Request.FormationType = Formation;
	Request.LateralSpacing = Spacing;
	Request.RankSpacing = Spacing * 1.08f;
	Request.bOverrideFacingYaw = true;
	Request.OverrideFacingYaw = FacingYaw;
	return IssueMoveOrder(TeamId, Units, Request);
}

bool UIFSquadCommandSubsystem::IssueFollowOrder(
	FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units, AActor* TargetActor,
	EIFTacticalFormationType Formation, float Spacing)
{
	if (!IsValid(TargetActor))
	{
		return false;
	}

	TArray<FIFFormationMember> Members;
	FIFFormationPlacementRequest Request;
	Request.SquadCentroid = SnapshotFormationMembers(TeamId, Units, Members);
	if (Members.IsEmpty())
	{
		return false;
	}
	Request.AnchorPoint = TargetActor->GetActorLocation();
	Request.FormationType = Formation;
	Request.LateralSpacing = Spacing;
	Request.RankSpacing = Spacing * 1.08f;
	const FVector Forward = TargetActor->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = GetRight(Forward);
	FLayoutSlots Layout;
	FVector Anchor;
	const float Clearance = BuildLayout(Request, Members, Forward, Anchor, Layout);
	float FrontOffset = 0.f;
	for (const FLayoutSlot& Slot : Layout)
	{
		FrontOffset = FMath::Max(FrontOffset, (Slot.Pose.Location - Anchor) | Forward);
	}
	for (const FLayoutSlot& Slot : Layout)
	{
		if (AIFUnitAIController* UnitAI = Slot.Member->Unit->GetUnitController(); IsValid(UnitAI))
		{
			Slot.Member->Unit->DetachFromSiegeCrew();
			const FVector Delta = Slot.Pose.Location - Anchor;
			const FVector LocalOffset((Delta | Forward) - FrontOffset - Clearance * 1.8, Delta | Right, 0.0);
			UnitAI->ExecuteFollowOrder(TargetActor, LocalOffset);
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueAttackTargetOrder(
	FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units, AActor* TargetActor, bool bSpreadAcrossCluster)
{
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(TeamId, TargetActor))
	{
		return false;
	}

	if (AIFStructure* const TargetStructure = Cast<AIFStructure>(TargetActor))
	{
		TArray<AIFUnitCharacter*> ValidUnits;
		GatherValidTeamUnits(TeamId, Units, ValidUnits);
		if (ValidUnits.IsEmpty())
		{
			return false;
		}
		for (AIFUnitCharacter* Unit : ValidUnits)
		{
			Unit->DetachFromSiegeCrew();
			Unit->GetUnitController()->ExecuteAttackTargetOrder(TargetActor);
		}
		return true;
	}

	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const UIFCombatantRegistrySubsystem* Registry = IsValid(World) ? World->GetSubsystem<UIFCombatantRegistrySubsystem>() : nullptr;
	TArray<AIFBaseCharacter*> Cluster;
	if (bSpreadAcrossCluster && Cast<AIFBaseCharacter>(TargetActor) && ValidUnits.Num() > 1 && IsValid(Registry))
	{
		Registry->FindHostileCharactersInRadius(TargetActor->GetActorLocation(), ClusterSpreadRadius, TeamId, Cluster);
	}
	TArray<int32, TInlineAllocator<16>> TargetLoad;
	TargetLoad.Init(0, Cluster.Num());
	for (AIFUnitCharacter* Unit : ValidUnits)
	{
		AActor* AssignedTarget = TargetActor;
		if (Cluster.Num() > 1)
		{
			int32 BestIndex = 0;
			double BestScore = TNumericLimits<double>::Max();
			for (int32 Index = 0; Index < Cluster.Num(); ++Index)
			{
				const double PrimaryBias = Cluster[Index] == TargetActor ? -80.0 : 0.0;
				const double Score = FVector::Dist2D(Unit->GetActorLocation(), Cluster[Index]->GetActorLocation())
					+ TargetLoad[Index] * ClusterTargetLoadPenalty + PrimaryBias;
				if (Score < BestScore)
				{
					BestScore = Score;
					BestIndex = Index;
				}
			}
			++TargetLoad[BestIndex];
			AssignedTarget = Cluster[BestIndex];
		}
		Unit->DetachFromSiegeCrew();
		Unit->GetUnitController()->ExecuteAttackTargetOrder(AssignedTarget);
	}
	return true;
}

void UIFSquadCommandSubsystem::GatherValidTeamUnits(
	FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units, TArray<AIFUnitCharacter*>& OutUnits)
{
	OutUnits.Reset(Units.Num());
	for (AIFUnitCharacter* Unit : Units)
	{
		if (IsValid(Unit) && Unit->IsAlive() && Unit->GetGenericTeamId() == TeamId && IsValid(Unit->GetUnitController()))
		{
			OutUnits.AddUnique(Unit);
		}
	}
}
