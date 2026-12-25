using UnrealBuildTool;

public class IronField : ModuleRules
{
	public IronField(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"EnhancedInput",
			"UMG",
			"AIModule",
			"DeveloperSettings",
			"GameplayTasks",
			"CascadeRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"EngineSettings",
			"InputCore",
			"Slate",
			"SlateCore",
			"NavigationSystem",
			"Niagara",
			"GeometryCollectionEngine"
		});

		if (Target.bBuildDeveloperTools || (Target.Configuration != UnrealTargetConfiguration.Shipping && Target.Configuration != UnrealTargetConfiguration.Test))
		{
			PrivateDependencyModuleNames.Add("GameplayDebugger");
		}
	}
}
