#include "AI/IFSquadCommandSubsystem.h"

#include "AI/Commander/IFArmyFormationTemplateDataAsset.h"
#include "AI/IFCombatantRegistrySubsystem.h"
#include "AI/IFUnitAIController.h"
#include "Algo/Sort.h"
#include "Character/IFBaseCharacter.h"
#include "Character/IFUnitCharacter.h"
#include "Engine/World.h"
#include "NavigationSystem.h"

namespace IFSquadInternal
{
	constexpr float MinSlotSpacingCm = 86.f;
	constexpr float MinInterSlotClearanceCm = 74.f;
	constexpr float LineAspectRatio = 2.5f;
	constexpr int32 MinLineColumns = 3;
	constexpr int32 MaxLineColumns = 12;
	constexpr float WallPullbackCm = 38.f;
	constexpr float ElevatedSurfaceZThresholdCm = 100.f;
	constexpr float ClusterSpreadRadiusCm = 450.f;
	constexpr float ClusterTargetLoadPenaltyCm = 180.f;
	constexpr int32 MaxHungarianUnits = 64;

	FVector YawToForward2D(float YawDegrees)
	{
		const float Rad = FMath::DegreesToRadians(YawDegrees);
		return FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f);
	}

	FVector ComputeRightFromForward(const FVector& Forward)
	{
		return FVector(-Forward.Y, Forward.X, 0.f).GetSafeNormal2D();
	}

	FVector ComputeForwardFromRight(const FVector& Right)
	{
		// Dragging left-to-right across the viewport defines +Right; Right x Up = (Ry, -Rx, 0) faces away from camera.
		return FVector(Right.Y, -Right.X, 0.f).GetSafeNormal2D();
	}

	bool ProjectPointPreservingElevation(
		const UNavigationSystemV1& NavSys,
		const FVector& Point,
		FNavLocation& OutLocation,
		bool bPreferElevated)
	{
		if (bPreferElevated && NavSys.ProjectPointToNavigation(Point, OutLocation, FVector(80.f, 80.f, 75.f)))
		{
			return true;
		}
		return NavSys.ProjectPointToNavigation(Point, OutLocation, FVector(260.f, 260.f, 450.f));
	}

	bool IsSlotClearOfAccepted(const FVector& Candidate, const TArray<FIFFormationSlot>& AcceptedSlots)
	{
		const float MinSq = FMath::Square(MinInterSlotClearanceCm);
		for (const FIFFormationSlot& Existing : AcceptedSlots)
		{
			if (FMath::Abs(Existing.Location.Z - Candidate.Z) < 120.f
				&& FVector::DistSquared2D(Existing.Location, Candidate) < MinSq)
			{
				return false;
			}
		}
		return true;
	}

	FVector ResolveWallSafeNonOverlappingSlot(
		UWorld* World,
		const UNavigationSystemV1* NavSys,
		const FVector& NavAnchor,
		const FVector& RawPos,
		bool bPreferElevated,
		const TArray<FIFFormationSlot>& AcceptedSlots)
	{
		auto TryResolvePoint = [&](const FVector& TargetPos, FVector& OutPos) -> bool
		{
			FVector Candidate = TargetPos;
			if (IsValid(NavSys) && IsValid(World))
			{
				FVector HitLoc = FVector::ZeroVector;
				if (UNavigationSystemV1::NavigationRaycast(World, NavAnchor, TargetPos, HitLoc))
				{
					const FVector ToHit = (HitLoc - NavAnchor).GetSafeNormal2D();
					const float HitDist = FVector::Dist2D(NavAnchor, HitLoc);
					Candidate = (HitDist > WallPullbackCm)
						? (HitLoc - ToHit * WallPullbackCm)
						: NavAnchor;
				}

				FNavLocation Projected;
				if (!ProjectPointPreservingElevation(*NavSys, Candidate, Projected, bPreferElevated))
				{
					return false;
				}
				Candidate = Projected.Location;
			}

			if (!IsSlotClearOfAccepted(Candidate, AcceptedSlots))
			{
				return false;
			}

			OutPos = Candidate;
			return true;
		};

		FVector Resolved = RawPos;
		if (TryResolvePoint(RawPos, Resolved))
		{
			return Resolved;
		}

		// Deterministic spiral ring search around NavAnchor so wall-clamped slots never stack.
		constexpr float RingStepCm = 85.f;
		constexpr int32 NumRings = 4;
		constexpr int32 AnglesPerRing = 12;
		for (int32 Ring = 1; Ring <= NumRings; ++Ring)
		{
			const float Radius = static_cast<float>(Ring) * RingStepCm;
			for (int32 AngleIdx = 0; AngleIdx < AnglesPerRing; ++AngleIdx)
			{
				const float Angle = static_cast<float>(AngleIdx) * (2.f * PI / static_cast<float>(AnglesPerRing));
				const FVector RingCandidate = NavAnchor + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);
				if (TryResolvePoint(RingCandidate, Resolved))
				{
					return Resolved;
				}
			}
		}

		return NavAnchor;
	}

	void BuildRawFollowOffsets(
		int32 Count,
		EIFTacticalFormationType FormationType,
		float Spacing,
		TArray<FVector2D>& OutLocalOffsets)
	{
		OutLocalOffsets.Reset();
		if (Count <= 0)
		{
			return;
		}
		OutLocalOffsets.Reserve(Count);

		if (Count == 1)
		{
			OutLocalOffsets.Add(FVector2D::ZeroVector);
			return;
		}

		if (FormationType == EIFTacticalFormationType::Circle)
		{
			int32 Remaining = Count;
			float CurRadius = FMath::Max(Spacing, (static_cast<float>(Count) * Spacing) / (2.f * PI));
			while (Remaining > 0)
			{
				const float Circumference = 2.f * PI * CurRadius;
				const int32 RingCap = FMath::Max(1, FMath::FloorToInt(Circumference / Spacing));
				const int32 UnitsOnRing = FMath::Min(Remaining, RingCap);
				const float AngleStep = (2.f * PI) / static_cast<float>(UnitsOnRing);
				for (int32 i = 0; i < UnitsOnRing; ++i)
				{
					const float Angle = static_cast<float>(i) * AngleStep;
					OutLocalOffsets.Emplace(FMath::Cos(Angle) * CurRadius, FMath::Sin(Angle) * CurRadius);
				}
				Remaining -= UnitsOnRing;
				CurRadius = FMath::Max(0.f, CurRadius - Spacing);
				if (CurRadius < Spacing * 0.6f && Remaining > 0)
				{
					for (int32 i = 0; i < Remaining; ++i)
					{
						OutLocalOffsets.Add(FVector2D::ZeroVector);
					}
					break;
				}
			}
			return;
		}

		const int32 Columns = (FormationType == EIFTacticalFormationType::Square)
			? FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count))), 1, Count)
			: FMath::Clamp(
				FMath::RoundToInt(FMath::Sqrt(static_cast<float>(Count) * LineAspectRatio)),
				FMath::Min(Count, MinLineColumns),
				FMath::Min(Count, MaxLineColumns));

		const int32 Rows = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Count) / static_cast<float>(Columns)));
		const float RowCenter = 0.5f * static_cast<float>(Rows - 1);

		for (int32 Row = 0; Row < Rows && OutLocalOffsets.Num() < Count; ++Row)
		{
			const int32 UnitsInRow = FMath::Min(Columns, Count - Row * Columns);
			const float ColCenter = 0.5f * static_cast<float>(UnitsInRow - 1);
			const float FwdOffset = (RowCenter - static_cast<float>(Row)) * Spacing;
			for (int32 Col = 0; Col < UnitsInRow; ++Col)
			{
				const float RightOffset = (static_cast<float>(Col) - ColCenter) * Spacing;
				OutLocalOffsets.Emplace(FwdOffset, RightOffset);
			}
		}
	}

	/** Exact O(N^3) Kuhn-Munkres (Hungarian) assignment minimizing 2D squared travel distance. */
	void SolveHungarianAssignment(
		const TArray<AIFUnitCharacter*>& Units,
		const TArray<FIFFormationSlot>& Slots,
		TArray<int32>& OutSlotIndicesForUnits)
	{
		const int32 N = Units.Num();
		OutSlotIndicesForUnits.SetNum(N);

		TArray<double> U;
		TArray<double> V;
		TArray<int32> P;
		TArray<int32> Way;
		U.Init(0.0, N + 1);
		V.Init(0.0, N + 1);
		P.Init(0, N + 1);
		Way.Init(0, N + 1);

		for (int32 i = 1; i <= N; ++i)
		{
			P[0] = i;
			int32 j0 = 0;
			TArray<double> MinV;
			TArray<uint8> Used;
			MinV.Init(TNumericLimits<double>::Max(), N + 1);
			Used.Init(0, N + 1);

			const FVector UnitLoc = Units[i - 1]->GetActorLocation();

			do
			{
				Used[j0] = 1;
				const int32 i0 = P[j0];
				const FVector LocI0 = (i0 == i) ? UnitLoc : Units[i0 - 1]->GetActorLocation();
				double Delta = TNumericLimits<double>::Max();
				int32 j1 = 0;

				for (int32 j = 1; j <= N; ++j)
				{
					if (Used[j])
					{
						continue;
					}
					const double Cost = static_cast<double>(FVector::DistSquared2D(LocI0, Slots[j - 1].Location));
					const double Cur = Cost - U[i0] - V[j];
					if (Cur < MinV[j])
					{
						MinV[j] = Cur;
						Way[j] = j0;
					}
					if (MinV[j] < Delta)
					{
						Delta = MinV[j];
						j1 = j;
					}
				}

				for (int32 j = 0; j <= N; ++j)
				{
					if (Used[j])
					{
						U[P[j]] += Delta;
						V[j] -= Delta;
					}
					else
					{
						MinV[j] -= Delta;
					}
				}

				j0 = j1;
			} while (P[j0] != 0);

			do
			{
				const int32 j1 = Way[j0];
				P[j0] = P[j1];
				j0 = j1;
			} while (j0 != 0);
		}

		for (int32 j = 1; j <= N; ++j)
		{
			if (P[j] >= 1 && P[j] <= N)
			{
				OutSlotIndicesForUnits[P[j] - 1] = j - 1;
			}
		}
	}
}

