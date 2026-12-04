#include "AI/IFFormationTraitsDataAsset.h"

UIFFormationTraitsDataAsset::UIFFormationTraitsDataAsset()
{
	// Line: standard march speed, normal frontal defense, vulnerable to flanks/rear.
	LineTraits.SpeedMultiplier = 1.00f;
	LineTraits.FrontDamageMultiplier = 1.00f;
	LineTraits.FlankRearDamageMultiplier = 1.30f;
	LineTraits.FrontArcHalfAngleDeg = 60.f;

	// Circle: moderate speed, uniform 360-degree defensive bonus.
	CircleTraits.SpeedMultiplier = 0.85f;
	CircleTraits.FrontDamageMultiplier = 0.85f;
	CircleTraits.FlankRearDamageMultiplier = 0.85f;
	CircleTraits.FrontArcHalfAngleDeg = 60.f;

	// Square: slow deliberate advance, strong frontal armor, solid flank/rear brace.
	SquareTraits.SpeedMultiplier = 0.70f;
	SquareTraits.FrontDamageMultiplier = 0.65f;
	SquareTraits.FlankRearDamageMultiplier = 0.80f;
	SquareTraits.FrontArcHalfAngleDeg = 60.f;
}

const FIFFormationTraitEntry& UIFFormationTraitsDataAsset::GetTraits(EIFTacticalFormationType FormationType) const
{
	switch (FormationType)
	{
	case EIFTacticalFormationType::Circle:
		return CircleTraits;
	case EIFTacticalFormationType::Square:
		return SquareTraits;
	case EIFTacticalFormationType::Line:
	default:
		return LineTraits;
	}
}
