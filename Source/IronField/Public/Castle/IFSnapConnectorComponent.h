#pragma once

#include "CoreMinimal.h"
#include "Castle/IFBuildingTypes.h"
#include "Components/ArrowComponent.h"
#include "IFSnapConnectorComponent.generated.h"

/**
 * Visual modular snap connector authored directly in structure Blueprints.
 * Component location defines the 2D seam anchor; the arrow's forward (+X) axis defines the outward snap normal.
 */
UCLASS(ClassGroup = (IronField), meta = (BlueprintSpawnableComponent))
class IRONFIELD_API UIFSnapConnectorComponent : public UArrowComponent
{
	GENERATED_BODY()

public:
	UIFSnapConnectorComponent();

	/** Compatibility channel matched when snapping adjacent modular structures together. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "IronField|Connector", meta = (DisplayName = "Snap Channel"))
	EIFConnectorChannel Channel = EIFConnectorChannel::PerimeterWall;
};
