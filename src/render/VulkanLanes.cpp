// RayEngine - compute shaders that need 32 lanes a subgroup, on Vulkan.
// Copyright (c) 2026 RayEngine contributors.

#include "render/VulkanLanes.h"
#include "render/VulkanPipelineCache.h"

#include <nvrhi/nvrhi.h>

#if DONUT_WITH_VULKAN
#ifndef VULKAN_HPP_DISPATCH_LOADER_DYNAMIC
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1   // (as NVRHI and Donut have it: the table of functions is theirs)
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "render/DeviceFeatures.h"

#include <donut/core/log.h>
#include <vulkan/vulkan.hpp>

#include <vector>

namespace ray
{
    namespace
    {
        thread_local int t_asking = 0;   // (pipelines are made on several threads at once: each asks for its own)
        PFN_vkCreateComputePipelines g_createComputePipelines = nullptr;

        VKAPI_ATTR VkResult VKAPI_CALL CreateComputePipelines(VkDevice device, VkPipelineCache cache, uint32_t count,
            const VkComputePipelineCreateInfo* infos, const VkAllocationCallbacks* memory, VkPipeline* pipelines)
        {
            if (t_asking == 0)
                return g_createComputePipelines(device, cache, count, infos, memory, pipelines);
            std::vector<VkComputePipelineCreateInfo> ours(infos, infos + count);
            std::vector<VkPipelineShaderStageRequiredSubgroupSizeCreateInfo> lanes(count,
                { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO });
            for (uint32_t i = 0; i < count; ++i)
            {
                lanes[i].requiredSubgroupSize = 32;
                lanes[i].pNext = const_cast<void*>(ours[i].stage.pNext);
                ours[i].stage.pNext = &lanes[i];
                ours[i].stage.flags |= VK_PIPELINE_SHADER_STAGE_CREATE_REQUIRE_FULL_SUBGROUPS_BIT;
            }
            return g_createComputePipelines(device, cache, count, ours.data(), memory, pipelines);
        }

        // Ours in front of Vulkan's function, once. Only where the table holds what the driver gives for its name: if a build
        // ever laid it out another way than NVRHI's, nothing is touched.
        bool InFront(nvrhi::IDevice* device)
        {
            auto& table = VULKAN_HPP_DEFAULT_DISPATCHER;
            if (table.vkCreateComputePipelines == CreateComputePipelines)
                return true;
            const VkDevice vulkan = device->getNativeObject(nvrhi::ObjectTypes::VK_Device);
            const auto find = reinterpret_cast<PFN_vkGetDeviceProcAddr>(VulkanFunction(device, "vkGetDeviceProcAddr"));
            // (Or ours that keeps pipelines between starts: VulkanPipelineCache, put there first.)
            if (!find || !table.vkCreateComputePipelines
                || (table.vkCreateComputePipelines != reinterpret_cast<PFN_vkCreateComputePipelines>(find(vulkan, "vkCreateComputePipelines"))
                    && !IsVulkanPipelineCacheFunction(reinterpret_cast<void*>(table.vkCreateComputePipelines))))
                return false;
            g_createComputePipelines = table.vkCreateComputePipelines;
            table.vkCreateComputePipelines = CreateComputePipelines;
            return true;
        }
    }

    Vulkan32Lanes::Vulkan32Lanes(nvrhi::IDevice* device)
    {
        if (!VulkanAsksFor32Lanes(device))
            return;
        m_ok = m_asks = InFront(device);
        if (m_asks)
            ++t_asking;
        else
            donut::log::warning("Vulkan: shaders that need 32 lanes a subgroup can't ask for them.");
    }

    Vulkan32Lanes::~Vulkan32Lanes()
    {
        if (m_asks)
            --t_asking;
    }
}
#else
namespace ray
{
    Vulkan32Lanes::Vulkan32Lanes(nvrhi::IDevice*) {}
    Vulkan32Lanes::~Vulkan32Lanes() = default;
}
#endif
