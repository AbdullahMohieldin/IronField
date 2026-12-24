#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "IFAIDeveloperSettings.generated.h"

/**
 * Project-wide tuning settings for IronField AI macro evaluation, cadence, and debug visualization.
 */
UCLASS(Config = Game, defaultconfig, meta = (DisplayName = "IronField AI"))
class IRONFIELD_API UIFAIDeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UIFAIDeveloperSettings(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	static const UIFAIDeveloperSettings* Get();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(Config, EditAnywhere, Category = "Strategy", meta = (ClampMin = "0.1", ConsoleVariable = "if.ai.MacroEvalInterval"))
	float MacroEvalInterval = 2.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Strategy", meta = (ClampMin = "0.0", ConsoleVariable = "if.ai.IntentInertiaBonus"))
	float IntentInertiaBonus = 0.15f;

	UPROPERTY(Config, EditAnywhere, Category = "Strategy", meta = (ClampMin = "0.0", ConsoleVariable = "if.ai.MinIntentHoldSeconds"))
	float MinIntentHoldSeconds = 5.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Strategy", meta = (ClampMin = "0.0", ConsoleVariable = "if.ai.UrgentOverrideMargin"))
	float UrgentOverrideMargin = 0.35f;

	UPROPERTY(Config, EditAnywhere, Category = "Simulation", meta = (ClampMin = "0.05", ConsoleVariable = "if.ai.CombatTickInterval"))
	float CombatTickInterval = 0.20f;

	UPROPERTY(Config, EditAnywhere, Category = "Simulation", meta = (ClampMin = "0.05", ConsoleVariable = "if.ai.IdleTickInterval"))
	float IdleTickInterval = 0.50f;

	UPROPERTY(Config, EditAnywhere, Category = "Debug", meta = (ConsoleVariable = "if.ai.ShowUnitDebugText"))
	bool bShowUnitDebugText = false;
};
