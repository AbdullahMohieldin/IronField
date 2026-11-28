#include "Castle/IFStructureBounds.h"

#include "Castle/IFStructureDataAsset.h"
#include "Components/BoxComponent.h"

namespace IFStructureBounds
{
	void ComputeWorldCollisionBoxes(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldCollisionBox>& OutBoxes)
	{
		OutBoxes.Reset();
		if (!IsValid(Data))
		{
			return;
		}

		const FTransform ActorXf(FRotator(0.f, YawDeg, 0.f), Location);

		if (Data->CollisionBoxes.IsEmpty())
		{
			const FVector Ext = Data->FootprintExtent;
			FIFWorldCollisionBox Box;
			Box.WorldCenter = Location + FVector(0.f, 0.f, Ext.Z);
			Box.HalfExtent = Ext;
			Box.WorldRotation = FRotator(0.f, YawDeg, 0.f);
			Box.WorldMinZ = Location.Z;
			Box.WorldMaxZ = Location.Z + Ext.Z * 2.f;
			Box.Role = EIFCollisionRole::SolidUnwalkable;
			OutBoxes.Add(Box);
			return;
		}

		OutBoxes.Reserve(Data->CollisionBoxes.Num());
		for (const FIFCollisionBox& LocalBox : Data->CollisionBoxes)
		{
			const FTransform LocalXf(LocalBox.LocalRotation, LocalBox.LocalCenter);
			const FTransform WorldXf = LocalXf * ActorXf;

			FIFWorldCollisionBox WorldBox;
			WorldBox.WorldCenter = WorldXf.GetLocation();
			WorldBox.HalfExtent = LocalBox.HalfExtent;
			WorldBox.WorldRotation = WorldXf.GetRotation().Rotator();
			WorldBox.Role = LocalBox.Role;

			const FMatrix RotMat = WorldXf.GetRotation().ToMatrix();
			const float HalfWorldZ =
				FMath::Abs(RotMat.GetScaledAxis(EAxis::X).Z) * LocalBox.HalfExtent.X +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).Z) * LocalBox.HalfExtent.Y +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).Z) * LocalBox.HalfExtent.Z;
			WorldBox.WorldMinZ = WorldBox.WorldCenter.Z - HalfWorldZ;
			WorldBox.WorldMaxZ = WorldBox.WorldCenter.Z + HalfWorldZ;

			OutBoxes.Add(WorldBox);
		}
	}

	void ComputeWorldConnectors(
		const UIFStructureDataAsset* Data,
		const FVector& Location,
		float YawDeg,
		TArray<FIFWorldConnector>& OutWorldConnectors)
	{
		OutWorldConnectors.Reset();
		if (!IsValid(Data) || Data->Connectors.IsEmpty())
		{
			return;
		}

		const float Rad = FMath::DegreesToRadians(YawDeg);
		const float CosA = FMath::Cos(Rad);
		const float SinA = FMath::Sin(Rad);

		OutWorldConnectors.Reserve(Data->Connectors.Num());
		for (const FIFModularConnector& LocalConn : Data->Connectors)
		{
			FIFWorldConnector WorldConn;
			WorldConn.Channel = LocalConn.Channel;
			WorldConn.WorldPosition.X = Location.X + (LocalConn.LocalPosition.X * CosA - LocalConn.LocalPosition.Y * SinA);
			WorldConn.WorldPosition.Y = Location.Y + (LocalConn.LocalPosition.X * SinA + LocalConn.LocalPosition.Y * CosA);

			const FVector2D Dir = LocalConn.LocalOutwardNormal.GetSafeNormal();
			WorldConn.WorldOutwardNormal.X = Dir.X * CosA - Dir.Y * SinA;
			WorldConn.WorldOutwardNormal.Y = Dir.X * SinA + Dir.Y * CosA;
			WorldConn.WorldOutwardNormal = WorldConn.WorldOutwardNormal.GetSafeNormal();

			OutWorldConnectors.Add(WorldConn);
		}
	}

	FVector ProjectOntoBox3D(const UBoxComponent* Box, const FVector& FromLocation)
	{
		if (!IsValid(Box))
		{
			return FromLocation;
		}

		const FTransform BoxTransform = Box->GetComponentTransform();
		const FVector LocalPoint = BoxTransform.InverseTransformPosition(FromLocation);
		const FVector Extent = Box->GetUnscaledBoxExtent();
		const FVector ClampedLocal(
			FMath::Clamp(LocalPoint.X, -Extent.X, Extent.X),
			FMath::Clamp(LocalPoint.Y, -Extent.Y, Extent.Y),
			FMath::Clamp(LocalPoint.Z, -Extent.Z, Extent.Z));
		return BoxTransform.TransformPosition(ClampedLocal);
	}

	FVector FindClosestSurfacePoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UBoxComponent* FallbackBox,
		const FVector& ActorLocation,
		const FVector& FromLocation)
	{
		if (!FootprintBoxes.IsEmpty())
		{
			auto FindClosestAmong = [&](bool bGroundReachableOnly, FVector& OutPoint) -> bool
			{
				bool bHasAny = false;
				float BestDistSq = MAX_flt;
				for (const UBoxComponent* const Box : FootprintBoxes)
				{
					if (!IsValid(Box))
					{
						continue;
					}
					const FVector Extent = Box->GetUnscaledBoxExtent();
					if (bGroundReachableOnly && (Box->GetRelativeLocation().Z - Extent.Z) >= 180.f)
					{
						continue;
					}

					const FVector WorldSurface = ProjectOntoBox3D(Box, FromLocation);
					const float DistSq = FVector::DistSquared(FromLocation, WorldSurface);
					if (!bHasAny || DistSq < BestDistSq)
					{
						bHasAny = true;
						BestDistSq = DistSq;
						OutPoint = WorldSurface;
					}
				}
				return bHasAny;
			};

			FVector BestPoint = ActorLocation;
			if (FindClosestAmong(true, BestPoint) || FindClosestAmong(false, BestPoint))
			{
				return BestPoint;
			}
		}

		if (!IsValid(FallbackBox))
		{
			return ActorLocation;
		}

		return ProjectOntoBox3D(FallbackBox, FromLocation);
	}

	FVector ComputeSpreadCombatApproachPoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UBoxComponent* FallbackBox,
		const FVector& ActorLocation,
		const FVector& FootprintExtent,
		const FVector& FromLocation,
		float CapsuleRadius,
		float LateralOffset)
	{
		const UBoxComponent* BestBox = nullptr;
		if (!FootprintBoxes.IsEmpty())
		{
			auto FindBestBox = [&](bool bGroundReachableOnly) -> const UBoxComponent*
			{
				const UBoxComponent* Closest = nullptr;
				float BestDistSq = MAX_flt;
				for (const UBoxComponent* const Box : FootprintBoxes)
				{
					if (!IsValid(Box))
					{
						continue;
					}
					const FVector Extent = Box->GetUnscaledBoxExtent();
					if (bGroundReachableOnly && (Box->GetRelativeLocation().Z - Extent.Z) >= 180.f)
					{
						continue;
					}

					const FVector WorldSurface = ProjectOntoBox3D(Box, FromLocation);
					const float DistSq = FVector::DistSquared(FromLocation, WorldSurface);
					if (!Closest || DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						Closest = Box;
					}
				}
				return Closest;
			};

			BestBox = FindBestBox(true);
			if (!BestBox)
			{
				BestBox = FindBestBox(false);
			}
		}

		if (!BestBox)
		{
			BestBox = FallbackBox;
		}

		if (!IsValid(BestBox))
		{
			return ActorLocation;
		}

		const FVector Extent = BestBox->GetUnscaledBoxExtent();
		const bool bIsElevatedBox = (BestBox->GetRelativeLocation().Z - Extent.Z) >= 180.f;

		// Multi-box radial footprints (e.g., GuardTower octagon) have narrow faces that clamp attackers onto one corner;
		// spread around the outer perimeter circle instead.
		if (FootprintBoxes.Num() > 1 && !bIsElevatedBox && Extent.Y < CapsuleRadius * 2.5f)
		{
			const float BaseRadius = FMath::Max(FootprintExtent.X, FootprintExtent.Y);
			const float StandOffRadius = BaseRadius + CapsuleRadius + 10.f;
			const FVector ToAttacker = (FromLocation - ActorLocation).GetSafeNormal2D();
			const float BaseAngle = ToAttacker.IsNearlyZero() ? 0.f : FMath::Atan2(ToAttacker.Y, ToAttacker.X);
			const float AngularOffset = (StandOffRadius > 1.f) ? (LateralOffset / StandOffRadius) : 0.f;
			const float TargetAngle = BaseAngle + AngularOffset;
			return FVector(
				ActorLocation.X + FMath::Cos(TargetAngle) * StandOffRadius,
				ActorLocation.Y + FMath::Sin(TargetAngle) * StandOffRadius,
				ActorLocation.Z);
		}

		const FTransform BoxTransform = BestBox->GetComponentTransform();
		const FVector LocalPoint = BoxTransform.InverseTransformPosition(FromLocation);

		FVector ClampedLocal(
			FMath::Clamp(LocalPoint.X, -Extent.X, Extent.X),
			FMath::Clamp(LocalPoint.Y, -Extent.Y, Extent.Y),
			bIsElevatedBox ? FMath::Clamp(LocalPoint.Z, -Extent.Z, Extent.Z) : 0.f);

		const float DistToXFace = FMath::Abs(Extent.X - FMath::Abs(LocalPoint.X));
		const float DistToYFace = FMath::Abs(Extent.Y - FMath::Abs(LocalPoint.Y));
		if (DistToXFace <= DistToYFace)
		{
			const float MaxSpreadY = FMath::Max(0.f, Extent.Y - CapsuleRadius);
			ClampedLocal.Y = FMath::Clamp(ClampedLocal.Y + LateralOffset, -MaxSpreadY, MaxSpreadY);
		}
		else
		{
			const float MaxSpreadX = FMath::Max(0.f, Extent.X - CapsuleRadius);
			ClampedLocal.X = FMath::Clamp(ClampedLocal.X + LateralOffset, -MaxSpreadX, MaxSpreadX);
		}

		FVector SurfacePoint = BoxTransform.TransformPosition(ClampedLocal);
		if (!bIsElevatedBox)
		{
			SurfacePoint.Z = ActorLocation.Z;
		}
		const FVector OutwardDir = (FromLocation - SurfacePoint).GetSafeNormal2D();
		if (OutwardDir.IsNearlyZero())
		{
			return SurfacePoint;
		}
		return SurfacePoint + OutwardDir * (CapsuleRadius + 10.f);
	}
}
