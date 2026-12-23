#include "Castle/IFStructureBounds.h"

#include "Castle/IFSnapConnectorComponent.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"

namespace IFStructureBounds
{
	namespace
	{
		const FName TagGateDoorway(TEXT("GateDoorway"));
		const FName TagWalkableDeck(TEXT("WalkableDeck"));
		const FName TagWalkableRamp(TEXT("WalkableRamp"));
		const FName NameInteractionBox(TEXT("InteractionBox"));
		const FName NameSelectionRing(TEXT("SelectionRing"));

		TMap<TWeakObjectPtr<const UClass>, FIFStructureBlueprintLayout> GBlueprintLayoutCache;

#if WITH_EDITOR
		bool bEditorCacheDelegatesRegistered = false;

		void EnsureEditorCacheInvalidationHooks()
		{
			if (bEditorCacheDelegatesRegistered)
			{
				return;
			}
			bEditorCacheDelegatesRegistered = true;

			FCoreUObjectDelegates::OnObjectsReinstanced.AddLambda(
				[](const FCoreUObjectDelegates::FReplacementObjectMap&)
				{
					InvalidateBlueprintLayoutCache();
				});

			FWorldDelegates::OnPreWorldInitialization.AddLambda(
				[](UWorld*, const UWorld::InitializationValues)
				{
					InvalidateBlueprintLayoutCache();
				});
		}
#endif

		bool IsFootprintBoxTemplate(const UBoxComponent* Box)
		{
			if (!IsValid(Box))
			{
				return false;
			}
			const FName BoxName = Box->GetFName();
			if (BoxName == NameInteractionBox)
			{
				return false;
			}
			return true;
		}

		void AppendBoxTemplate(const UBoxComponent* Box, FIFStructureBlueprintLayout& OutLayout)
		{
			if (!IsFootprintBoxTemplate(Box))
			{
				return;
			}

			FIFCollisionBox Entry;
			Entry.LocalCenter = Box->GetRelativeLocation();
			Entry.HalfExtent = Box->GetUnscaledBoxExtent();
			Entry.LocalRotation = Box->GetRelativeRotation();
			if (Box->ComponentHasTag(TagGateDoorway))
			{
				Entry.Role = EIFCollisionRole::GateDoorway;
			}
			else if (Box->ComponentHasTag(TagWalkableDeck))
			{
				Entry.Role = EIFCollisionRole::WalkableDeck;
			}
			else if (Box->ComponentHasTag(TagWalkableRamp))
			{
				Entry.Role = EIFCollisionRole::WalkableRamp;
			}
			else
			{
				Entry.Role = EIFCollisionRole::SolidUnwalkable;
			}
			OutLayout.LocalCollisionBoxes.Add(Entry);
		}

		void AppendConnectorTemplate(const UIFSnapConnectorComponent* Connector, FIFStructureBlueprintLayout& OutLayout)
		{
			if (!IsValid(Connector))
			{
				return;
			}

			FIFModularConnector Entry;
			Entry.Channel = Connector->Channel;
			const FVector RelLoc = Connector->GetRelativeLocation();
			Entry.LocalPosition = FVector2D(RelLoc.X, RelLoc.Y);

			const FVector Forward = Connector->GetRelativeRotation().Vector();
			FVector2D Normal2D(Forward.X, Forward.Y);
			if (!Normal2D.Normalize())
			{
				Normal2D = FVector2D(1.f, 0.f);
			}
			Entry.LocalOutwardNormal = Normal2D;
			OutLayout.LocalConnectors.Add(Entry);
		}

