#include "AI/IFAIDeveloperSettings.h"

#include "HAL/IConsoleManager.h"

namespace IFAIDebugCVars
{
	static TAutoConsoleVariable<float> CVarMacroEvalInterval(
		TEXT("if.ai.MacroEvalInterval"),
		2.0f,
		TEXT("Seconds between commander macro strategy evaluations."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarIntentInertiaBonus(
		TEXT("if.ai.IntentInertiaBonus"),
		0.15f,
		TEXT("Score bonus applied to the currently active commander intent."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarMinIntentHoldSeconds(
		TEXT("if.ai.MinIntentHoldSeconds"),
		5.0f,
		TEXT("Minimum seconds a commander holds an intent before non-urgent switches."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarUrgentOverrideMargin(
		TEXT("if.ai.UrgentOverrideMargin"),
		0.35f,
		TEXT("Utility margin required to override an active intent before hold expiration."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarCombatTickInterval(
		TEXT("if.ai.CombatTickInterval"),
		0.20f,
		TEXT("Seconds between AI combat update steps."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarIdleTickInterval(
		TEXT("if.ai.IdleTickInterval"),
		0.50f,
		TEXT("Seconds between AI idle scan steps."),
		ECVF_Default);

	static TAutoConsoleVariable<bool> CVarShowUnitDebugText(
		TEXT("if.ai.ShowUnitDebugText"),
		false,
		TEXT("Enable per-unit AI debug text overlays."),
		ECVF_Default);
}

UIFAIDeveloperSettings::UIFAIDeveloperSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CategoryName = TEXT("Game");
}

const UIFAIDeveloperSettings* UIFAIDeveloperSettings::Get()
{
	return GetDefault<UIFAIDeveloperSettings>();
}

#if WITH_EDITOR
void UIFAIDeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ExportValuesToConsoleVariables(PropertyChangedEvent.Property);
}
#endif