bool UIFSquadCommandSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* const World = Cast<UWorld>(Outer);
	return IsValid(World) && World->IsGameWorld();
}

bool UIFSquadCommandSubsystem::ComputeFormationSlots(
	const FIFFormationPlacementRequest& Request,
	TArray<FIFFormationSlot>& OutSlots,
	FVector& OutCenter,
	float& OutFacingYaw) const
{
	OutSlots.Reset();
	if (Request.UnitCount <= 0)
	{
		return false;
	}

	const int32 Count = Request.UnitCount;
	const float BaseLateral = FMath::Max(Request.LateralSpacing, IFSquadInternal::MinSlotSpacingCm);
	const float BaseRank = FMath::Max(Request.RankSpacing, IFSquadInternal::MinSlotSpacingCm);

	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const bool bPreferElevated = Request.AnchorPoint.Z > IFSquadInternal::ElevatedSurfaceZThresholdCm;

	FVector NavAnchor = Request.AnchorPoint;
	if (IsValid(NavSys))
	{
		FNavLocation ProjectedAnchor;
		if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, Request.AnchorPoint, ProjectedAnchor, bPreferElevated))
		{
			NavAnchor = ProjectedAnchor.Location;
		}
	}

	// Resolve fallback forward direction.
	FVector FallbackFwd = Request.FallbackForward.GetSafeNormal2D();
	if (!Request.bIsDrag)
	{
		const FVector FromSquad = (NavAnchor - Request.SquadCentroid);
		if (FromSquad.SizeSquared2D() >= FMath::Square(60.f))
		{
			FallbackFwd = FromSquad.GetSafeNormal2D();
		}
	}
	if (FallbackFwd.IsNearlyZero())
	{
		FallbackFwd = FVector::ForwardVector;
	}

	FVector FormationForward = FallbackFwd;
	if (Request.bOverrideFacingYaw)
	{
		FormationForward = IFSquadInternal::YawToForward2D(Request.OverrideFacingYaw);
	}
	FVector FormationRight = IFSquadInternal::ComputeRightFromForward(FormationForward);

	const FVector DragVec2D = FVector(
		Request.DragEndPoint.X - Request.AnchorPoint.X,
		Request.DragEndPoint.Y - Request.AnchorPoint.Y,
		0.f);
	const float DragLen = Request.bIsDrag ? DragVec2D.Size2D() : 0.f;

	TArray<FVector> RawPositions;
	TArray<float> RawYaws;
	RawPositions.Reserve(Count);
	RawYaws.Reserve(Count);

	if (Request.FormationType == EIFTacticalFormationType::Circle)
	{
		OutCenter = NavAnchor;
		if (Request.bIsDrag && DragLen >= 20.f && !Request.bOverrideFacingYaw)
		{
			FormationForward = DragVec2D / DragLen;
			FormationRight = IFSquadInternal::ComputeRightFromForward(FormationForward);
		}
		OutFacingYaw = FormationForward.Rotation().Yaw;

		if (Count == 1)
		{
			RawPositions.Add(NavAnchor);
			RawYaws.Add(OutFacingYaw);
		}
		else
		{
			const float DefaultRadius = FMath::Max(BaseLateral, (static_cast<float>(Count) * BaseLateral) / (2.f * PI));
			const float MinCircleRadius = 92.f;
			float CurRadius = (Request.bIsDrag && DragLen >= 20.f)
				? FMath::Clamp(DragLen, MinCircleRadius, 900.f)
				: DefaultRadius;

			const float StartAngle = FMath::Atan2(FormationForward.Y, FormationForward.X);
			int32 Remaining = Count;
			while (Remaining > 0)
			{
				const float Circumference = 2.f * PI * CurRadius;
				const int32 RingCap = FMath::Max(1, FMath::FloorToInt(Circumference / 92.f));
				const int32 UnitsOnRing = FMath::Min(Remaining, RingCap);
				const float AngleStep = (2.f * PI) / static_cast<float>(UnitsOnRing);
				for (int32 i = 0; i < UnitsOnRing; ++i)
				{
					const float Angle = StartAngle + static_cast<float>(i) * AngleStep;
					const FVector Offset(FMath::Cos(Angle) * CurRadius, FMath::Sin(Angle) * CurRadius, 0.f);
					RawPositions.Add(NavAnchor + Offset);
					RawYaws.Add(FRotator::NormalizeAxis(FMath::RadiansToDegrees(Angle)));
				}
				Remaining -= UnitsOnRing;
				CurRadius = FMath::Max(0.f, CurRadius - 95.f);
				if (CurRadius < 60.f && Remaining > 0)
				{
					for (int32 i = 0; i < Remaining; ++i)
					{
						RawPositions.Add(NavAnchor);
						RawYaws.Add(OutFacingYaw);
					}
					break;
				}
			}
		}
	}
	else if (Request.FormationType == EIFTacticalFormationType::Square)
	{
		const int32 Columns = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Count))), 1, Count);
		const int32 Rows = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Count) / static_cast<float>(Columns)));
		float EffLateral = BaseLateral;
		float EffRank = BaseRank;
		FVector FrontRankCenter = NavAnchor;

		if (Request.bIsDrag && DragLen >= 20.f)
		{
			FormationRight = DragVec2D / DragLen;
			FormationForward = Request.bOverrideFacingYaw
				? IFSquadInternal::YawToForward2D(Request.OverrideFacingYaw)
				: IFSquadInternal::ComputeForwardFromRight(FormationRight);

			FrontRankCenter = 0.5f * (Request.AnchorPoint + Request.DragEndPoint);
			FrontRankCenter.Z = NavAnchor.Z;
			if (IsValid(NavSys))
			{
				FNavLocation ProjectedMid;
				if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, FrontRankCenter, ProjectedMid, bPreferElevated))
				{
					FrontRankCenter = ProjectedMid.Location;
				}
			}

			if (Columns > 1)
			{
				EffLateral = FMath::Clamp(DragLen / static_cast<float>(Columns - 1), 92.f, 138.f);
			}
			EffRank = FMath::Clamp(EffLateral * 1.04f, 96.f, 138.f);
		}

		OutFacingYaw = FormationForward.Rotation().Yaw;
		const float CenterRowOffset = Request.bIsDrag ? (0.5f * static_cast<float>(Rows - 1) * EffRank) : 0.f;
		OutCenter = FrontRankCenter - FormationForward * CenterRowOffset;

		for (int32 Row = 0; Row < Rows && RawPositions.Num() < Count; ++Row)
		{
			const int32 UnitsInRow = FMath::Min(Columns, Count - Row * Columns);
			const float ColCenter = 0.5f * static_cast<float>(UnitsInRow - 1);
			const float FwdOffset = Request.bIsDrag
				? (-static_cast<float>(Row) * EffRank)
				: ((0.5f * static_cast<float>(Rows - 1) - static_cast<float>(Row)) * EffRank);
			for (int32 Col = 0; Col < UnitsInRow; ++Col)
			{
				const float RightOffset = (static_cast<float>(Col) - ColCenter) * EffLateral;
				RawPositions.Add(FrontRankCenter + FormationForward * FwdOffset + FormationRight * RightOffset);
				RawYaws.Add(OutFacingYaw);
			}
		}
	}
	else // Line (Bannerlord left-to-right frontage drag)
	{
		int32 Columns = FMath::Clamp(
			FMath::RoundToInt(FMath::Sqrt(static_cast<float>(Count) * IFSquadInternal::LineAspectRatio)),
			FMath::Min(Count, IFSquadInternal::MinLineColumns),
			FMath::Min(Count, IFSquadInternal::MaxLineColumns));
		float EffLateral = BaseLateral;
		FVector FrontRankCenter = NavAnchor;

		if (Request.bIsDrag && DragLen >= 20.f)
		{
			FormationRight = DragVec2D / DragLen;
			if (!Request.bOverrideFacingYaw)
			{
				FormationForward = IFSquadInternal::ComputeForwardFromRight(FormationRight);
			}
			else
			{
				FormationForward = IFSquadInternal::YawToForward2D(Request.OverrideFacingYaw);
			}

			FrontRankCenter = 0.5f * (Request.AnchorPoint + Request.DragEndPoint);
			FrontRankCenter.Z = NavAnchor.Z;
			if (IsValid(NavSys))
			{
				FNavLocation ProjectedMid;
				if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, FrontRankCenter, ProjectedMid, bPreferElevated))
				{
					FrontRankCenter = ProjectedMid.Location;
				}
			}

			Columns = FMath::Clamp(FMath::RoundToInt(DragLen / BaseLateral) + 1, 1, Count);
			if (Columns == Count && Count > 1)
			{
				EffLateral = FMath::Clamp(DragLen / static_cast<float>(Count - 1), 88.f, 155.f);
			}
		}

		OutFacingYaw = FormationForward.Rotation().Yaw;
		const int32 Rows = FMath::Max(1, FMath::CeilToInt(static_cast<float>(Count) / static_cast<float>(Columns)));
		const float CenterRowOffset = Request.bIsDrag ? (0.5f * static_cast<float>(Rows - 1) * BaseRank) : 0.f;
		OutCenter = FrontRankCenter - FormationForward * CenterRowOffset;

		for (int32 Row = 0; Row < Rows && RawPositions.Num() < Count; ++Row)
		{
			const int32 UnitsInRow = FMath::Min(Columns, Count - Row * Columns);
			const float ColCenter = 0.5f * static_cast<float>(UnitsInRow - 1);
			const float FwdOffset = Request.bIsDrag
				? (-static_cast<float>(Row) * BaseRank)
				: ((0.5f * static_cast<float>(Rows - 1) - static_cast<float>(Row)) * BaseRank);

			for (int32 Col = 0; Col < UnitsInRow; ++Col)
			{
				const float RightOffset = (static_cast<float>(Col) - ColCenter) * EffLateral;
				RawPositions.Add(FrontRankCenter + FormationForward * FwdOffset + FormationRight * RightOffset);
				RawYaws.Add(OutFacingYaw);
			}
		}
	}

	// Project & resolve each slot against NavMesh walls and previously accepted slots.
	FVector RayOrigin = OutCenter;
	if (IsValid(NavSys))
	{
		FNavLocation ProjectedRayOrigin;
		if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, OutCenter, ProjectedRayOrigin, bPreferElevated))
		{
			RayOrigin = ProjectedRayOrigin.Location;
		}
		else
		{
			RayOrigin = NavAnchor;
		}
	}

	OutSlots.Reserve(RawPositions.Num());
	for (int32 i = 0; i < RawPositions.Num(); ++i)
	{
		const FVector ResolvedPos = IFSquadInternal::ResolveWallSafeNonOverlappingSlot(
			World,
			NavSys,
			RayOrigin,
			RawPositions[i],
			bPreferElevated,
			OutSlots);

		FIFFormationSlot Slot;
		Slot.Location = ResolvedPos;
		Slot.FacingYaw = RawYaws[i];
		OutSlots.Add(Slot);
	}

	return !OutSlots.IsEmpty();
}

