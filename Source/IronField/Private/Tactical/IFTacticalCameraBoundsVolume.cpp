#include "Tactical/IFTacticalCameraBoundsVolume.h"

#include "Components/BoxComponent.h"

AIFTacticalCameraBoundsVolume::AIFTacticalCameraBoundsVolume()
{
	PrimaryActorTick.bCanEverTick = false;

	BoundsBox = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundsBox"));
	BoundsBox->InitBoxExtent(FVector(20000.f, 20000.f, 500.f));
	BoundsBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BoundsBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	BoundsBox->SetGenerateOverlapEvents(false);
	BoundsBox->SetCanEverAffectNavigation(false);
	SetRootComponent(BoundsBox);
}

void AIFTacticalCameraBoundsVolume::GetWorldBoundsXY(FVector2D& OutMin, FVector2D& OutMax) const
{
	OutMin = FVector2D::ZeroVector;
	OutMax = FVector2D::ZeroVector;
	if (!IsValid(BoundsBox))
	{
		return;
	}

	const FVector Extent = BoundsBox->GetUnscaledBoxExtent();
	const FTransform Transform = BoundsBox->GetComponentTransform();
	bool bFirst = true;
	for (int32 sx = -1; sx <= 1; sx += 2)
	{
		for (int32 sy = -1; sy <= 1; sy += 2)
		{
			const FVector Corner = Transform.TransformPosition(FVector(Extent.X * sx, Extent.Y * sy, 0.f));
			if (bFirst)
			{
				OutMin = FVector2D(Corner.X, Corner.Y);
				OutMax = OutMin;
				bFirst = false;
			}
			else
			{
				OutMin.X = FMath::Min(OutMin.X, Corner.X);
				OutMin.Y = FMath::Min(OutMin.Y, Corner.Y);
				OutMax.X = FMath::Max(OutMax.X, Corner.X);
				OutMax.Y = FMath::Max(OutMax.Y, Corner.Y);
			}
		}
	}
}
