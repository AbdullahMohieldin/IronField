#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingSnapSolver.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"

namespace IFBuildingSnapInternal
{
	inline constexpr float SnapHysteresisCm = 12.f;
	inline constexpr float MaxSnappedGroundDeltaCm = 80.f;
	inline constexpr float ObstacleGroundLiftCm = 25.f;
	inline constexpr float ConnectorOccupancyProbeCm = 35.f;
	inline constexpr float WalkwayTangentialSlackCm = 60.f;
	inline constexpr float ElevatedDeckMinZCm = 180.f;
	inline constexpr float ElevatedFlagClearanceZCm = 220.f;
	inline constexpr float DefaultBoxXYInsetCm = 3.0f;
	inline constexpr float DefaultBoxZToleranceCm = 2.0f;
	inline constexpr float WallMiterDistCm = 150.f;
	inline constexpr float CornerArcInnerYawOffsetDeg = 45.f;
	inline constexpr float CornerArcOuterYawOffsetDeg = -135.f;
	inline constexpr float CornerArcWalkwayYawOffsetDeg = 135.f;

	// SM_Wall_Corner90 curves 90 deg from -X to +Y around its local arc center, so (+sqrt(2)/2, -sqrt(2)/2) is the outward bisector.
	inline const FVector2D CornerArcMidRadialLocal(0.70710678f, -0.70710678f);

	struct FStraightWallBasis
	{
		FVector2D Anchor = FVector2D::ZeroVector;
		float SurfYaw = 0.f;
		FVector2D Forward = FVector2D(1.f, 0.f);
		FVector2D Right = FVector2D(0.f, 1.f);
	};

	inline FVector2D Fwd2D(float YawDeg)
	{
		const float Rad = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
	}

	inline FVector2D Right2D(float YawDeg)
	{
		const float Rad = FMath::DegreesToRadians(YawDeg);
		return FVector2D(-FMath::Sin(Rad), FMath::Cos(Rad));
	}

	inline FVector2D Rotate2D(const FVector2D& V, float YawDeg)
	{
		const float Rad = FMath::DegreesToRadians(YawDeg);
		const float C = FMath::Cos(Rad);
		const float S = FMath::Sin(Rad);
		return FVector2D(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}

	inline FStraightWallBasis ComputeStraightWallBasis(
		const FVector2D& HostLoc2D,
		float HostYaw,
		const FIFLateralMountSurface& Surf)
	{
		FStraightWallBasis Basis;
		Basis.Anchor = HostLoc2D + Rotate2D(Surf.LocalCenter, HostYaw);
		Basis.SurfYaw = FRotator::NormalizeAxis(HostYaw + Surf.LocalTangentYaw);
		Basis.Forward = Fwd2D(Basis.SurfYaw);
		Basis.Right = Right2D(Basis.SurfYaw);
		return Basis;
	}

	inline FVector2D ComputeCornerArcMidRadial(float HostYaw)
	{
		return Rotate2D(CornerArcMidRadialLocal, HostYaw);
	}

	inline float EstimateFootprintRadius2D(const UIFStructureDataAsset* Data)
	{
		if (!IsValid(Data))
		{
			return 220.f;
		}
		float MaxRadius = FVector2D(Data->FootprintExtent.X, Data->FootprintExtent.Y).Size();
		for (const FIFCollisionBox& Box : Data->CollisionBoxes)
		{
			const float PitchRad = FMath::DegreesToRadians(Box.LocalRotation.Pitch);
			const float EffX = FMath::Abs(FMath::Cos(PitchRad)) * Box.HalfExtent.X
				+ FMath::Abs(FMath::Sin(PitchRad)) * Box.HalfExtent.Z;
			const float BoxReach = FVector2D(Box.LocalCenter.X, Box.LocalCenter.Y).Size()
				+ FVector2D(EffX, Box.HalfExtent.Y).Size();
			MaxRadius = FMath::Max(MaxRadius, BoxReach);
		}
		return MaxRadius;
	}

	inline float GetLargestWalkableDeckHalfExtentX(const UIFStructureDataAsset* Data)
	{
		if (!IsValid(Data))
		{
			return 120.f;
		}
		float BestHalfX = -1.f;
		for (const FIFCollisionBox& Box : Data->CollisionBoxes)
		{
			if (Box.Role == EIFCollisionRole::WalkableDeck && Box.HalfExtent.X > BestHalfX)
			{
				BestHalfX = Box.HalfExtent.X;
			}
		}
		return (BestHalfX > 0.f) ? BestHalfX : Data->FootprintExtent.X;
	}

	inline FVector2D GetEffectiveHorizontalHalfExtent(const FIFWorldCollisionBox& Box)
	{
		const float PitchRad = FMath::DegreesToRadians(Box.WorldRotation.Pitch);
		const float EffX = FMath::Abs(FMath::Cos(PitchRad)) * Box.HalfExtent.X
			+ FMath::Abs(FMath::Sin(PitchRad)) * Box.HalfExtent.Z;
		return FVector2D(EffX, Box.HalfExtent.Y);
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

		const FVector2D EffA = GetEffectiveHorizontalHalfExtent(A);
		const FVector2D EffB = GetEffectiveHorizontalHalfExtent(B);

		// Inset both boxes so flush-snapped walls and slightly thicker gate pillars do not self-reject on seams.
		const FVector2D HalfA(FMath::Max(4.f, EffA.X - XYInsetCm), FMath::Max(4.f, EffA.Y - XYInsetCm));
		const FVector2D HalfB(FMath::Max(4.f, EffB.X - XYInsetCm), FMath::Max(4.f, EffB.Y - XYInsetCm));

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
			const FVector2D Half = GetEffectiveHorizontalHalfExtent(Box);
			if (DoesOrientedBox2DOverlap(Point, FVector2D(4.f, 4.f), 0.f, FVector2D(Box.WorldCenter), Half, Box.WorldRotation.Yaw))
			{
				return true;
			}
		}
		return false;
	}

	inline void ComputeCornerArcWalkwayPose(
		const FVector2D& WorldArcCenter,
		const FVector2D& MidRadial,
		float HostYaw,
		float HostZ,
		const FIFLateralMountSurface& Surf,
		float WalkwayDepthHalfExtent,
		bool bInnerSide,
		FVector& OutLocation,
		float& OutYawDegrees)
	{
		if (bInnerSide)
		{
			const FVector2D CandPos2D = WorldArcCenter + MidRadial * (Surf.InnerWalkwayBackRadius - WalkwayDepthHalfExtent);
			OutLocation = FVector(CandPos2D.X, CandPos2D.Y, HostZ);
			OutYawDegrees = FRotator::NormalizeAxis(HostYaw + CornerArcInnerYawOffsetDeg);
		}
		else
		{
			const FVector2D CandPos2D = WorldArcCenter + MidRadial * (Surf.OuterWalkwayBackRadius + WalkwayDepthHalfExtent);
			OutLocation = FVector(CandPos2D.X, CandPos2D.Y, HostZ);
			OutYawDegrees = FRotator::NormalizeAxis(HostYaw + CornerArcOuterYawOffsetDeg);
		}
	}

	bool ValidatePlacementInternal(
		const FIFPlacementValidationContext& Context,
		TArrayView<const AIFStructure* const> AllAliveStructures,
		FIFSnapSolverScratch& Scratch,
		AIFTerritory*& OutTerritory,
		EIFPlacementInvalidReason& OutReason);
}
