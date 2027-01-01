// RayEngine - what the engine asks of the graphics device before it is made, where the driver has it, and whether
// RayDenoiser's network can run on the device made.
// DirectX 12: nothing to turn on (Shader Model 6.10's matrix operations and opacity micromaps are asked of the device
// made). Vulkan: RayDenoiser's cooperative matrices (VK_KHR_cooperative_matrix) with 16- and 8-bit shader arithmetic,
// and opacity micromaps for cut-outs (VK_EXT_opacity_micromap: NVRHI uses them only when the device has them on);
// rays regrouped by what they hit (VK_NV_ray_tracing_invocation_reorder); and the video memory's figures for Stats
// (VK_EXT_memory_budget).
// The decision from what the driver lists is RayDenoiserSupport's (tested without a GPU).
#pragma once

#include <donut/app/DeviceManager.h>

namespace ray
{
    // Before the device is made (the editor's and the player's start): on Vulkan, asks for the extensions and the
    // features above where the driver has them; nothing on DirectX 12. Leaves params' other Vulkan fields as they were.
    void RequestDeviceFeatures(donut::app::DeviceCreationParameters& params);

    // Whether this device, on Vulkan, can regroup rays by what they hit (Shader Execution Reordering:
    // VK_NV_ray_tracing_invocation_reorder, on): the bounce light's pipeline then takes its ray generation shader from
    // lighting/PTPathsReorder.hlsl. False on DirectX 12, whose shaders have it built in.
    [[nodiscard]] bool VulkanRayReordering(nvrhi::IDevice* device);

    // Whether compute shaders written for 32 lanes have to ask for them on this device (render/VulkanLanes): on Vulkan, where
    // its subgroups are another size by default (AMD's: 64) and it can be asked. False on DirectX 12.
    [[nodiscard]] bool VulkanAsksFor32Lanes(nvrhi::IDevice* device);

    // Vulkan: whether compute shaders can swap a value between a quad's threads (QuadReadAcrossX), which it doesn't promise. False elsewhere.
    [[nodiscard]] bool VulkanSwapsQuads(nvrhi::IDevice* device);

    // One of Vulkan's functions by its name, for a device made on Vulkan (a PFN_vk..., to cast); null where there is
    // none, or no Vulkan. The engine doesn't link Vulkan: Donut loads it.
    void* VulkanFunction(nvrhi::IDevice* device, const char* name);
}
