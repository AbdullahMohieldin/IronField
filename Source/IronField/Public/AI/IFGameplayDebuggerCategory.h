#pragma once

#if WITH_GAMEPLAY_DEBUGGER

#include "CoreMinimal.h"
#include "GameplayDebuggerCategory.h"

class AActor;
class APlayerController;

/**
 * Gameplay Debugger category ("IronFieldAI") displaying selected actor AI metadata,
 * per-team economy balances/net rates, living unit counts, and live AI Commander telemetry
 * (active intent, all 5 utility scores, hold timer, and active virtual escrow build goal).
 */
class FIFGameplayDebuggerCategory : public FGameplayDebuggerCategory
{
public:
	FIFGameplayDebuggerCategory();

	static TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

protected:
	struct FTeamSummary
	{
		uint8 TeamId = 255;
		int32 Supplies = 0;
		int32 Power = 0;
		int32 Food = 0;
		int32 SuppliesNet = 0;
		int32 PowerNet = 0;
		int32 FoodNet = 0;
		int32 LivingUnits = 0;
		bool bStarving = false;

		void Serialize(FArchive& Ar);
	};

	struct FCommanderTelemetry
	{
		uint8 TeamId = 255;
		FString PresetLabel;
		FString ActiveIntent;
		FString ReasonTag;
		float ExpandScore = 0.f;
		float DefendScore = 0.f;
		float AssaultScore = 0.f;
		float SiegeScore = 0.f;
		float SmartRetreatScore = 0.f;
		float HoldElapsedSeconds = 0.f;
		FString BuildGoalSummary;

		void Serialize(FArchive& Ar);
	};

	struct FRepData
	{
		FString ActorName;
		FString TeamLabel;
		FString ControllerName;
		FString StateLabel;
		TArray<FTeamSummary> Teams;
		TArray<FCommanderTelemetry> Commanders;
		bool bHasDebugActor = false;

		void Serialize(FArchive& Ar);
	};

	FRepData DataPack;
};

#endif // WITH_GAMEPLAY_DEBUGGER
