#include "Economy/IFEconomyBonusZone.h"

#include "Components/BoxComponent.h"

AIFEconomyBonusZone::AIFEconomyBonusZone()
{
	PrimaryActorTick.bCanEverTick = false;

	ZoneBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("ZoneBounds"));
	ZoneBounds->InitBoxExtent(FVector(350.f, 350.f, 200.f));
	ZoneBounds->SetCollisionObjectType(ECC_WorldDynamic);
	ZoneBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ZoneBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	ZoneBounds->SetGenerateOverlapEvents(false);
	ZoneBounds->SetCanEverAffectNavigation(false);
	ZoneBounds->bDynamicObstacle = false;
	SetRootComponent(ZoneBounds);
}

bool AIFEconomyBonusZone::ContainsPoint2D(const FVector& WorldLocation) const
{
	if (!IsValid(ZoneBounds))
	{
		return false;
	}

	const FVector LocalPoint = ZoneBounds->GetComponentTransform().InverseTransformPosition(WorldLocation);
	const FVector Extent = ZoneBounds->GetUnscaledBoxExtent();
	return FMath::Abs(LocalPoint.X) <= Extent.X && FMath::Abs(LocalPoint.Y) <= Extent.Y;
}
