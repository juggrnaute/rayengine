// RayEngine - opacity micromaps declared to Vulkan: the two of Vulkan's functions NVRHI calls, with ours in front.
// Copyright (c) 2026 RayEngine contributors.

#include "render/VulkanMicromaps.h"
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

namespace ray
{
    namespace
    {
        PFN_vkCreateShaderModule g_createShaderModule = nullptr;
        PFN_vkCreateRayTracingPipelinesKHR g_createRayTracingPipelines = nullptr;

        // (Called from several threads at once: shaders and pipelines are made in the background too. They keep nothing.)
        VKAPI_ATTR VkResult VKAPI_CALL CreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* info,
            const VkAllocationCallbacks* memory, VkShaderModule* module)
        {
            const std::vector<uint32_t> declared = WithMicromapsDeclared(info->pCode, info->codeSize / sizeof(uint32_t));
            if (declared.empty())
                return g_createShaderModule(device, info, memory, module);
            VkShaderModuleCreateInfo ours = *info;
            ours.pCode = declared.data();
            ours.codeSize = declared.size() * sizeof(uint32_t);
            return g_createShaderModule(device, &ours, memory, module);
        }

        VKAPI_ATTR VkResult VKAPI_CALL CreateRayTracingPipelines(VkDevice device, VkDeferredOperationKHR deferred, VkPipelineCache cache,
            uint32_t count, const VkRayTracingPipelineCreateInfoKHR* infos, const VkAllocationCallbacks* memory, VkPipeline* pipelines)
        {
            std::vector<VkRayTracingPipelineCreateInfoKHR> ours(infos, infos + count);
            for (VkRayTracingPipelineCreateInfoKHR& info : ours)
                AllowMicromaps(info);
            return g_createRayTracingPipelines(device, deferred, cache, count, ours.data(), memory, pipelines);
        }
    }

    bool DeclareVulkanMicromaps(nvrhi::IDevice* device)
    {
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::VULKAN
            || !device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap))
            return false;
        auto& table = VULKAN_HPP_DEFAULT_DISPATCHER;
        // Only where the table holds what the driver gives for these names: if a build ever laid it out another way than
        // NVRHI's, nothing is touched.
        const VkDevice vulkan = device->getNativeObject(nvrhi::ObjectTypes::VK_Device);
        const auto find = reinterpret_cast<PFN_vkGetDeviceProcAddr>(VulkanFunction(device, "vkGetDeviceProcAddr"));
        if (!find || !table.vkCreateShaderModule || !table.vkCreateRayTracingPipelinesKHR
            || table.vkCreateShaderModule != reinterpret_cast<PFN_vkCreateShaderModule>(find(vulkan, "vkCreateShaderModule"))
            || (table.vkCreateRayTracingPipelinesKHR
                    != reinterpret_cast<PFN_vkCreateRayTracingPipelinesKHR>(find(vulkan, "vkCreateRayTracingPipelinesKHR"))
                && !IsVulkanPipelineCacheFunction(reinterpret_cast<void*>(table.vkCreateRayTracingPipelinesKHR))))
        {
            donut::log::warning("Opacity micromaps: couldn't be declared to Vulkan; cut-out surfaces may cost more.");
            return false;
        }
        g_createShaderModule = table.vkCreateShaderModule;
        g_createRayTracingPipelines = table.vkCreateRayTracingPipelinesKHR;
        table.vkCreateShaderModule = CreateShaderModule;
        table.vkCreateRayTracingPipelinesKHR = CreateRayTracingPipelines;
        return true;
    }
}
#else
namespace ray
{
    bool DeclareVulkanMicromaps(nvrhi::IDevice*) { return false; }
}
#endif
