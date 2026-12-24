#include "AI/IFNavAreas.h"

UIFNavArea_WallWalkway::UIFNavArea_WallWalkway(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.15f;
	DrawColor = FColor(90, 180, 255);
}

UIFNavArea_AssaultRamp::UIFNavArea_AssaultRamp(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 50.f;
	DrawColor = FColor(255, 190, 60);
}

UIFNavArea_SlowTerrain::UIFNavArea_SlowTerrain(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 2.0f;
	DrawColor = FColor(140, 110, 70);
}

UIFNavFilter_Infantry::UIFNavFilter_Infantry(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UIFNavFilter_GroundOnly::UIFNavFilter_GroundOnly(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	FNavigationFilterArea WallWalkwayArea;
	WallWalkwayArea.AreaClass = UIFNavArea_WallWalkway::StaticClass();
	WallWalkwayArea.bIsExcluded = true;
	Areas.Add(WallWalkwayArea);

	FNavigationFilterArea AssaultRampArea;
	AssaultRampArea.AreaClass = UIFNavArea_AssaultRamp::StaticClass();
	AssaultRampArea.bIsExcluded = true;
	Areas.Add(AssaultRampArea);
}