bool UIFSquadCommandSubsystem::ComputeFormationSlots(
	const FVector& Center,
	float FacingYaw,
	int32 Count,
	EIFTacticalFormationType FormationType,
	float Spacing,
	TArray<FIFFormationSlot>& OutSlots) const
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = Center;
	Request.DragEndPoint = Center;
	Request.SquadCentroid = Center;
	Request.FallbackForward = IFSquadInternal::YawToForward2D(FacingYaw);
	Request.FormationType = FormationType;
	Request.UnitCount = Count;
	Request.LateralSpacing = Spacing;
	Request.RankSpacing = Spacing * 1.08f;
	Request.bIsDrag = false;
	Request.bOverrideFacingYaw = true;
	Request.OverrideFacingYaw = FacingYaw;

	FVector UnusedCenter;
	float UnusedYaw = 0.f;
	return ComputeFormationSlots(Request, OutSlots, UnusedCenter, UnusedYaw);
}

bool UIFSquadCommandSubsystem::IssueMoveOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FIFFormationPlacementRequest& Request)
{
	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	FIFFormationPlacementRequest SizedRequest = Request;
	SizedRequest.UnitCount = ValidUnits.Num();

	TArray<FIFFormationSlot> Slots;
	FVector ResolvedCenter = Request.AnchorPoint;
	float ResolvedYaw = Request.OverrideFacingYaw;
	if (!ComputeFormationSlots(SizedRequest, Slots, ResolvedCenter, ResolvedYaw))
	{
		return false;
	}

	TArray<int32> SlotIndices;
	AssignUnitsToSlots(ValidUnits, Slots, ResolvedCenter, ResolvedYaw, SizedRequest.FormationType, SlotIndices);

	for (int32 i = 0; i < ValidUnits.Num(); ++i)
	{
		if (AIFUnitAIController* const AI = ValidUnits[i]->GetUnitController(); IsValid(AI))
		{
			const FIFFormationSlot& Slot = Slots[SlotIndices[i]];
			AI->ExecuteMoveOrder(Slot.Location, Slot.FacingYaw);
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueMoveOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FVector& Location,
	float FacingYaw,
	EIFTacticalFormationType Formation,
	float Spacing)
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = Location;
	Request.DragEndPoint = Location;
	Request.SquadCentroid = Location;
	Request.FallbackForward = IFSquadInternal::YawToForward2D(FacingYaw);
	Request.FormationType = Formation;
	Request.LateralSpacing = Spacing;
	Request.RankSpacing = Spacing * 1.08f;
	Request.bIsDrag = false;
	Request.bOverrideFacingYaw = true;
	Request.OverrideFacingYaw = FacingYaw;
	return IssueMoveOrder(TeamId, Units, Request);
}

bool UIFSquadCommandSubsystem::IssueAttackMoveOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FIFFormationPlacementRequest& Request)
{
	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	FIFFormationPlacementRequest SizedRequest = Request;
	SizedRequest.UnitCount = ValidUnits.Num();

	TArray<FIFFormationSlot> Slots;
	FVector ResolvedCenter = Request.AnchorPoint;
	float ResolvedYaw = Request.OverrideFacingYaw;
	if (!ComputeFormationSlots(SizedRequest, Slots, ResolvedCenter, ResolvedYaw))
	{
		return false;
	}

	TArray<int32> SlotIndices;
	AssignUnitsToSlots(ValidUnits, Slots, ResolvedCenter, ResolvedYaw, SizedRequest.FormationType, SlotIndices);

	for (int32 i = 0; i < ValidUnits.Num(); ++i)
	{
		if (AIFUnitAIController* const AI = ValidUnits[i]->GetUnitController(); IsValid(AI))
		{
			const FIFFormationSlot& Slot = Slots[SlotIndices[i]];
			AI->ExecuteAttackMoveOrder(Slot.Location, Slot.FacingYaw);
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueAttackMoveOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FVector& Location,
	float FacingYaw,
	EIFTacticalFormationType Formation,
	float Spacing)
{
	FIFFormationPlacementRequest Request;
	Request.AnchorPoint = Location;
	Request.DragEndPoint = Location;
	Request.SquadCentroid = Location;
	Request.FallbackForward = IFSquadInternal::YawToForward2D(FacingYaw);
	Request.FormationType = Formation;
	Request.LateralSpacing = Spacing;
	Request.RankSpacing = Spacing * 1.08f;
	Request.bIsDrag = false;
	Request.bOverrideFacingYaw = true;
	Request.OverrideFacingYaw = FacingYaw;
	return IssueAttackMoveOrder(TeamId, Units, Request);
}

bool UIFSquadCommandSubsystem::IssuePreservedMoveOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FVector& Destination,
	bool bAttackMove,
	EIFTacticalFormationType FallbackFormation,
	float FallbackSpacing)
{
	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	const int32 Count = ValidUnits.Num();
	if (Count == 1)
	{
		AIFUnitCharacter* const Single = ValidUnits[0];
		const FVector Delta = Destination - Single->GetActorLocation();
		const float FacingYaw = (Delta.SizeSquared2D() >= FMath::Square(200.f))
			? Delta.GetSafeNormal2D().Rotation().Yaw
			: (IsValid(Single->GetUnitController()) ? Single->GetUnitController()->GetDesiredFacingYaw() : Single->GetActorRotation().Yaw);
		if (AIFUnitAIController* const AI = Single->GetUnitController(); IsValid(AI))
		{
			if (bAttackMove)
			{
				AI->ExecuteAttackMoveOrder(Destination, FacingYaw);
			}
			else
			{
				AI->ExecuteMoveOrder(Destination, FacingYaw);
			}
		}
		return true;
	}

	// Sample each unit's active AssignedSlot when marching (prevents collapse on rapid re-clicks) or world position when settled.
	TArray<FVector> AnchorPositions;
	AnchorPositions.Reserve(Count);
	FVector SelectionCentroid = FVector::ZeroVector;
	FVector AvgFacingDir = FVector::ZeroVector;
	float SlowestMoveSpeed = TNumericLimits<float>::Max();

	for (AIFUnitCharacter* const Unit : ValidUnits)
	{
		const AIFUnitAIController* const AI = Unit->GetUnitController();
		const FVector RefPos = (IsValid(AI) && AI->IsActivelyMarching())
			? AI->GetAssignedSlot()
			: Unit->GetActorLocation();
		AnchorPositions.Add(RefPos);
		SelectionCentroid += RefPos;

		const float UnitYaw = IsValid(AI) ? AI->GetDesiredFacingYaw() : Unit->GetActorRotation().Yaw;
		AvgFacingDir += IFSquadInternal::YawToForward2D(UnitYaw);
		SlowestMoveSpeed = FMath::Min(SlowestMoveSpeed, Unit->GetDefaultMoveSpeed());
	}

	SelectionCentroid /= static_cast<float>(Count);
	const float CurrentAvgYaw = !AvgFacingDir.IsNearlyZero()
		? AvgFacingDir.GetSafeNormal2D().Rotation().Yaw
		: 0.f;

	// Measure total tactical span (max distance from centroid). Beyond ~1100 cm radius (~2200 cm span), pack cleanly.
	constexpr float MaxCohesiveRadiusCm = 1100.f;
	float MaxDistFromCentroidSq = 0.f;
	for (const FVector& Pos : AnchorPositions)
	{
		MaxDistFromCentroidSq = FMath::Max(MaxDistFromCentroidSq, FVector::DistSquared2D(Pos, SelectionCentroid));
	}

	if (MaxDistFromCentroidSq > FMath::Square(MaxCohesiveRadiusCm))
	{
		const FVector HeadingDelta = Destination - SelectionCentroid;
		const float HeadingYaw = !HeadingDelta.IsNearlyZero()
			? HeadingDelta.GetSafeNormal2D().Rotation().Yaw
			: CurrentAvgYaw;
		return bAttackMove
			? IssueAttackMoveOrder(TeamId, ValidUnits, Destination, HeadingYaw, FallbackFormation, FallbackSpacing)
			: IssueMoveOrder(TeamId, ValidUnits, Destination, HeadingYaw, FallbackFormation, FallbackSpacing);
	}

	// Rotate preserved single-group or multi-group arrangement toward movement heading (skip rotation on < 200 cm micro-nudges).
	const FVector MoveDelta = Destination - SelectionCentroid;
	const bool bApplyRotation = MoveDelta.SizeSquared2D() >= FMath::Square(200.f);
	const float TargetHeadingYaw = bApplyRotation ? MoveDelta.GetSafeNormal2D().Rotation().Yaw : CurrentAvgYaw;
	const float DeltaYaw = bApplyRotation ? FRotator::NormalizeAxis(TargetHeadingYaw - CurrentAvgYaw) : 0.f;
	const FRotator DeltaRot(0.f, DeltaYaw, 0.f);

	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = IsValid(World) ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	FVector NavAnchor = Destination;
	const bool bPreferElevated = Destination.Z >= IFSquadInternal::ElevatedSurfaceZThresholdCm;
	if (IsValid(NavSys))
	{
		FNavLocation ProjectedAnchor;
		if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, Destination, ProjectedAnchor, bPreferElevated))
		{
			NavAnchor = ProjectedAnchor.Location;
		}
	}

	TArray<FIFFormationSlot> PreservedSlots;
	PreservedSlots.Reserve(Count);
	const float CohesiveSpeed = FMath::Clamp(SlowestMoveSpeed, 120.f, 500.f);

	for (int32 i = 0; i < Count; ++i)
	{
		const FVector RelOffset = AnchorPositions[i] - SelectionCentroid;
		const FVector RotatedOffset = DeltaRot.RotateVector(FVector(RelOffset.X, RelOffset.Y, 0.f));
		const FVector RawSlotPos(NavAnchor.X + RotatedOffset.X, NavAnchor.Y + RotatedOffset.Y, NavAnchor.Z);
		const FVector SafePos = IFSquadInternal::ResolveWallSafeNonOverlappingSlot(
			World, NavSys, NavAnchor, RawSlotPos, bPreferElevated, PreservedSlots);

		const AIFUnitAIController* const AI = ValidUnits[i]->GetUnitController();
		const float OldYaw = IsValid(AI) ? AI->GetDesiredFacingYaw() : ValidUnits[i]->GetActorRotation().Yaw;
		const float NewYaw = FRotator::NormalizeAxis(OldYaw + DeltaYaw);

		FIFFormationSlot Slot;
		Slot.Location = SafePos;
		Slot.FacingYaw = NewYaw;
		PreservedSlots.Add(Slot);
	}

	for (int32 i = 0; i < Count; ++i)
	{
		if (AIFUnitAIController* const AI = ValidUnits[i]->GetUnitController(); IsValid(AI))
		{
			if (bAttackMove)
			{
				AI->ExecuteAttackMoveOrder(PreservedSlots[i].Location, PreservedSlots[i].FacingYaw, CohesiveSpeed);
			}
			else
			{
				AI->ExecuteMoveOrder(PreservedSlots[i].Location, PreservedSlots[i].FacingYaw, CohesiveSpeed);
			}
		}
	}

	return true;
}

