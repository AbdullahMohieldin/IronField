#include "IronField.h"
#include "Combat/IFTeamTypes.h"
#include "Modules/ModuleManager.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "AI/IFGameplayDebuggerCategory.h"
#include "GameplayDebugger.h"
#endif

class FIronFieldModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGenericTeamId::SetAttitudeSolver(&IFTeamUtils::SolveAttitude);

#if WITH_GAMEPLAY_DEBUGGER
		IGameplayDebugger& GameplayDebuggerModule = IGameplayDebugger::Get();
		GameplayDebuggerModule.RegisterCategory(
			TEXT("IronFieldAI"),
			IGameplayDebugger::FOnGetCategory::CreateStatic(&FIFGameplayDebuggerCategory::MakeInstance),
			EGameplayDebuggerCategoryState::EnabledInGameAndSimulate);
		GameplayDebuggerModule.NotifyCategoriesChanged();
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_GAMEPLAY_DEBUGGER
		if (IGameplayDebugger::IsAvailable())
		{
			IGameplayDebugger& GameplayDebuggerModule = IGameplayDebugger::Get();
			GameplayDebuggerModule.UnregisterCategory(TEXT("IronFieldAI"));
			GameplayDebuggerModule.NotifyCategoriesChanged();
		}
#endif

		FGenericTeamId::ResetAttitudeSolver();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FIronFieldModule, IronField, "IronField");
