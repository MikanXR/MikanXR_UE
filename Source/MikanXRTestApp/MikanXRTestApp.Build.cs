using UnrealBuildTool;

public class MikanXRTestApp : ModuleRules
{
	public MikanXRTestApp(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });

		// The demo character carries the plugin's avatar component
		PrivateDependencyModuleNames.Add("MikanXR");
	}
}