bool UIFSquadCommandSubsystem::IssueTemplatedFormationOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	const FVector& Destination,
	float FacingYaw,
	const UIFArmyFormationTemplateDataAsset* TemplateAsset,
	EIFArmyFormationArchetype FallbackArchetype,
	bool bAttackMove)
{
	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	TArray<FIFArmyFormationRoleBand> Bands;
	if (IsValid(TemplateAsset) && !TemplateAsset->RoleBands.IsEmpty())
	{
		Bands = TemplateAsset->RoleBands;
	}
	else
	{
		UIFArmyFormationTemplateDataAsset::BuildDefaultBandsForArchetype(FallbackArchetype, Bands);
	}

	UWorld* const World = GetWorld();
	const UNavigationSystemV1* const NavSys = IsValid(World) ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	FVector NavAnchor = Destination;
	const bool bPreferElevated = Destination.Z >= IFSquadInternal::ElevatedSurfaceZThresholdCm;
	if (IsValid(NavSys))
	{
		FNavLocation ProjectedAnchor;
		if (IFSquadInternal::ProjectPointPreservingElevation(*NavSys, Destination, ProjectedAnchor, bPreferElevated))
		{
			NavAnchor = ProjectedAnchor.Location;
		}
	}

	const FVector Forward2D = IFSquadInternal::YawToForward2D(FacingYaw);
	const FVector Right2D = IFSquadInternal::ComputeRightFromForward(Forward2D);

	TArray<FIFFormationSlot> AcceptedSlots;
	AcceptedSlots.Reserve(ValidUnits.Num());

	for (const FIFArmyFormationRoleBand& Band : Bands)
	{
		TArray<AIFUnitCharacter*> BandUnits;
		for (AIFUnitCharacter* const Unit : ValidUnits)
		{
			if (Unit->GetUnitRole() == Band.Role)
			{
				BandUnits.Add(Unit);
			}
		}
		if (BandUnits.IsEmpty())
		{
			continue;
		}

		const int32 Count = BandUnits.Num();
		const int32 MaxCols = FMath::Max(1, Band.MaxColumns);
		const float LatSpace = FMath::Max(Band.LateralSpacingCm, IFSquadInternal::MinSlotSpacingCm);
		const float RankSpace = FMath::Max(Band.RankSpacingCm, IFSquadInternal::MinSlotSpacingCm);

		TArray<FIFFormationSlot> BandSlots;
		BandSlots.Reserve(Count);

		for (int32 idx = 0; idx < Count; ++idx)
		{
			const int32 Row = idx / MaxCols;
			const int32 ColInRow = idx % MaxCols;
			const int32 UnitsInRow = FMath::Min(MaxCols, Count - Row * MaxCols);

			float RightOffset = 0.f;
			if (Band.bSplitWings && UnitsInRow > 1)
			{
				const bool bRightWing = (ColInRow % 2 == 0);
				const int32 WingRank = ColInRow / 2;
				const float Sign = bRightWing ? 1.f : -1.f;
				RightOffset = Sign * (Band.WingCenterGapCm + static_cast<float>(WingRank) * LatSpace);
			}
			else
			{
				const float ColCenter = 0.5f * static_cast<float>(UnitsInRow - 1);
				RightOffset = (static_cast<float>(ColInRow) - ColCenter) * LatSpace;
			}

			const float FwdOffset = Band.ForwardOffsetCm - static_cast<float>(Row) * RankSpace;
			const FVector RawPos = NavAnchor + Forward2D * FwdOffset + Right2D * RightOffset;
			const FVector SafePos = IFSquadInternal::ResolveWallSafeNonOverlappingSlot(
				World, NavSys, NavAnchor, RawPos, bPreferElevated, AcceptedSlots);

			FIFFormationSlot Slot;
			Slot.Location = SafePos;
			Slot.FacingYaw = FacingYaw;
			AcceptedSlots.Add(Slot);
			BandSlots.Add(Slot);
		}

		TArray<int32> SlotIndices;
		AssignUnitsToSlots(BandUnits, BandSlots, NavAnchor, FacingYaw, EIFTacticalFormationType::Line, SlotIndices);

		for (int32 i = 0; i < BandUnits.Num(); ++i)
		{
			if (AIFUnitAIController* const AI = BandUnits[i]->GetUnitController(); IsValid(AI))
			{
				const FIFFormationSlot& Assigned = BandSlots[SlotIndices[i]];
				if (bAttackMove)
				{
					AI->ExecuteAttackMoveOrder(Assigned.Location, Assigned.FacingYaw);
				}
				else
				{
					AI->ExecuteMoveOrder(Assigned.Location, Assigned.FacingYaw);
				}
			}
		}
	}

	return true;
}

