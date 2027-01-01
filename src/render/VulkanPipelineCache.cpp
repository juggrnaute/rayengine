// RayEngine - Vulkan: pipelines kept between starts (VulkanPipelineCache.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/VulkanPipelineCache.h"

#if DONUT_WITH_VULKAN
#ifndef VULKAN_HPP_DISPATCH_LOADER_DYNAMIC
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1   // (as NVRHI and Donut have it: the table of functions is theirs)
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "render/DeviceFeatures.h"
#include "render/PipelineCacheFile.h"

#include <donut/core/log.h>
#include <vulkan/vulkan.hpp>

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

namespace ray
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        PFN_vkCreateComputePipelines g_createCompute = nullptr;
        PFN_vkCreateGraphicsPipelines g_createGraphics = nullptr;
        PFN_vkCreateRayTracingPipelinesKHR g_createRayTracing = nullptr;
        PFN_vkGetPipelineCacheData g_getData = nullptr;
        PFN_vkDestroyPipelineCache g_destroy = nullptr;

        VkDevice g_device = VK_NULL_HANDLE;
        VkPipelineCache g_cache = VK_NULL_HANDLE;   // (set once, before any pipeline is made; the driver locks it itself)
        std::filesystem::path g_file;
        std::atomic<uint32_t> g_made{ 0 };          // pipelines made this run
        std::atomic<int64_t> g_lastMade{ 0 };       // when the last was finished, in the clock's ticks
        uint32_t g_saved = 0;                       // g_made at the last save
        std::thread g_saving;
        std::atomic<bool> g_savingNow{ false };
        bool g_said = false;                        // that they are kept was said in this run
        bool g_failed = false;                      // it couldn't be written: said once, not tried again

        VkPipelineCache Ours(VkPipelineCache theirs) { return g_cache != VK_NULL_HANDLE ? g_cache : theirs; }

        VkResult Made(VkResult result, uint32_t count)
        {
            if (result == VK_SUCCESS)
            {
                g_lastMade = Clock::now().time_since_epoch().count();
                g_made += count;
            }
            return result;
        }

        // (Called from several threads at once: pipelines are made in the background too.)
        VKAPI_ATTR VkResult VKAPI_CALL CreateCompute(VkDevice device, VkPipelineCache cache, uint32_t count,
            const VkComputePipelineCreateInfo* infos, const VkAllocationCallbacks* memory, VkPipeline* pipelines)
        {
            return Made(g_createCompute(device, Ours(cache), count, infos, memory, pipelines), count);
        }
        VKAPI_ATTR VkResult VKAPI_CALL CreateGraphics(VkDevice device, VkPipelineCache cache, uint32_t count,
            const VkGraphicsPipelineCreateInfo* infos, const VkAllocationCallbacks* memory, VkPipeline* pipelines)
        {
            return Made(g_createGraphics(device, Ours(cache), count, infos, memory, pipelines), count);
        }
        VKAPI_ATTR VkResult VKAPI_CALL CreateRayTracing(VkDevice device, VkDeferredOperationKHR deferred, VkPipelineCache cache,
            uint32_t count, const VkRayTracingPipelineCreateInfoKHR* infos, const VkAllocationCallbacks* memory, VkPipeline* pipelines)
        {
            return Made(g_createRayTracing(device, deferred, Ours(cache), count, infos, memory, pipelines), count);
        }

        void Save()
        {
            size_t bytes = 0;
            std::vector<uint8_t> data;
            if (g_getData(g_device, g_cache, &bytes, nullptr) != VK_SUCCESS || bytes == 0)
                return;
            data.resize(bytes);
            // (One more made in between: not all of it fits. The next save has it.)
            if (g_getData(g_device, g_cache, &bytes, data.data()) != VK_SUCCESS)
                return;
            data.resize(bytes);
            // (A driver that keeps nothing answers with the header alone, 32 bytes.)
            if (data.size() <= 32)
                return;
            if (data.size() > kPipelineCacheLargest)
            {
                // (Starts again next time: old shaders' versions are never taken out one by one.)
                std::error_code ec;
                std::filesystem::remove(g_file, ec);
                donut::log::info("Shaders: the graphics card's versions kept for the next start grew past %u MB: they start again.",
                    uint32_t(kPipelineCacheLargest >> 20));
            }
            else if (WritePipelineCache(g_file, data))
            {
                // (Saved after every few new shaders: said once a run.)
                if (!g_said)
                    donut::log::info("Shaders: kept for the next start (%.1f MB, %s).", double(data.size()) / (1 << 20), g_file.string().c_str());
                g_said = true;
            }
            else
            {
                g_failed = true;
                donut::log::warning("Shaders: couldn't write %s: the next start makes them again.", g_file.string().c_str());
            }
        }
    }

    void KeepVulkanPipelines(nvrhi::IDevice* device)
    {
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::VULKAN || g_cache != VK_NULL_HANDLE)
            return;
        auto& table = VULKAN_HPP_DEFAULT_DISPATCHER;
        const VkDevice vulkan = device->getNativeObject(nvrhi::ObjectTypes::VK_Device);
        const VkPhysicalDevice card = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
        const auto find = reinterpret_cast<PFN_vkGetDeviceProcAddr>(VulkanFunction(device, "vkGetDeviceProcAddr"));
        const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(VulkanFunction(device, "vkGetPhysicalDeviceProperties"));
        const std::filesystem::path folder = UserCacheFolder();
        if (!find || !properties || folder.empty())
            return;
        const auto create = reinterpret_cast<PFN_vkCreatePipelineCache>(find(vulkan, "vkCreatePipelineCache"));
        g_getData = reinterpret_cast<PFN_vkGetPipelineCacheData>(find(vulkan, "vkGetPipelineCacheData"));
        g_destroy = reinterpret_cast<PFN_vkDestroyPipelineCache>(find(vulkan, "vkDestroyPipelineCache"));
        // Only where the table holds what the driver gives for these names: if a build ever laid it out another way than
        // NVRHI's, nothing is touched.
        if (!create || !g_getData || !g_destroy || !table.vkCreateComputePipelines || !table.vkCreateGraphicsPipelines
            || table.vkCreateComputePipelines != reinterpret_cast<PFN_vkCreateComputePipelines>(find(vulkan, "vkCreateComputePipelines"))
            || table.vkCreateGraphicsPipelines != reinterpret_cast<PFN_vkCreateGraphicsPipelines>(find(vulkan, "vkCreateGraphicsPipelines")))
        {
            donut::log::warning("Shaders: the graphics card's versions can't be kept between starts here.");
            return;
        }

        VkPhysicalDeviceProperties p = {};
        properties(card, &p);
        PipelineCacheOwner owner;
        owner.vendor = p.vendorID;
        owner.device = p.deviceID;
        std::memcpy(owner.driver.data(), p.pipelineCacheUUID, 16);
        g_file = folder / PipelineCacheFileName(owner);
        std::string why;
        const std::vector<uint8_t> kept = ReadPipelineCache(g_file, owner, why);

        VkPipelineCacheCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
        info.initialDataSize = kept.size();
        info.pInitialData = kept.empty() ? nullptr : kept.data();
        if (create(vulkan, &info, nullptr, &g_cache) != VK_SUCCESS)
        {
            g_cache = VK_NULL_HANDLE;
            donut::log::warning("Shaders: the graphics card's versions can't be kept between starts here.");
            return;
        }
        if (!kept.empty())
            donut::log::info("Shaders: %.1f MB made at an earlier start, read back.", double(kept.size()) / (1 << 20));
        else
            donut::log::info("Shaders: %s%s: this start makes them for the graphics card, which can take minutes; the next ones are quick.",
                why.empty() ? "none kept from an earlier start" : "the ones kept can't be used, ", why.c_str());

        g_device = vulkan;
        g_createCompute = table.vkCreateComputePipelines;
        g_createGraphics = table.vkCreateGraphicsPipelines;
        table.vkCreateComputePipelines = CreateCompute;
        table.vkCreateGraphicsPipelines = CreateGraphics;
        const auto rays = reinterpret_cast<PFN_vkCreateRayTracingPipelinesKHR>(find(vulkan, "vkCreateRayTracingPipelinesKHR"));
        if (rays && table.vkCreateRayTracingPipelinesKHR == rays)
        {
            g_createRayTracing = rays;
            table.vkCreateRayTracingPipelinesKHR = CreateRayTracing;
        }
    }

    void SaveNewVulkanPipelines()
    {
        const uint32_t made = g_made;
        if (g_cache == VK_NULL_HANDLE || g_failed || made == g_saved || g_savingNow)
            return;
        const Clock::duration since = Clock::now().time_since_epoch() - Clock::duration(g_lastMade.load());
        if (since < std::chrono::seconds(5))
            return;
        if (g_saving.joinable())
            g_saving.join();
        g_saved = made;
        g_savingNow = true;
        g_saving = std::thread([] { Save(); g_savingNow = false; });
    }

    void EndVulkanPipelines()
    {
        if (g_cache == VK_NULL_HANDLE)
            return;
        if (g_saving.joinable())
            g_saving.join();
        if (!g_failed && g_made != g_saved)
            Save();
        auto& table = VULKAN_HPP_DEFAULT_DISPATCHER;
        if (table.vkCreateComputePipelines == CreateCompute)
            table.vkCreateComputePipelines = g_createCompute;
        if (table.vkCreateGraphicsPipelines == CreateGraphics)
            table.vkCreateGraphicsPipelines = g_createGraphics;
        if (table.vkCreateRayTracingPipelinesKHR == CreateRayTracing)
            table.vkCreateRayTracingPipelinesKHR = g_createRayTracing;
        // (Where another's function still stands in front, ours goes on behind it with the driver's own cache.)
        const VkPipelineCache cache = g_cache;
        g_cache = VK_NULL_HANDLE;
        g_destroy(g_device, cache, nullptr);
        g_device = VK_NULL_HANDLE;
        g_made = g_saved = 0;
    }

    bool IsVulkanPipelineCacheFunction(void* function)
    {
        return function == reinterpret_cast<void*>(CreateCompute) || function == reinterpret_cast<void*>(CreateRayTracing)
            || function == reinterpret_cast<void*>(CreateGraphics);
    }
}
#else
namespace ray
{
    void KeepVulkanPipelines(nvrhi::IDevice*) {}
    void SaveNewVulkanPipelines() {}
    void EndVulkanPipelines() {}
    bool IsVulkanPipelineCacheFunction(void*) { return false; }
}
#endif
