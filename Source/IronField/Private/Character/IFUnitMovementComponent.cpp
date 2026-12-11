#include "Character/IFUnitMovementComponent.h"

FRotator UIFUnitMovementComponent::ComputeOrientToMovementRotation(
	const FRotator& CurrentRotation, float, FRotator&) const
{
	// Face where the swept capsule is travelling. An avoidance request can point sideways
	// or backwards for a frame when a unit is stopped against another capsule.
	constexpr double MinFacingSpeed = 15.0;
	const FVector PlanarVelocity = FVector::VectorPlaneProject(Velocity, GetGravityDirection());
	return PlanarVelocity.SizeSquared() > FMath::Square(MinFacingSpeed) ? PlanarVelocity.Rotation() : CurrentRotation;
}