		FIFStructureBlueprintLayout ExtractBlueprintLayout(const UClass* StructureClass)
		{
			FIFStructureBlueprintLayout Layout;
			if (!IsValid(StructureClass) || !StructureClass->IsChildOf(AIFStructure::StaticClass()))
			{
				return Layout;
			}

			// 1. Inspect CDO native components (StructureMesh and any native boxes/connectors).
			if (const AIFStructure* const CDO = Cast<AIFStructure>(StructureClass->GetDefaultObject()))
			{
				if (const UStaticMeshComponent* const PrimaryComp = CDO->GetStructureMesh();
					IsValid(PrimaryComp) && IsValid(PrimaryComp->GetStaticMesh()))
				{
					Layout.PrimaryMesh = PrimaryComp->GetStaticMesh();
					Layout.PrimaryMeshRelativeTransform = PrimaryComp->GetRelativeTransform();
				}

				TInlineComponentArray<UActorComponent*> DefaultComps;
				CDO->GetComponents(DefaultComps);
				for (const UActorComponent* const Comp : DefaultComps)
				{
					if (const UBoxComponent* const Box = Cast<UBoxComponent>(Comp))
					{
						AppendBoxTemplate(Box, Layout);
					}
					else if (const UIFSnapConnectorComponent* const Conn = Cast<UIFSnapConnectorComponent>(Comp))
					{
						AppendConnectorTemplate(Conn, Layout);
					}
				}
			}

			// 2. Walk Blueprint SCS hierarchy for Designer-authored FootprintBox_* and SnapConnector_* components.
			for (const UClass* WalkClass = StructureClass;
				IsValid(WalkClass) && WalkClass->IsChildOf(AIFStructure::StaticClass());
				WalkClass = WalkClass->GetSuperClass())
			{
				const UBlueprintGeneratedClass* const BPGC = Cast<UBlueprintGeneratedClass>(WalkClass);
				if (!IsValid(BPGC) || !IsValid(BPGC->SimpleConstructionScript))
				{
					continue;
				}

				for (const USCS_Node* const Node : BPGC->SimpleConstructionScript->GetAllNodes())
				{
					if (!IsValid(Node) || !IsValid(Node->ComponentTemplate))
					{
						continue;
					}

					if (const UBoxComponent* const Box = Cast<UBoxComponent>(Node->ComponentTemplate))
					{
						AppendBoxTemplate(Box, Layout);
					}
					else if (const UIFSnapConnectorComponent* const Conn = Cast<UIFSnapConnectorComponent>(Node->ComponentTemplate))
					{
						AppendConnectorTemplate(Conn, Layout);
					}
					else if (!Layout.PrimaryMesh.IsValid())
					{
						if (const UStaticMeshComponent* const MeshComp = Cast<UStaticMeshComponent>(Node->ComponentTemplate);
							IsValid(MeshComp) && MeshComp->GetFName() != NameSelectionRing && IsValid(MeshComp->GetStaticMesh()))
						{
							Layout.PrimaryMesh = MeshComp->GetStaticMesh();
							Layout.PrimaryMeshRelativeTransform = MeshComp->GetRelativeTransform();
						}
					}
				}
			}

			// 3. Derive encompassing FootprintExtent from authored collision boxes.
			if (!Layout.LocalCollisionBoxes.IsEmpty())
			{
				float MaxAbsX = 0.f;
				float MaxAbsY = 0.f;
				float MaxZ = 0.f;
				for (const FIFCollisionBox& Box : Layout.LocalCollisionBoxes)
				{
					const FMatrix RotMat = FRotationMatrix(Box.LocalRotation);
					const float HalfX =
						FMath::Abs(RotMat.GetScaledAxis(EAxis::X).X) * Box.HalfExtent.X +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).X) * Box.HalfExtent.Y +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).X) * Box.HalfExtent.Z;
					const float HalfY =
						FMath::Abs(RotMat.GetScaledAxis(EAxis::X).Y) * Box.HalfExtent.X +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).Y) * Box.HalfExtent.Y +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).Y) * Box.HalfExtent.Z;
					const float HalfZ =
						FMath::Abs(RotMat.GetScaledAxis(EAxis::X).Z) * Box.HalfExtent.X +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).Z) * Box.HalfExtent.Y +
						FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).Z) * Box.HalfExtent.Z;

					MaxAbsX = FMath::Max(MaxAbsX, FMath::Abs(Box.LocalCenter.X) + HalfX);
					MaxAbsY = FMath::Max(MaxAbsY, FMath::Abs(Box.LocalCenter.Y) + HalfY);
					MaxZ = FMath::Max(MaxZ, Box.LocalCenter.Z + HalfZ);
				}

				Layout.FootprintExtent = FVector(
					FMath::Max(20.f, MaxAbsX),
					FMath::Max(20.f, MaxAbsY),
					FMath::Max(20.f, MaxZ * 0.5f));
			}
			else if (const UStaticMesh* const Mesh = Layout.PrimaryMesh.Get())
			{
				const FBoxSphereBounds MeshBounds = Mesh->GetBounds();
				Layout.FootprintExtent = FVector(
					FMath::Max(20.f, MeshBounds.BoxExtent.X),
					FMath::Max(20.f, MeshBounds.BoxExtent.Y),
					FMath::Max(20.f, MeshBounds.BoxExtent.Z));
			}

			return Layout;
		}

		const UBoxComponent* FindClosestGroundReachableBox(
			const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
			const FVector& FromLocation,
			FVector* OutClosestSurfacePoint = nullptr)
		{
			auto FindBest = [&](bool bGroundReachableOnly) -> const UBoxComponent*
			{
				const UBoxComponent* Closest = nullptr;
				float BestDistSq = MAX_flt;
				FVector BestPoint = FVector::ZeroVector;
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
						BestPoint = WorldSurface;
					}
				}
				if (Closest && OutClosestSurfacePoint)
				{
					*OutClosestSurfacePoint = BestPoint;
				}
				return Closest;
			};

			if (const UBoxComponent* const GroundBox = FindBest(true))
			{
				return GroundBox;
			}
			return FindBest(false);
		}
	}

	void InvalidateBlueprintLayoutCache()
	{
		GBlueprintLayoutCache.Reset();
	}

	const FIFStructureBlueprintLayout& GetBlueprintLayoutForClass(const UClass* StructureClass)
	{
		static const FIFStructureBlueprintLayout EmptyLayout;
		if (!IsValid(StructureClass))
		{
			return EmptyLayout;
		}

#if WITH_EDITOR
		EnsureEditorCacheInvalidationHooks();
#endif

		const TWeakObjectPtr<const UClass> Key(StructureClass);
		if (const FIFStructureBlueprintLayout* const Cached = GBlueprintLayoutCache.Find(Key))
		{
			return *Cached;
		}

		return GBlueprintLayoutCache.Add(Key, ExtractBlueprintLayout(StructureClass));
	}

	const FIFStructureBlueprintLayout& GetBlueprintLayout(const UIFStructureDataAsset* Data)
	{
		static const FIFStructureBlueprintLayout EmptyLayout;
		if (!IsValid(Data) || !IsValid(Data->StructureClassHard))
		{
			return EmptyLayout;
		}

		return GetBlueprintLayoutForClass(Data->StructureClassHard);
	}

	FVector GetFootprintExtent(const UIFStructureDataAsset* Data)
	{
		return GetBlueprintLayout(Data).FootprintExtent;
	}

	UStaticMesh* GetPrimaryMesh(const UIFStructureDataAsset* Data, FTransform* OutRelativeTransform)
	{
		const FIFStructureBlueprintLayout& Layout = GetBlueprintLayout(Data);
		if (OutRelativeTransform)
		{
			*OutRelativeTransform = Layout.PrimaryMeshRelativeTransform;
		}
		return Layout.PrimaryMesh.Get();
	}

	int32 GetConnectorCount(const UIFStructureDataAsset* Data)
	{
		return GetBlueprintLayout(Data).LocalConnectors.Num();
	}

	bool HasSnapConnectors(const UIFStructureDataAsset* Data)
	{
		return GetConnectorCount(Data) > 0;
	}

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

		const FIFStructureBlueprintLayout& Layout = GetBlueprintLayout(Data);
		const FTransform ActorXf(FRotator(0.f, YawDeg, 0.f), Location);

		if (Layout.LocalCollisionBoxes.IsEmpty())
		{
			const FVector Ext = Layout.FootprintExtent;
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

		OutBoxes.Reserve(Layout.LocalCollisionBoxes.Num());
		for (const FIFCollisionBox& LocalBox : Layout.LocalCollisionBoxes)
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
		if (!IsValid(Data))
		{
			return;
		}

		const FIFStructureBlueprintLayout& Layout = GetBlueprintLayout(Data);
		if (Layout.LocalConnectors.IsEmpty())
		{
			return;
		}

		const float Rad = FMath::DegreesToRadians(YawDeg);
		const float CosA = FMath::Cos(Rad);
		const float SinA = FMath::Sin(Rad);

		OutWorldConnectors.Reserve(Layout.LocalConnectors.Num());
		for (const FIFModularConnector& LocalConn : Layout.LocalConnectors)
		{
			FIFWorldConnector WorldConn;
			WorldConn.Channel = LocalConn.Channel;
			WorldConn.WorldPosition.X = Location.X + (LocalConn.LocalPosition.X * CosA - LocalConn.LocalPosition.Y * SinA);
			WorldConn.WorldPosition.Y = Location.Y + (LocalConn.LocalPosition.X * SinA + LocalConn.LocalPosition.Y * CosA);

			const FVector2D Dir = LocalConn.LocalOutwardNormal.GetSafeNormal();
			WorldConn.WorldOutwardNormal.X = Dir.X * CosA - Dir.Y * SinA;
			WorldConn.WorldOutwardNormal.Y = Dir.X * SinA + Dir.Y * CosA;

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
		const FVector& ActorLocation,
		const FVector& FromLocation)
	{
		FVector BestPoint = ActorLocation;
		if (FindClosestGroundReachableBox(FootprintBoxes, FromLocation, &BestPoint))
		{
			return BestPoint;
		}
		return ActorLocation;
	}

	FVector ComputeSpreadCombatApproachPoint(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const FVector& ActorLocation,
		const FVector& FootprintExtent,
		const FVector& FromLocation,
		float CapsuleRadius,
		float LateralOffset)
	{
		const UBoxComponent* const BestBox = FindClosestGroundReachableBox(FootprintBoxes, FromLocation);
		if (!IsValid(BestBox))
		{
			return ActorLocation;
		}

		const FVector Extent = BestBox->GetUnscaledBoxExtent();
		const bool bIsElevatedBox = (BestBox->GetRelativeLocation().Z - Extent.Z) >= 180.f;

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

		const float OutsideX = FMath::Abs(LocalPoint.X) - Extent.X;
		const float OutsideY = FMath::Abs(LocalPoint.Y) - Extent.Y;
		if (OutsideX > OutsideY)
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

	void ComputeLocalFootprintBoundsXY(
		const TArray<TObjectPtr<UBoxComponent>>& FootprintBoxes,
		const UStaticMeshComponent* StructureMesh,
		const FVector& FallbackExtent,
		FVector2D& OutMinXY,
		FVector2D& OutMaxXY)
	{
		OutMinXY = FVector2D(MAX_flt, MAX_flt);
		OutMaxXY = FVector2D(-MAX_flt, -MAX_flt);
		bool bHasLocalBounds = false;

		for (const UBoxComponent* const Box : FootprintBoxes)
		{
			if (!IsValid(Box))
			{
				continue;
			}
			const FVector RelCenter = Box->GetRelativeLocation();
			const FVector BoxExt = Box->GetUnscaledBoxExtent();
			const FMatrix RotMat = FRotationMatrix(Box->GetRelativeRotation());
			const float HalfX =
				FMath::Abs(RotMat.GetScaledAxis(EAxis::X).X) * BoxExt.X +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).X) * BoxExt.Y +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).X) * BoxExt.Z;
			const float HalfY =
				FMath::Abs(RotMat.GetScaledAxis(EAxis::X).Y) * BoxExt.X +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Y).Y) * BoxExt.Y +
				FMath::Abs(RotMat.GetScaledAxis(EAxis::Z).Y) * BoxExt.Z;

			OutMinXY.X = FMath::Min(OutMinXY.X, RelCenter.X - HalfX);
			OutMinXY.Y = FMath::Min(OutMinXY.Y, RelCenter.Y - HalfY);
			OutMaxXY.X = FMath::Max(OutMaxXY.X, RelCenter.X + HalfX);
			OutMaxXY.Y = FMath::Max(OutMaxXY.Y, RelCenter.Y + HalfY);
			bHasLocalBounds = true;
		}

		if (!bHasLocalBounds && IsValid(StructureMesh) && IsValid(StructureMesh->GetStaticMesh()))
		{
			const FBoxSphereBounds MeshBounds = StructureMesh->GetStaticMesh()->GetBounds();
			const FVector RelCenter = StructureMesh->GetRelativeLocation() + MeshBounds.Origin;
			OutMinXY = FVector2D(RelCenter.X - MeshBounds.BoxExtent.X, RelCenter.Y - MeshBounds.BoxExtent.Y);
			OutMaxXY = FVector2D(RelCenter.X + MeshBounds.BoxExtent.X, RelCenter.Y + MeshBounds.BoxExtent.Y);
			bHasLocalBounds = true;
		}

		if (!bHasLocalBounds)
		{
			OutMinXY = FVector2D(-FallbackExtent.X, -FallbackExtent.Y);
			OutMaxXY = FVector2D(FallbackExtent.X, FallbackExtent.Y);
		}
	}

	void ApplyRangeRingDecalVisual(
		UObject* Outer,
		UDecalComponent* DecalComp,
		float RangeRadiusCm,
		UMaterialInterface* SourceMat,
		TObjectPtr<UMaterialInstanceDynamic>& InOutMID,
		TWeakObjectPtr<UMaterialInterface>& InOutLastSourceMat)
	{
		if (!IsValid(DecalComp))
		{
			return;
		}
		if (RangeRadiusCm <= 0.f || !IsValid(SourceMat))
		{
			DecalComp->SetVisibility(false);
			return;
		}

		// DecalSize is a half-extent (radius), not full diameter; rim sits at 0.985 of the decal (M_IF_FiringArc).
		const float HalfExtentCm = RangeRadiusCm / 0.985f;
		DecalComp->SetRelativeLocation(FVector::ZeroVector);
		DecalComp->DecalSize = FVector(220.f, HalfExtentCm, HalfExtentCm);
		if (!IsValid(InOutMID) || InOutLastSourceMat.Get() != SourceMat)
		{
			InOutMID = UMaterialInstanceDynamic::Create(SourceMat, Outer);
			InOutLastSourceMat = SourceMat;
		}
		if (IsValid(InOutMID))
		{
			InOutMID->SetScalarParameterValue(TEXT("ArcHalfAngleRad"), UE_PI);
			InOutMID->SetScalarParameterValue(TEXT("InnerRangeRatio"), 0.f);
			DecalComp->SetDecalMaterial(InOutMID);
		}
		else
		{
			DecalComp->SetDecalMaterial(SourceMat);
		}
		DecalComp->SetVisibility(true);
	}
}
