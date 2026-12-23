#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"

class AIFStructure;

/**
 * Simple local-neighbor breach topology resolver for destroyed perimeter structures.
 * Queries UIFCombatantRegistrySubsystem (no TActorIterator, no full-graph BFS).
 */
namespace IFWallRuinTopology
{
	bool IsPerimeterTopologyType(EIFStructureType Type);
	void RefreshStructureAndNeighbors(AIFStructure* Origin);
	void RefreshNeighborsOfRestored(AIFStructure* Restored);
}
