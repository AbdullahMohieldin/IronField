#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Engine/DataAsset.h"
#include "IFCommanderBuildCatalog.generated.h"

class UIFStructureDataAsset;
class UIFFortressTemplateDataAsset;

/** Shared asset wiring for Commander construction and the fortress authoring tools. */
UCLASS()
class IRONFIELD_API UIFCommanderBuildCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Construction")
	TMap<EIFStructureType, TSoftObjectPtr<UIFStructureDataAsset>> Structures;

	UPROPERTY(EditAnywhere, Category = "Construction")
	TArray<TSoftObjectPtr<UIFFortressTemplateDataAsset>> DefaultFortressTemplates;
};
