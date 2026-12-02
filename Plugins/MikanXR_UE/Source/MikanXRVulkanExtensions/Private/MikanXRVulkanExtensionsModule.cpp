// Copyright (c) 2023 Brendan Walker. All rights reserved.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "IVulkanDynamicRHI.h"

// Asks the Vulkan RHI for the device extensions Mikan shares images through. The engine
// builds its device extension list once, when the RHI is created, so this module loads at
// PostConfigInit, ahead of that, and does nothing else. Without these the Mikan client
// still publishes, by copying each frame through memory buffers.
class FMikanXRVulkanExtensionsModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// The engine already enables VK_KHR_external_memory_fd. These let an image's memory
		// leave as a DMA-BUF with a format modifier, and a fence leave as a sync file, which
		// is what hands a frame to Mikan with no copy and no wait.
		const ANSICHAR* const DeviceExtensions[] = {
			"VK_EXT_external_memory_dma_buf",
			"VK_EXT_image_drm_format_modifier",
			"VK_KHR_external_fence_fd",
		};

		IVulkanDynamicRHI::AddEnabledDeviceExtensionsAndLayers(
			MakeArrayView(DeviceExtensions), TArrayView<const ANSICHAR* const>());
	}
};

IMPLEMENT_MODULE(FMikanXRVulkanExtensionsModule, MikanXRVulkanExtensions)
