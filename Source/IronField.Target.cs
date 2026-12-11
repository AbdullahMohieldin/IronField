using UnrealBuildTool;
using System.Collections.Generic;

public class IronFieldTarget : TargetRules
{
	public IronFieldTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("IronField");
	}
}
