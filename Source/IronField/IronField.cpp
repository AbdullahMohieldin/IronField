#include "IronField.h"
#include "Combat/IFTeamTypes.h"
#include "Modules/ModuleManager.h"

class FIronFieldModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGenericTeamId::SetAttitudeSolver(&IFTeamUtils::SolveAttitude);
	}

	virtual void ShutdownModule() override
	{
		FGenericTeamId::ResetAttitudeSolver();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FIronFieldModule, IronField, "IronField");
