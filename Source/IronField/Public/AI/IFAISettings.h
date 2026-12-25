#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IFAISettings.generated.h"

/**
 * Global project settings for IronField AI simulation cadence, worker behavior,
 * debug overlays, and default strategy hysteresis fallbacks.
 */
UCLASS(Config = Game, defaultconfig, meta = (DisplayName = "IronField AI"))
class IRONFIELD_API UIFAISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UIFAISettings(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	static const UIFAISettings* Get();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Simulation", meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "10.0", ConsoleVariable = "if.ai.MacroEvalInterval", ToolTip = "Seconds between Commander AI strategic macro evaluations."))
	float MacroEvalInterval = 2.0f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Simulation", meta = (ClampMin = "0.05", UIMin = "0.05", UIMax = "2.0", ConsoleVariable = "if.ai.CombatTickInterval", ToolTip = "Seconds between unit AI combat evaluation ticks."))
	float CombatTickInterval = 0.20f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Simulation", meta = (ClampMin = "0.05", UIMin = "0.05", UIMax = "5.0", ConsoleVariable = "if.ai.IdleTickInterval", ToolTip = "Seconds between idle unit AI target scan ticks."))
	float IdleTickInterval = 0.50f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Workers", meta = (ClampMin = "1.0", UIMin = "1.0", UIMax = "60.0", ToolTip = "Seconds a Worker skips an unreachable structure after hitting stuck release polls."))
	float WorkerStuckBackoffSeconds = 8.0f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Workers", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "30.0", ToolTip = "Seconds auto-dispatch stays paused after an explicit player MoveTo or Stop order."))
	float WorkerPlayerOrderSuppressSeconds = 4.0f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Strategy Defaults", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "1.0", ConsoleVariable = "if.ai.IntentInertiaBonus", ToolTip = "Fallback inertia bonus used when no UIFCommanderPersonalityDataAsset is assigned."))
	float IntentInertiaBonus = 0.15f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Strategy Defaults", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "60.0", ConsoleVariable = "if.ai.MinIntentHoldSeconds", ToolTip = "Fallback minimum hold seconds used when no UIFCommanderPersonalityDataAsset is assigned."))
	float MinIntentHoldSeconds = 5.0f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Strategy Defaults", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "2.0", ConsoleVariable = "if.ai.UrgentOverrideMargin", ToolTip = "Fallback urgent override margin used when no UIFCommanderPersonalityDataAsset is assigned."))
	float UrgentOverrideMargin = 0.35f;

	UPROPERTY(Config, EditAnywhere, Category = "IronField|AI|Debug", meta = (ConsoleVariable = "if.ai.ShowUnitDebugText", ToolTip = "Draws floating AI state debug text above controlled units."))
	bool bShowUnitDebugText = false;
};
