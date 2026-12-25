#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "IFCommanderBuildCatalog.generated.h"

class UIFStructureDataAsset;

/** Shared mapping of structure types to their DataAssets for Commander construction. */
UCLASS()
class IRONFIELD_API UIFCommanderBuildCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Structure DataAssets available to the Commander AI economy and placement planners. */
	UPROPERTY(EditAnywhere, Category = "IronField|AI|Construction")
	TMap<EIFStructureType, TSoftObjectPtr<UIFStructureDataAsset>> Structures;
};
