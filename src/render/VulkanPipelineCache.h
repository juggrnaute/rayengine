// RayEngine - Vulkan: the shaders the driver has turned into the graphics card's own code, kept between starts. That work is
// most of a first start (minutes). NVRHI keeps none of it, so a start was only quick where the driver's own cache still held
// everything: on Linux it often doesn't (the author's Linux tester, 2026-12-30: "slow to load every time he opens it"; the public
// repository's issue 7). A VkPipelineCache of ours goes to the driver with every pipeline made, in place of NVRHI's empty one,
// read from UserCacheFolder() at the start and written there once new ones have been made. DirectX 12: nothing (its drivers' cache holds).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

namespace ray
{
    // Right after the device is made, before the first pipeline and before VulkanMicromaps and VulkanLanes, which put their own functions in
    // front of ours. Nothing but on Vulkan.
    void KeepVulkanPipelines(nvrhi::IDevice* device);
    // Every frame: some seconds after the last new pipeline, all of them written on a thread of its own.
    void SaveNewVulkanPipelines();
    // Before the device goes: what's new written, ours let go.
    void EndVulkanPipelines();
    // Whether `function` is ours, standing in front of the driver's in Vulkan's table: the next to put one in front expects the driver's or this.
    [[nodiscard]] bool IsVulkanPipelineCacheFunction(void* function);
}