bool UIFSquadCommandSubsystem::IssueHoldOrder(FGenericTeamId TeamId, const TArray<AIFUnitCharacter*>& Units)
{
	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	for (AIFUnitCharacter* const Unit : ValidUnits)
	{
		if (AIFUnitAIController* const AI = Unit->GetUnitController(); IsValid(AI))
		{
			AI->ExecuteHoldOrder();
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueFollowOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	AActor* TargetActor,
	EIFTacticalFormationType Formation,
	float Spacing)
{
	if (!IsValid(TargetActor))
	{
		return false;
	}

	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	const float ClampedSpacing = FMath::Max(Spacing, IFSquadInternal::MinSlotSpacingCm);
	TArray<FVector2D> LocalOffsets;
	IFSquadInternal::BuildRawFollowOffsets(ValidUnits.Num(), Formation, ClampedSpacing, LocalOffsets);

	// Keep follow slots trailing behind the leader so units escort rather than walk in front.
	const float FollowBackOffsetCm = ClampedSpacing * 1.8f;
	for (int32 i = 0; i < ValidUnits.Num(); ++i)
	{
		if (AIFUnitAIController* const AI = ValidUnits[i]->GetUnitController(); IsValid(AI))
		{
			const FVector LocalOffset(LocalOffsets[i].X - FollowBackOffsetCm, LocalOffsets[i].Y, 0.f);
			AI->ExecuteFollowOrder(TargetActor, LocalOffset);
		}
	}
	return true;
}

bool UIFSquadCommandSubsystem::IssueAttackTargetOrder(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	AActor* TargetActor)
{
	if (!UIFCombatantRegistrySubsystem::IsValidHostileTarget(TeamId, TargetActor))
	{
		return false;
	}

	TArray<AIFUnitCharacter*> ValidUnits;
	GatherValidTeamUnits(TeamId, Units, ValidUnits);
	if (ValidUnits.IsEmpty())
	{
		return false;
	}

	// If targeting a hostile character and we have multiple units, spread across the local enemy cluster.
	const UWorld* const World = GetWorld();
	const UIFCombatantRegistrySubsystem* const Registry = IsValid(World) ? World->GetSubsystem<UIFCombatantRegistrySubsystem>() : nullptr;
	if (Cast<AIFBaseCharacter>(TargetActor) != nullptr && ValidUnits.Num() > 1 && IsValid(Registry))
	{
		TArray<AIFBaseCharacter*> ClusterHostiles;
		Registry->FindHostileCharactersInRadius(
			TargetActor->GetActorLocation(),
			IFSquadInternal::ClusterSpreadRadiusCm,
			TeamId,
			ClusterHostiles);

		if (ClusterHostiles.Num() > 1)
		{
			TArray<int32> TargetLoad;
			TargetLoad.Init(0, ClusterHostiles.Num());

			// Find clicked target index so it receives priority on the closest attackers.
			int32 PrimaryIdx = ClusterHostiles.IndexOfByKey(Cast<AIFBaseCharacter>(TargetActor));
			if (PrimaryIdx == INDEX_NONE)
			{
				PrimaryIdx = 0;
			}

			for (AIFUnitCharacter* const Unit : ValidUnits)
			{
				const FVector UnitLoc = Unit->GetActorLocation();
				int32 BestIdx = PrimaryIdx;
				float BestScore = TNumericLimits<float>::Max();

				for (int32 c = 0; c < ClusterHostiles.Num(); ++c)
				{
					const float Dist = FVector::Dist2D(UnitLoc, ClusterHostiles[c]->GetActorLocation());
					const float PriorityBias = (c == PrimaryIdx) ? -80.f : 0.f;
					const float Score = Dist + static_cast<float>(TargetLoad[c]) * IFSquadInternal::ClusterTargetLoadPenaltyCm + PriorityBias;
					if (Score < BestScore)
					{
						BestScore = Score;
						BestIdx = c;
					}
				}

				TargetLoad[BestIdx]++;
				if (AIFUnitAIController* const AI = Unit->GetUnitController(); IsValid(AI))
				{
					AI->ExecuteAttackTargetOrder(ClusterHostiles[BestIdx]);
				}
			}
			return true;
		}
	}

	for (AIFUnitCharacter* const Unit : ValidUnits)
	{
		if (AIFUnitAIController* const AI = Unit->GetUnitController(); IsValid(AI))
		{
			AI->ExecuteAttackTargetOrder(TargetActor);
		}
	}
	return true;
}

void UIFSquadCommandSubsystem::GatherValidTeamUnits(
	FGenericTeamId TeamId,
	const TArray<AIFUnitCharacter*>& Units,
	TArray<AIFUnitCharacter*>& OutUnits)
{
	OutUnits.Reset();
	OutUnits.Reserve(Units.Num());
	for (AIFUnitCharacter* const Unit : Units)
	{
		if (IsValid(Unit) && Unit->IsAlive() && Unit->GetGenericTeamId() == TeamId)
		{
			OutUnits.AddUnique(Unit);
		}
	}
}

void UIFSquadCommandSubsystem::AssignUnitsToSlots(
	const TArray<AIFUnitCharacter*>& Units,
	const TArray<FIFFormationSlot>& Slots,
	const FVector& Center,
	float FacingYaw,
	EIFTacticalFormationType Formation,
	TArray<int32>& OutSlotIndicesForUnits)
{
	const int32 Count = Units.Num();
	OutSlotIndicesForUnits.SetNum(Count);
	if (Count <= 0 || Slots.Num() < Count)
	{
		return;
	}

	if (Count == 1)
	{
		OutSlotIndicesForUnits[0] = 0;
		return;
	}

	if (Count <= IFSquadInternal::MaxHungarianUnits)
	{
		IFSquadInternal::SolveHungarianAssignment(Units, Slots, OutSlotIndicesForUnits);
		return;
	}

	// Fast rank-slice fallback for very large formations (> 64 units).
	TArray<int32> UnitOrder;
	TArray<int32> SlotOrder;
	UnitOrder.SetNumUninitialized(Count);
	SlotOrder.SetNumUninitialized(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		UnitOrder[i] = i;
		SlotOrder[i] = i;
	}

	FVector UnitCentroid = FVector::ZeroVector;
	for (const AIFUnitCharacter* const Unit : Units)
	{
		UnitCentroid += Unit->GetActorLocation();
	}
	UnitCentroid /= static_cast<float>(Count);

	if (Formation == EIFTacticalFormationType::Circle)
	{
		Algo::Sort(UnitOrder, [&Units, &UnitCentroid](int32 A, int32 B)
		{
			const FVector DA = Units[A]->GetActorLocation() - UnitCentroid;
			const FVector DB = Units[B]->GetActorLocation() - UnitCentroid;
			return FMath::Atan2(DA.Y, DA.X) < FMath::Atan2(DB.Y, DB.X);
		});
		Algo::Sort(SlotOrder, [&Slots, &Center](int32 A, int32 B)
		{
			const FVector DA = Slots[A].Location - Center;
			const FVector DB = Slots[B].Location - Center;
			return FMath::Atan2(DA.Y, DA.X) < FMath::Atan2(DB.Y, DB.X);
		});

		for (int32 i = 0; i < Count; ++i)
		{
			OutSlotIndicesForUnits[UnitOrder[i]] = SlotOrder[i];
		}
		return;
	}

	const FVector Forward2D = IFSquadInternal::YawToForward2D(FacingYaw);
	const FVector Right2D = IFSquadInternal::ComputeRightFromForward(Forward2D);

	Algo::Sort(SlotOrder, [&Slots, &Center, &Forward2D, &Right2D](int32 A, int32 B)
	{
		const float FwdA = FVector::DotProduct(Slots[A].Location - Center, Forward2D);
		const float FwdB = FVector::DotProduct(Slots[B].Location - Center, Forward2D);
		if (!FMath::IsNearlyEqual(FwdA, FwdB, 10.f))
		{
			return FwdA > FwdB;
		}
		return FVector::DotProduct(Slots[A].Location - Center, Right2D) < FVector::DotProduct(Slots[B].Location - Center, Right2D);
	});

	Algo::Sort(UnitOrder, [&Units, &UnitCentroid, &Forward2D](int32 A, int32 B)
	{
		const float FwdA = FVector::DotProduct(Units[A]->GetActorLocation() - UnitCentroid, Forward2D);
		const float FwdB = FVector::DotProduct(Units[B]->GetActorLocation() - UnitCentroid, Forward2D);
		return FwdA > FwdB;
	});

	int32 SliceStart = 0;
	while (SliceStart < Count)
	{
		const float RowFwd = FVector::DotProduct(Slots[SlotOrder[SliceStart]].Location - Center, Forward2D);
		int32 SliceEnd = SliceStart + 1;
		while (SliceEnd < Count
			&& FMath::IsNearlyEqual(FVector::DotProduct(Slots[SlotOrder[SliceEnd]].Location - Center, Forward2D), RowFwd, 10.f))
		{
			++SliceEnd;
		}

		const int32 SliceLen = SliceEnd - SliceStart;
		if (SliceLen > 1)
		{
			TArrayView<int32> UnitSlice(&UnitOrder[SliceStart], SliceLen);
			Algo::Sort(UnitSlice, [&Units, &UnitCentroid, &Right2D](int32 A, int32 B)
			{
				return FVector::DotProduct(Units[A]->GetActorLocation() - UnitCentroid, Right2D)
					< FVector::DotProduct(Units[B]->GetActorLocation() - UnitCentroid, Right2D);
			});
		}

		for (int32 k = SliceStart; k < SliceEnd; ++k)
		{
			OutSlotIndicesForUnits[UnitOrder[k]] = SlotOrder[k];
		}
		SliceStart = SliceEnd;
	}
}
