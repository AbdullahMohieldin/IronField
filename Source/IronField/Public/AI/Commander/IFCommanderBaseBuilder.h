#pragma once

#include "CoreMinimal.h"
#include "GenericTeamAgentInterface.h"
#include "AI/Commander/IFCommanderStrategy.h"
#include "Castle/IFBuildingTypes.h"

class AIFStructure;
class AIFTerritory;
class UIFFortressTemplateDataAsset;
class UWorld;
struct FIFCommanderBuildFailure
{
	EIFPlacementInvalidReason Reason = EIFPlacementInvalidReason::None;
	FString Message;

	bool IsEmpty() const { return Message.IsEmpty(); }
	bool ShouldBackOff() const { return !IsEmpty() && Reason != EIFPlacementInvalidReason::InsufficientResources; }
};

/**
 * Stage 3b base-building & spatial-scoring executor for Commander AI (any faction).
 * Loads visual UIFFortressTemplateDataAsset layouts anchored at Territory Center (+X toward enemy),
 * prioritizes sectors reactively from live combat threat heat, reserves unbuilt template slots
 * during standalone Barracks/Keep/Economy spatial scoring, and obeys all shared validator rules.
 */
class IRONFIELD_API FIFCommanderBaseBuilder
{
public:
	static void GatherPreloadAssetPaths(const UWorld* World, TArray<FSoftObjectPath>& OutAssetPaths);
	static const TCHAR* StructureTypeToLabel(EIFStructureType StructureType);
	static const TCHAR* InvalidReasonToLabel(EIFPlacementInvalidReason Reason);

	/** Resolves active fortress template DataAsset for a territory based on role, personality, and threat/siege state. */
	static const UIFFortressTemplateDataAsset* ResolveTemplateForTerritory(
		const AIFTerritory* Territory,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config);

	/** Builds a Barracks via runtime spatial scoring inside owned Keep-enabled territory, avoiding reserved template slots. */
	static AIFStructure* TryBuildBarracks(
		UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		bool bRequireReserves,
		FIFCommanderBuildFailure* OutFailureReason = nullptr,
		const AIFTerritory* PreferredTerritory = nullptr);

	/** Builds the faction's Keep via runtime spatial scoring inside a captured neutral territory before other mid buildings unlock. */
	static AIFStructure* TryBuildMidfieldKeep(
		UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		FIFCommanderBuildFailure* OutFailureReason = nullptr);

	/** Executes Expand: builds Midfield Keep first, claims Bonus Pads, restrained Barracks, or eco fallback. */
	static AIFStructure* TryExecuteExpand(
		UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		FIFCommanderBuildFailure* OutFailureReason = nullptr);

	/** Executes Fortify: builds up to 3 connected pieces from chosen Home/Midfield UIFFortressTemplateDataAsset with threat-reactive priority. */
	static AIFStructure* TryExecuteFortify(
		UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config,
		FIFCommanderBuildFailure* OutFailureReason = nullptr);

	/** Non-shipping visual inspection helper: builds template DataAsset (0=CitadelBox, 1=ForwardBastion, 2=MidfieldStronghold) for the given team. */
	static int32 BuildTemplateSlotsForInspection(UWorld* World, int32 TemplateIndex, FGenericTeamId BuilderTeamId);

	/** Repairs the highest-priority damaged friendly structure (Keep > Barracks > GuardTower > Wall/Gate). */
	static AIFStructure* TryRepairDamagedStructure(
		UWorld* World,
		const FIFCommanderBoardSnapshot& Snapshot,
		const FIFCommanderStrategyConfig& Config);
};
