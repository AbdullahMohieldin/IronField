#include "AI/Commander/IFFortressTemplateDataAsset.h"

#include "Castle/IFStructureBounds.h"
#include "Castle/IFStructureDataAsset.h"

FPrimaryAssetId UIFFortressTemplateDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("IFFortressTemplate")), GetFName());
}

float UIFFortressTemplateDataAsset::ResolveDefaultReservedRadius(
	const FIFFortressTemplatePiece& Piece,
	const UIFStructureDataAsset* StructureData)
{
	if (Piece.ReservedRadiusCm > 1.f)
	{
		return Piece.ReservedRadiusCm;
	}

	if (IsValid(StructureData))
	{
		const FVector Extent = IFStructureBounds::GetFootprintExtent(StructureData);
		const float HalfDiag = FMath::Sqrt(Extent.X * Extent.X + Extent.Y * Extent.Y);
		return FMath::Max(120.f, HalfDiag + 35.f);
	}

	switch (Piece.StructureType)
	{
	case EIFStructureType::Gate:        return 210.f;
	case EIFStructureType::GuardTower:  return 210.f;
	case EIFStructureType::WallSegment: return 190.f;
	case EIFStructureType::WallCorner:  return 150.f;
	default:                            return 180.f;
	}
}

EIFBaseSector UIFFortressTemplateDataAsset::InferSectorFromCanonicalOffset(
	const FVector& RelativeLocationCm,
	EIFStructureType StructureType)
{
	const float AbsX = FMath::Abs(RelativeLocationCm.X);
	const float AbsY = FMath::Abs(RelativeLocationCm.Y);

	if (AbsX < 180.f && AbsY < 180.f)
	{
		return EIFBaseSector::Core;
	}

	// Front & rear wall lines span wider in Y than flank walls span in X; prioritize Front/Rear ends cleanly.
	if (RelativeLocationCm.X >= 520.f && (RelativeLocationCm.X >= AbsY * 0.72f || StructureType == EIFStructureType::Gate))
	{
		return EIFBaseSector::Front;
	}
	if (RelativeLocationCm.X <= -520.f && (-RelativeLocationCm.X >= AbsY * 0.72f))
	{
		return EIFBaseSector::Rear;
	}

	if (AbsY >= 320.f)
	{
		return (RelativeLocationCm.Y >= 0.f) ? EIFBaseSector::RightFlank : EIFBaseSector::LeftFlank;
	}

	return (RelativeLocationCm.X >= 0.f) ? EIFBaseSector::Front : EIFBaseSector::Rear;
}

int32 UIFFortressTemplateDataAsset::InferDefaultPriority(EIFStructureType StructureType, EIFBaseSector Sector)
{
	if (Sector == EIFBaseSector::Front && (StructureType == EIFStructureType::Gate || StructureType == EIFStructureType::GuardTower))
	{
		// Note: flanking front GuardTowers on Y=+-270 cover the gate and belong in Priority 1 with the Gate.
		return 1;
	}

	switch (Sector)
	{
	case EIFBaseSector::Core:       return 1;
	case EIFBaseSector::Front:      return 2;
	case EIFBaseSector::LeftFlank:
	case EIFBaseSector::RightFlank: return 3;
	case EIFBaseSector::Rear:
	default:                        return 4;
	}
}

bool UIFFortressTemplateDataAsset::SupportsPreset(EIFCommanderPersonalityPreset Preset) const
{
	return PreferredPresets.IsEmpty() || PreferredPresets.Contains(Preset);
}
