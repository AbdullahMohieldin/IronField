#include "Castle/IFWallRuinTopology.h"

#include "AI/IFCombatantRegistrySubsystem.h"
#include "Castle/IFBuildingTypes.h"
#include "Castle/IFStructure.h"
#include "Castle/IFStructureDataAsset.h"
#include "Engine/World.h"

namespace IFWallRuinTopology
{
	namespace
	{
		constexpr float ConnectorLinkToleranceCm = 65.f;

		bool FindLinkedPerimeterSide(
			const AIFStructure* Source,
			const AIFStructure* Candidate,
			bool& OutIsLeft,
			bool& OutIsRight)
		{
			OutIsLeft = false;
			OutIsRight = false;
			if (!IsValid(Source) || !IsValid(Candidate) || Source == Candidate)
			{
				return false;
			}

			TArray<FIFWorldConnector> SrcConns;
			TArray<FIFWorldConnector> DstConns;
			Source->GetWorldConnectors(SrcConns);
			Candidate->GetWorldConnectors(DstConns);

			const float TolSq = FMath::Square(ConnectorLinkToleranceCm);
			const FVector2D SrcPos2D(Source->GetActorLocation());
			const float YawRad = FMath::DegreesToRadians(Source->GetActorRotation().Yaw);
			const FVector2D LocalRight2D(FMath::Cos(YawRad), FMath::Sin(YawRad));

			bool bLinked = false;
			for (const FIFWorldConnector& SC : SrcConns)
			{
				if (SC.Channel != EIFConnectorChannel::PerimeterWall)
				{
					continue;
				}
				for (const FIFWorldConnector& DC : DstConns)
				{
					if (DC.Channel != EIFConnectorChannel::PerimeterWall)
					{
						continue;
					}
					if (FVector2D::DistSquared(SC.WorldPosition, DC.WorldPosition) <= TolSq)
					{
						bLinked = true;
						const float SideDot = FVector2D::DotProduct(SC.WorldPosition - SrcPos2D, LocalRight2D);
						OutIsLeft |= (SideDot < -25.f);
						OutIsRight |= (SideDot > 25.f);
					}
				}
			}
			return bLinked;
		}

		int32 ComputeMiddleVariantSeed(const AIFStructure* Structure)
		{
			const UIFStructureDataAsset* const Data = IsValid(Structure) ? Structure->GetStructureData() : nullptr;
			const int32 VariantCount = (IsValid(Data) && !Data->RunMiddleRuinMeshes.IsEmpty())
				? Data->RunMiddleRuinMeshes.Num()
				: 1;
			if (VariantCount <= 1)
			{
				return 0;
			}

			// Spatial parity hash alternates variants deterministically along straight grid runs without adjacent duplicates.
			const FVector Loc = Structure->GetActorLocation();
			const int32 GridX = FMath::RoundToInt(Loc.X / 200.f);
			const int32 GridY = FMath::RoundToInt(Loc.Y / 200.f);
			const int32 Parity = (GridX + GridY) % VariantCount;
			return (Parity + VariantCount) % VariantCount;
		}

		void UpdateSingleWallSegment(AIFStructure* Target, const TArray<AIFStructure*>& BreachedSameTeam)
		{
			if (!IsValid(Target) || !Target->IsBreachedRubble() || Target->GetStructureType() != EIFStructureType::WallSegment)
			{
				return;
			}

			bool bLeftRuined = false;
			bool bRightRuined = false;
			for (const AIFStructure* const Other : BreachedSameTeam)
			{
				if (Other == Target)
				{
					continue;
				}
				bool bIsLeft = false;
				bool bIsRight = false;
				if (FindLinkedPerimeterSide(Target, Other, bIsLeft, bIsRight))
				{
					bLeftRuined |= bIsLeft;
					bRightRuined |= bIsRight;
				}
			}

			EIFWallRuinType ResolvedType = EIFWallRuinType::Isolated;
			if (bLeftRuined && bRightRuined)
			{
				ResolvedType = EIFWallRuinType::RunMiddle;
			}
			else if (bRightRuined)
			{
				ResolvedType = EIFWallRuinType::RunStart;
			}
			else if (bLeftRuined)
			{
				ResolvedType = EIFWallRuinType::RunEnd;
			}

			const int32 VariantSeed = (ResolvedType == EIFWallRuinType::RunMiddle) ? ComputeMiddleVariantSeed(Target) : 0;
			Target->ApplyRuinVisualForTopology(ResolvedType, VariantSeed);
		}
	}

	bool IsPerimeterTopologyType(EIFStructureType Type)
	{
		return Type == EIFStructureType::WallSegment
			|| Type == EIFStructureType::Gate
			|| Type == EIFStructureType::WallCorner
			|| Type == EIFStructureType::GuardTower;
	}

	void RefreshStructureAndNeighbors(AIFStructure* Origin)
	{
		if (!IsValid(Origin) || !Origin->IsBreachedRubble() || !IsPerimeterTopologyType(Origin->GetStructureType()))
		{
			return;
		}

		const UWorld* const World = Origin->GetWorld();
		const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
			? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
			: nullptr;
		if (!IsValid(Registry))
		{
			return;
		}

		TArray<AIFStructure*> BreachedSameTeam;
		Registry->GetBreachedStructuresForTeam(Origin->GetGenericTeamId(), BreachedSameTeam);
		BreachedSameTeam.RemoveAllSwap([](const AIFStructure* Struct)
		{
			return !IsValid(Struct) || !Struct->IsBreachedRubble() || !IsPerimeterTopologyType(Struct->GetStructureType());
		});

		UpdateSingleWallSegment(Origin, BreachedSameTeam);
		for (AIFStructure* const Candidate : BreachedSameTeam)
		{
			if (Candidate == Origin || Candidate->GetStructureType() != EIFStructureType::WallSegment)
			{
				continue;
			}
			bool bL = false;
			bool bR = false;
			if (FindLinkedPerimeterSide(Origin, Candidate, bL, bR))
			{
				UpdateSingleWallSegment(Candidate, BreachedSameTeam);
			}
		}
	}

	void RefreshNeighborsOfRestored(AIFStructure* Restored)
	{
		if (!IsValid(Restored) || !IsPerimeterTopologyType(Restored->GetStructureType()))
		{
			return;
		}

		const UWorld* const World = Restored->GetWorld();
		const UIFCombatantRegistrySubsystem* const Registry = IsValid(World)
			? World->GetSubsystem<UIFCombatantRegistrySubsystem>()
			: nullptr;
		if (!IsValid(Registry))
		{
			return;
		}

		TArray<AIFStructure*> BreachedSameTeam;
		Registry->GetBreachedStructuresForTeam(Restored->GetGenericTeamId(), BreachedSameTeam);
		BreachedSameTeam.RemoveAllSwap([](const AIFStructure* Struct)
		{
			return !IsValid(Struct) || !Struct->IsBreachedRubble() || !IsPerimeterTopologyType(Struct->GetStructureType());
		});

		for (AIFStructure* const Neighbor : BreachedSameTeam)
		{
			if (Neighbor == Restored || Neighbor->GetStructureType() != EIFStructureType::WallSegment)
			{
				continue;
			}
			bool bL = false;
			bool bR = false;
			if (FindLinkedPerimeterSide(Restored, Neighbor, bL, bR))
			{
				UpdateSingleWallSegment(Neighbor, BreachedSameTeam);
			}
		}
	}
}
