#pragma once

#include "CoreMinimal.h"
#include "Castle/IFCastleTypes.h"
#include "Economy/IFEconomyTypes.h"
#include "Engine/DataAsset.h"
#include "IFStructureDataAsset.generated.h"

class AIFStructure;
class UStaticMesh;

/**
 * Gameplay, UI, and economy definition for a buildable or level-placed structure.
 * Spatial geometry (mesh, FootprintBox_* collision, UIFSnapConnectorComponent seams, and OverheadVitals placement)
 * is authored directly in the referenced StructureClass Blueprint.
 */
UCLASS(BlueprintType)
class IRONFIELD_API UIFStructureDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Gameplay category identifying how this structure behaves (Keep, Guard Tower, Supply Bay, etc.). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	EIFStructureType StructureType = EIFStructureType::WallSegment;

	/** Human-readable name displayed on HUD build cards and structure inspector bars. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	FText DisplayName;

	/** Blueprint actor class spawned when built. Owns the static mesh, collision boxes, snap connectors, and overhead bar placement. Hard reference: loads with the asset, no runtime sync load. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure")
	TSubclassOf<AIFStructure> StructureClassHard;

	/** Maximum hit points of the structure when built at full health (HP). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Stats", meta = (ClampMin = "1.0", DisplayName = "Max Health (HP)"))
	float MaxHealth = 400.f;

	/** Single source of truth for Supplies and Power required to construct this structure. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Economy", meta = (DisplayName = "Build Cost"))
	FIFResourceBundle BuildCost;

	/** When true, confirming placement keeps build mode active so players can chain segments continuously. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement", meta = (DisplayName = "Continuous Placement"))
	bool bContinuousPlacement = false;

	/** Seconds for a newly placed structure to self-assemble from 25% to 100% HP. Zero completes instantly. Pre-placed level structures always start complete. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement", meta = (ClampMin = "0.0"))
	float BuildDurationSeconds = 0.f;

	/** Optional unit ID spawned when field construction completes (e.g. "BatteringRam"); destroys the scaffold actor after spawning. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Placement")
	FName SpawnUnitIdOnComplete = NAME_None;

	/** Optional neighbor-aware ruin mesh used when a destroyed perimeter piece has no ruined neighbors. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Ruins")
	TObjectPtr<UStaticMesh> IsolatedRuinMesh;

	/** Optional neighbor-aware ruin mesh used for the start end-cap of a connected breach run. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Ruins")
	TObjectPtr<UStaticMesh> RunStartRuinMesh;

	/** Optional neighbor-aware middle ruin meshes cycled deterministically without adjacent duplicates. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Ruins")
	TArray<TObjectPtr<UStaticMesh>> RunMiddleRuinMeshes;

	/** Optional neighbor-aware ruin mesh used for the end cap of a connected breach run. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "IronField|Structure|Ruins")
	TObjectPtr<UStaticMesh> RunEndRuinMesh;
};
