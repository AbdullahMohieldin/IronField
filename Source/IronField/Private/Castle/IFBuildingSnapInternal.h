#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/PrimitiveComponent.h"
#include "Economy/IFEconomySubsystem.h"
#include "Engine/World.h"

namespace IFBuildingSnapInternal
{
	inline constexpr float SnapHysteresisCm = 25.f;
	inline constexpr float MaxSnappedGroundDeltaCm = 80.f;
	inline constexpr float MaxWalkableDeckDeltaCm = 35.f;
	inline constexpr float ObstacleGroundLiftCm = 25.f;
	inline constexpr float ConnectorOccupancyProbeCm = 35.f;
	inline constexpr float DefaultBoxXYInsetCm = 3.0f;
	inline constexpr float DefaultBoxZToleranceCm = 2.0f;

	inline FVector2D Fwd2D(float YawDeg)
	{
		const float Rad = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
	}

	inline FVector2D Rotate2D(const FVector2D& V, float YawDeg)
	{
		const float Rad = FMath::DegreesToRadians(YawDeg);
		const float C = FMath::Cos(Rad);
		const float S = FMath::Sin(Rad);
		return FVector2D(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}

	inline bool HasWalkableSurfaceBox(const UIFStructureDataAsset* Data)
	{
		if (!IsValid(Data))
		{
			return false;
		}
		const FIFStructureBlueprintLayout& Layout = IFStructureBounds::GetBlueprintLayout(Data);
		for (const FIFCollisionBox& Box : Layout.LocalCollisionBoxes)
		{
			if (Box.Role == EIFCollisionRole::WalkableDeck || Box.Role == EIFCollisionRole::WalkableRamp)
			{
				return true;
			}
		}
		return false;
	}

	inline float EstimateFootprintRadius2D(const UIFStructureDataAsset* Data)
	{
		if (!IsValid(Data))
		{
			return 220.f;
		}
		const FIFStructureBlueprintLayout& Layout = IFStructureBounds::GetBlueprintLayout(Data);
		float MaxRadius = FVector2D(Layout.FootprintExtent.X, Layout.FootprintExtent.Y).Size();
		for (const FIFCollisionBox& Box : Layout.LocalCollisionBoxes)
		{
			const float BoxReach = FVector2D(Box.LocalCenter.X, Box.LocalCenter.Y).Size()
				+ FVector2D(Box.HalfExtent.X, Box.HalfExtent.Y).Size();
			MaxRadius = FMath::Max(MaxRadius, BoxReach);
		}
		return MaxRadius;
	}

	inline bool DoesOrientedBox2DOverlap(
		const FVector2D& CenterA,
		const FVector2D& HalfA,
		float YawA,
		const FVector2D& CenterB,
		const FVector2D& HalfB,
		float YawB)
	{
		const FVector2D AxisAX = Fwd2D(YawA);
		const FVector2D AxisAY(-AxisAX.Y, AxisAX.X);
		const FVector2D AxisBX = Fwd2D(YawB);
		const FVector2D AxisBY(-AxisBX.Y, AxisBX.X);

		const FVector2D Delta = CenterB - CenterA;
		const FVector2D Axes[4] = { AxisAX, AxisAY, AxisBX, AxisBY };

		for (const FVector2D& Axis : Axes)
		{
			const float Dist = FMath::Abs(FVector2D::DotProduct(Delta, Axis));
			const float ProjA = HalfA.X * FMath::Abs(FVector2D::DotProduct(AxisAX, Axis))
				+ HalfA.Y * FMath::Abs(FVector2D::DotProduct(AxisAY, Axis));
			const float ProjB = HalfB.X * FMath::Abs(FVector2D::DotProduct(AxisBX, Axis))
				+ HalfB.Y * FMath::Abs(FVector2D::DotProduct(AxisBY, Axis));
			if (Dist >= ProjA + ProjB)
			{
				return false;
			}
		}

		return true;
	}

	inline bool DoesWorldBoxOverlap(
		const FIFWorldCollisionBox& A,
		const FIFWorldCollisionBox& B,
		float XYInsetCm = DefaultBoxXYInsetCm,
		float ZToleranceCm = DefaultBoxZToleranceCm)
	{
		if (A.WorldMaxZ <= B.WorldMinZ + ZToleranceCm || B.WorldMaxZ <= A.WorldMinZ + ZToleranceCm)
		{
			return false;
		}

		// Inset both boxes so flush-snapped wall/bastion/gate seams never self-reject.
		const FVector2D HalfA(FMath::Max(4.f, A.HalfExtent.X - XYInsetCm), FMath::Max(4.f, A.HalfExtent.Y - XYInsetCm));
		const FVector2D HalfB(FMath::Max(4.f, B.HalfExtent.X - XYInsetCm), FMath::Max(4.f, B.HalfExtent.Y - XYInsetCm));

		return DoesOrientedBox2DOverlap(
			FVector2D(A.WorldCenter),
			HalfA,
			A.WorldRotation.Yaw,
			FVector2D(B.WorldCenter),
			HalfB,
			B.WorldRotation.Yaw);
	}

	inline bool DoesWorldBoxOverlap2D(
		const FIFWorldCollisionBox& A,
		const FIFWorldCollisionBox& B,
		float XYInsetCm = DefaultBoxXYInsetCm)
	{
		// Inset both boxes so flush-snapped wall/bastion/gate/stair seams never self-reject,
		// while rejecting any horizontal footprint overlap regardless of Z (prevents roof stacking).
		const FVector2D HalfA(FMath::Max(4.f, A.HalfExtent.X - XYInsetCm), FMath::Max(4.f, A.HalfExtent.Y - XYInsetCm));
		const FVector2D HalfB(FMath::Max(4.f, B.HalfExtent.X - XYInsetCm), FMath::Max(4.f, B.HalfExtent.Y - XYInsetCm));

		return DoesOrientedBox2DOverlap(
			FVector2D(A.WorldCenter),
			HalfA,
			A.WorldRotation.Yaw,
			FVector2D(B.WorldCenter),
			HalfB,
			B.WorldRotation.Yaw);
	}

	inline bool IsPointInsideAnyBox2D(const FVector2D& Point, const TArray<FIFWorldCollisionBox>& Boxes)
	{
		for (const FIFWorldCollisionBox& Box : Boxes)
		{
			const FVector2D Half(Box.HalfExtent.X, Box.HalfExtent.Y);
			if (DoesOrientedBox2DOverlap(Point, FVector2D(4.f, 4.f), 0.f, FVector2D(Box.WorldCenter), Half, Box.WorldRotation.Yaw))
			{
				return true;
			}
		}
		return false;
	}

	inline bool TraceBuildGround(
		const UWorld* World,
		const FVector& TraceStart,
		const FVector& TraceEnd,
		FName QueryStatName,
		const AActor* IgnoreActorA,
		const AActor* IgnoreActorB,
		FHitResult& OutHit)
	{
		if (!IsValid(World))
		{
			return false;
		}

		FCollisionObjectQueryParams GroundParams;
		GroundParams.AddObjectTypesToQuery(ECC_WorldStatic);

		FCollisionQueryParams QueryParams(QueryStatName, false);
		if (IsValid(IgnoreActorA))
		{
			QueryParams.AddIgnoredActor(IgnoreActorA);
		}
		if (IsValid(IgnoreActorB))
		{
			QueryParams.AddIgnoredActor(IgnoreActorB);
		}

		TArray<FHitResult> GroundHits;
		if (!World->LineTraceMultiByObjectType(GroundHits, TraceStart, TraceEnd, GroundParams, QueryParams))
		{
			return false;
		}

		for (const FHitResult& Hit : GroundHits)
		{
			const AActor* const HitActor = Hit.GetActor();
			const UPrimitiveComponent* const HitComp = Hit.GetComponent();
			if (Hit.bBlockingHit
				&& (!IsValid(HitActor) || !HitActor->IsA<AIFStructure>())
				&& (!IsValid(HitComp) || !HitComp->ComponentHasTag(TEXT("IF_TacticalSeeThrough"))))
			{
				OutHit = Hit;
				return true;
			}
		}
		return false;
	}

	inline bool TryResolveEconomyStructureResource(EIFStructureType StructureType, EIFResourceType& OutResourceType)
	{
		if (StructureType == EIFStructureType::GoldMine)
		{
			OutResourceType = EIFResourceType::Supplies;
			return true;
		}
		if (StructureType == EIFStructureType::PowerExtractor)
		{
			OutResourceType = EIFResourceType::Power;
			return true;
		}
		if (StructureType == EIFStructureType::Farm)
		{
			OutResourceType = EIFResourceType::Food;
			return true;
		}
		return false;
	}

	inline FIFResourceBundle ComputeWallToGateSwapNetCost(
		const UIFEconomySubsystem* Economy,
		const UIFStructureDataAsset* StructureData,
		const FIFSnapResult& SnapResult,
		FGenericTeamId BuilderTeamId,
		const FIFResourceBundle& BaseCost,
		AIFStructure** OutSwappedWall = nullptr)
	{
		if (OutSwappedWall)
		{
			*OutSwappedWall = nullptr;
		}
		if (!IsValid(Economy) || !IsValid(StructureData)
			|| !SnapResult.bWallToGateSwap || StructureData->StructureType != EIFStructureType::Gate)
		{
			return BaseCost;
		}

		AIFStructure* const SwappedWall = SnapResult.SwappedWallStructure.Get();
		if (!IsValid(SwappedWall) || !SwappedWall->IsStructureAlive()
			|| SwappedWall->GetStructureType() != EIFStructureType::WallSegment
			|| SwappedWall->GetGenericTeamId() != BuilderTeamId)
		{
			return BaseCost;
		}

		if (OutSwappedWall)
		{
			*OutSwappedWall = SwappedWall;
		}

		const FIFResourceBundle WallCost = Economy->ResolveStructureCost(
			SwappedWall->GetStructureType(), SwappedWall->GetStructureData());
		FIFResourceBundle NetCost = BaseCost;
		NetCost.Supplies = FMath::Max(0, BaseCost.Supplies - WallCost.Supplies);
		NetCost.Power = FMath::Max(0, BaseCost.Power - WallCost.Power);
		return NetCost;
	}

	bool ValidatePlacementInternal(
		const FIFPlacementValidationContext& Context,
		TArrayView<const AIFStructure* const> AllAliveStructures,
		FIFSnapSolverScratch& Scratch,
		AIFTerritory*& OutTerritory,
		EIFPlacementInvalidReason& OutReason);
}
