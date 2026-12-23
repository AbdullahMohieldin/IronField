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
	}
}
