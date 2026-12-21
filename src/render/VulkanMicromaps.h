// RayEngine - opacity micromaps declared to Vulkan. Meshes carry them (assets/OpacityMicromap), but Vulkan also wants to be
// told, by every shader that traces and every ray tracing pipeline, that what they trace may hold some; without that it
// promises nothing about them. DirectX 12 is told by NVRHI and the shaders. On Vulkan nothing tells it:
// - NVRHI's Vulkan code leaves out the pipeline's flag (its PipelineDesc::allowOpacityMicromaps), and can't be changed here;
// - DXC leaves the capability out of the shaders, even where they ask to settle a leaf's edge from the micromap alone
//   (RAY_FLAG_FORCE_OMM_2_STATE). In the files it would keep them from loading on a card without micromaps.
// So both are added as NVRHI hands them to Vulkan, where the device has micromaps on (found 2026-12-20 by reading).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct VkRayTracingPipelineCreateInfoKHR;
namespace nvrhi { class IDevice; }

namespace ray
{
    // A compiled shader (SPIR-V) with RayTracingOpacityMicromapEXT declared. Empty where there's nothing to do: it traces no
    // rays, declares it already, or isn't SPIR-V.
    std::vector<uint32_t> WithMicromapsDeclared(const uint32_t* spirv, size_t words);
    // The pipeline's flag, in both places it can be: where the newer list of flags is chained on (NVRHI's, on a card with
    // swept spheres), Vulkan reads that one alone.
    void AllowMicromaps(VkRayTracingPipelineCreateInfoKHR& info);

    // From now on, every shader and ray tracing pipeline NVRHI makes on this device is declared so. Before any is made. Does
    // nothing on DirectX 12 or where the device has no micromaps. True if it's on.
    bool DeclareVulkanMicromaps(nvrhi::IDevice* device);
}
