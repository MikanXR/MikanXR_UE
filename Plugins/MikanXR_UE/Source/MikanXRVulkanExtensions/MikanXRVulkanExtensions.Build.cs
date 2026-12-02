// Copyright (c) 2023 Brendan Walker. All rights reserved.

using UnrealBuildTool;

public class MikanXRVulkanExtensions : ModuleRules
{
	public MikanXRVulkanExtensions(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"RHI",
				"VulkanRHI"
			}
		);

		// IVulkanDynamicRHI.h names Vulkan types
		AddEngineThirdPartyPrivateStaticDependencies(Target, "Vulkan");
	}
}
