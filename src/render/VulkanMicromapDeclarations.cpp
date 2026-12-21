// RayEngine - opacity micromaps declared to Vulkan: what is changed in a shader and a pipeline (no device: tested).
// Copyright (c) 2026 RayEngine contributors.

#include "render/VulkanMicromaps.h"

#include <vulkan/vulkan_core.h>

#include <cstring>

namespace ray
{
    namespace
    {
        // SPIR-V's numbers for these, as Khronos' grammar lists them.
        constexpr uint32_t kMagic = 0x07230203;
        constexpr uint32_t kHeaderWords = 5;
        constexpr uint32_t kOpExtension = 10, kOpCapability = 17;
        constexpr uint32_t kOpTraceRay = 4445, kOpRayQueryInitialize = 4473;
        constexpr uint32_t kOpHitObjectTraceRayNV = 5260;
        constexpr uint32_t kRayTracingOpacityMicromap = 5381;
        constexpr char kExtension[] = "SPV_EXT_opacity_micromap";
    }

    std::vector<uint32_t> WithMicromapsDeclared(const uint32_t* spirv, size_t words)
    {
        if (!spirv || words <= kHeaderWords || spirv[0] != kMagic)
            return {};
        // The module's order is fixed: the header, the capabilities, the extensions, then the rest.
        bool traces = false;
        size_t capabilitiesEnd = kHeaderWords;
        for (size_t at = kHeaderWords; at < words;)
        {
            const uint32_t length = spirv[at] >> 16, operation = spirv[at] & 0xffffu;
            if (length == 0 || at + length > words)
                return {};   // (not whole)
            if (operation == kOpCapability)
            {
                if (length > 1 && spirv[at + 1] == kRayTracingOpacityMicromap)
                    return {};
                capabilitiesEnd = at + length;
            }
            traces |= operation == kOpTraceRay || operation == kOpRayQueryInitialize || operation == kOpHitObjectTraceRayNV;
            at += length;
        }
        if (!traces)
            return {};

        std::vector<uint32_t> out(spirv, spirv + capabilitiesEnd);
        out.push_back(2u << 16 | kOpCapability);
        out.push_back(kRayTracingOpacityMicromap);
        uint32_t name[(sizeof kExtension + 3) / 4] = {};   // (its ending zero included, filled up to a whole word)
        std::memcpy(name, kExtension, sizeof kExtension);
        out.push_back(uint32_t(1 + std::size(name)) << 16 | kOpExtension);
        out.insert(out.end(), std::begin(name), std::end(name));
        out.insert(out.end(), spirv + capabilitiesEnd, spirv + words);
        return out;
    }

    void AllowMicromaps(VkRayTracingPipelineCreateInfoKHR& info)
    {
        info.flags |= VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT;
        for (auto* next = static_cast<VkBaseOutStructure*>(const_cast<void*>(info.pNext)); next; next = next->pNext)
            if (next->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO)
                reinterpret_cast<VkPipelineCreateFlags2CreateInfo*>(next)->flags |= VK_PIPELINE_CREATE_2_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT;
    }
}
