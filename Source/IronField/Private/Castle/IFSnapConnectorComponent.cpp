#include "Castle/IFSnapConnectorComponent.h"

UIFSnapConnectorComponent::UIFSnapConnectorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	ArrowColor = FColor(0, 210, 255, 255);
	ArrowSize = 1.25f;
	ArrowLength = 65.f;
	bHiddenInGame = true;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCollisionResponseToAllChannels(ECR_Ignore);
	SetCanEverAffectNavigation(false);
	SetGenerateOverlapEvents(false);
}
