#include "AI/IFUnitCrowdManager.h"

#include "Engine/World.h"

void UIFUnitCrowdManager::OnNavDataUnregistered(ANavigationData& NavData)
{
	const UWorld* World = GetWorld();
	if (World && (World->bIsTearingDown || World->IsBeingCleanedUp()) && GetNavData() == &NavData)
	{
		// Navigation unregisters its last mesh before releasing the manager on game travel or editor map unload.
		// Detach before Recast releases the tiles; there is no successor in the outgoing world.
		SetNavData(nullptr, false);
#if WITH_RECAST
		DestroyCrowdManager();
#endif
		return;
	}
	Super::OnNavDataUnregistered(NavData);
}
