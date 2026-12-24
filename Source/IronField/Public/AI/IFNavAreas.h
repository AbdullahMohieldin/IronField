#pragma once

#include "CoreMinimal.h"
#include "NavAreas/NavArea.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "IFNavAreas.generated.h"

UCLASS()
class IRONFIELD_API UIFNavArea_WallWalkway : public UNavArea
{
	GENERATED_BODY()

public:
	UIFNavArea_WallWalkway(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS()
class IRONFIELD_API UIFNavArea_AssaultRamp : public UNavArea
{
	GENERATED_BODY()

public:
	UIFNavArea_AssaultRamp(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS()
class IRONFIELD_API UIFNavArea_SlowTerrain : public UNavArea
{
	GENERATED_BODY()

public:
	UIFNavArea_SlowTerrain(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS()
class IRONFIELD_API UIFNavFilter_Infantry : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UIFNavFilter_Infantry(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS()
class IRONFIELD_API UIFNavFilter_GroundOnly : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UIFNavFilter_GroundOnly(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
