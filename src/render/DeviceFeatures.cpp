// RayEngine - what the engine asks of the graphics device before it is made (DeviceFeatures.h).

#include "render/DeviceFeatures.h"
#include "render/RayDenoiserSupport.h"

#include <cstring>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#else
#include <dlfcn.h>
#endif
#if DONUT_WITH_VULKAN
#include <vulkan/vulkan.h>
#endif

namespace ray
{
#if DONUT_WITH_VULKAN
    namespace
    {
        // What the driver said before the device was made, and what was turned on (one device a run).
        struct VulkanAsked
        {
            VkPhysicalDeviceCooperativeMatrixFeaturesKHR matrices{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR };
            VkPhysicalDeviceShaderFloat16Int8Features arithmetic{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES };
            VkPhysicalDeviceCooperativeMatrixFeaturesKHR enable{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR };
            VkPhysicalDeviceOpacityMicromapFeaturesEXT micromaps{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT };
            VkPhysicalDeviceOpacityMicromapFeaturesEXT enableMicromaps{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPACITY_MICROMAP_FEATURES_EXT };
            VkPhysicalDeviceRayTracingInvocationReorderFeaturesNV reorder{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_NV };
            VkPhysicalDeviceRayTracingInvocationReorderFeaturesNV enableReorder{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_FEATURES_NV };
            VkPhysicalDeviceSubgroupSizeControlFeatures lanes{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES };
            bool lanesAsked = false;   // a compute pipeline can ask for its subgroup's size (render/VulkanLanes)
            bool ready = false;   // the extension, its feature, half and 8-bit arithmetic: all on
            bool reordering = false;   // rays can be regrouped (VulkanRayReordering)
        };
        VulkanAsked g_asked;

        // The loader's vkGetInstanceProcAddr: Donut loads Vulkan itself (vulkan.hpp's dynamic loader), so the engine
        // doesn't link it; the library is already in the process by the time this is asked.
        PFN_vkGetInstanceProcAddr InstanceProcAddr()
        {
#ifdef _WIN32
            HMODULE module = GetModuleHandleA("vulkan-1.dll");
            return module ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(module, "vkGetInstanceProcAddr"))
                          : nullptr;
#else
            void* module = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_NOLOAD);
            if (!module)
                module = dlopen("libvulkan.so", RTLD_NOW | RTLD_NOLOAD);
            return module ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(module, "vkGetInstanceProcAddr")) : nullptr;
#endif
        }

        // The device's subgroups: the size it picks by itself, and the sizes a compute pipeline can ask for.
        VulkanLanes QueryLanes(nvrhi::IDevice* device)
        {
            VulkanLanes lanes;
            VkInstance instance = device->getNativeObject(nvrhi::ObjectTypes::VK_Instance);
            VkPhysicalDevice physical = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
            const PFN_vkGetInstanceProcAddr procAddr = InstanceProcAddr();
            const auto properties2 = instance && physical && procAddr
                ? reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(procAddr(instance, "vkGetPhysicalDeviceProperties2")) : nullptr;
            if (!properties2)
                return lanes;
            VkPhysicalDeviceSubgroupSizeControlProperties sizes{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES };
            VkPhysicalDeviceSubgroupProperties subgroup{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES };
            subgroup.pNext = &sizes;
            VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
            properties.pNext = &subgroup;
            properties2(physical, &properties);
            lanes.usual = lanes.least = lanes.most = subgroup.subgroupSize;
            if (g_asked.lanesAsked && (sizes.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0)
            {
                lanes.least = sizes.minSubgroupSize;
                lanes.most = sizes.maxSubgroupSize;
            }
            return lanes;
        }

        RayDenoiserSupport QueryVulkan(nvrhi::IDevice* device)
        {
            VkInstance instance = device->getNativeObject(nvrhi::ObjectTypes::VK_Instance);
            VkPhysicalDevice physical = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
            const PFN_vkGetInstanceProcAddr procAddr = InstanceProcAddr();
            if (!instance || !physical || !procAddr)
                return PickRayDenoiserSupportVulkan(false, {}, {});
            std::vector<VulkanMatrixShape> shapes;
            auto list = reinterpret_cast<PFN_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR>(
                procAddr(instance, "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR"));
            uint32_t count = 0;
            if (g_asked.ready && list && list(physical, &count, nullptr) == VK_SUCCESS && count)
            {
                std::vector<VkCooperativeMatrixPropertiesKHR> entries(count, { VK_STRUCTURE_TYPE_COOPERATIVE_MATRIX_PROPERTIES_KHR });
                if (list(physical, &count, entries.data()) == VK_SUCCESS)
                    for (uint32_t i = 0; i < count; ++i)
                    {
                        const VkCooperativeMatrixPropertiesKHR& e = entries[i];
                        shapes.push_back({ e.MSize, e.NSize, e.KSize, unsigned(e.AType), unsigned(e.BType), unsigned(e.CType),
                                           unsigned(e.ResultType), unsigned(e.scope), e.saturatingAccumulation != VK_FALSE });
                    }
            }
            RayDenoiserSupport support = PickRayDenoiserSupportVulkan(g_asked.ready, QueryLanes(device), shapes);
            if (const auto properties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(procAddr(instance, "vkGetPhysicalDeviceProperties2")))
            {
                VkPhysicalDeviceDriverProperties driver{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
                VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
                properties.pNext = &driver;
                properties2(physical, &properties);
                support.wrongMatrices = WrongMatrices(unsigned(driver.driverID));
            }
            return support;
        }
    }
#endif

    void* VulkanFunction(nvrhi::IDevice* device, const char* name)
    {
#if DONUT_WITH_VULKAN
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::VULKAN)
            return nullptr;
        VkInstance instance = device->getNativeObject(nvrhi::ObjectTypes::VK_Instance);
        const PFN_vkGetInstanceProcAddr procAddr = InstanceProcAddr();
        return instance && procAddr ? reinterpret_cast<void*>(procAddr(instance, name)) : nullptr;
#else
        (void)device;
        (void)name;
        return nullptr;
#endif
    }

    bool VulkanRayReordering(nvrhi::IDevice* device)
    {
#if DONUT_WITH_VULKAN
        return device && device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN && g_asked.reordering;
#else
        (void)device;
        return false;
#endif
    }

    bool VulkanAsksFor32Lanes(nvrhi::IDevice* device)
    {
#if DONUT_WITH_VULKAN
        return device && device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN && QueryLanes(device).AsksFor(32);
#else
        (void)device;
        return false;
#endif
    }

    bool VulkanSwapsQuads(nvrhi::IDevice* device)
    {
#if DONUT_WITH_VULKAN
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::VULKAN)
            return false;
        VkPhysicalDevice physical = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
        const auto properties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(VulkanFunction(device, "vkGetPhysicalDeviceProperties2"));
        if (!physical || !properties2)
            return false;
        VkPhysicalDeviceSubgroupProperties subgroup{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES };
        VkPhysicalDeviceProperties2 properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        properties.pNext = &subgroup;
        properties2(physical, &properties);
        return (subgroup.supportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT) != 0 && (subgroup.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0;
#else
        (void)device;
        return false;
#endif
    }

    void RequestDeviceFeatures(donut::app::DeviceCreationParameters& params)
    {
#if DONUT_WITH_VULKAN
        params.optionalVulkanDeviceExtensions.push_back(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME);
        params.optionalVulkanDeviceExtensions.push_back(VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME);
        params.optionalVulkanDeviceExtensions.push_back(VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME);
        params.optionalVulkanDeviceExtensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);   // (Stats' video memory: GpuMemory)
        // What the driver has, filled in before the device is made (at the end of Donut's own features chain).
        g_asked = VulkanAsked();
        g_asked.matrices.pNext = &g_asked.arithmetic;
        g_asked.arithmetic.pNext = &g_asked.micromaps;
        g_asked.micromaps.pNext = &g_asked.reorder;
        g_asked.reorder.pNext = &g_asked.lanes;
        g_asked.lanes.pNext = params.physicalDeviceFeatures2Extensions;
        params.physicalDeviceFeatures2Extensions = &g_asked.matrices;

        auto before = params.deviceCreateInfoCallback;
        params.deviceCreateInfoCallback = [before](VkDeviceCreateInfo& info) {
            if (before)
                before(info);
            bool extension = false, micromapExtension = false, reorderExtension = false;
            for (uint32_t i = 0; i < info.enabledExtensionCount; ++i)
            {
                extension |= std::strcmp(info.ppEnabledExtensionNames[i], VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME) == 0;
                micromapExtension |= std::strcmp(info.ppEnabledExtensionNames[i], VK_EXT_OPACITY_MICROMAP_EXTENSION_NAME) == 0;
                reorderExtension |= std::strcmp(info.ppEnabledExtensionNames[i], VK_NV_RAY_TRACING_INVOCATION_REORDER_EXTENSION_NAME) == 0;
            }
            // Half and 8-bit arithmetic go into Donut's Vulkan 1.2 features (the same chain can't hold both forms).
            VkPhysicalDeviceVulkan12Features* vulkan12 = nullptr;
            for (auto* s = static_cast<VkBaseOutStructure*>(const_cast<void*>(info.pNext)); s; s = s->pNext)
                if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
                    vulkan12 = reinterpret_cast<VkPhysicalDeviceVulkan12Features*>(s);
            // The size of subgroups, asked for by a pipeline: into Donut's Vulkan 1.3 features, likewise.
            g_asked.lanesAsked = false;
            for (auto* s = static_cast<VkBaseOutStructure*>(const_cast<void*>(info.pNext)); s; s = s->pNext)
                if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES && g_asked.lanes.subgroupSizeControl
                    && g_asked.lanes.computeFullSubgroups)
                {
                    auto* vulkan13 = reinterpret_cast<VkPhysicalDeviceVulkan13Features*>(s);
                    vulkan13->subgroupSizeControl = VK_TRUE;
                    vulkan13->computeFullSubgroups = VK_TRUE;
                    g_asked.lanesAsked = true;
                }
            if (vulkan12)
            {
                vulkan12->shaderFloat16 |= g_asked.arithmetic.shaderFloat16;
                vulkan12->shaderInt8 |= g_asked.arithmetic.shaderInt8;
            }
            g_asked.ready = extension && g_asked.matrices.cooperativeMatrix && vulkan12 &&
                            g_asked.arithmetic.shaderFloat16 && g_asked.arithmetic.shaderInt8;
            if (extension && g_asked.matrices.cooperativeMatrix)
            {
                g_asked.enable.cooperativeMatrix = VK_TRUE;
                g_asked.enable.pNext = const_cast<void*>(info.pNext);
                info.pNext = &g_asked.enable;
            }
            // Opacity micromaps: NVRHI builds and traces them where the extension is on (RayTracingOpacityMicromap);
            // the feature has to be on with it. (The driver adds the extension only when it has it: Donut's optional list.)
            if (micromapExtension && g_asked.micromaps.micromap)
            {
                g_asked.enableMicromaps.micromap = VK_TRUE;
                g_asked.enableMicromaps.pNext = const_cast<void*>(info.pNext);
                info.pNext = &g_asked.enableMicromaps;
            }
            // Rays regrouped by what they hit (lighting/Reorder.hlsli): on only with its feature.
            g_asked.reordering = reorderExtension && g_asked.reorder.rayTracingInvocationReorder;
            if (g_asked.reordering)
            {
                g_asked.enableReorder.rayTracingInvocationReorder = VK_TRUE;
                g_asked.enableReorder.pNext = const_cast<void*>(info.pNext);
                info.pNext = &g_asked.enableReorder;
            }
        };
#else
        (void)params;
#endif
    }

    RayDenoiserSupport QueryRayDenoiserSupport(nvrhi::IDevice* device)
    {
#if DONUT_WITH_VULKAN
        if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
            return QueryVulkan(device);
#endif
#ifdef _WIN32
        if (device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return {};
        ID3D12Device* d3d = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
        if (!d3d)
            return {};
        // (Values written as numbers, with the structures as Agility SDK 1.621's d3d12.h has them: older headers
        // don't name them. 0x6A is D3D_SHADER_MODEL_6_10; feature 77 is D3D12_FEATURE_LINEAR_ALGEBRA_SUPPORT, 80
        // D3D12_FEATURE_LINEAR_ALGEBRA_OPERATION_ENUMERATION; operation 1 is the wave matrix multiply.)
        D3D12_FEATURE_DATA_SHADER_MODEL model = { D3D_SHADER_MODEL(0x6A) };
        const bool sm610 = SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) &&
                           unsigned(model.HighestShaderModel) >= 0x6Au;
        struct { UINT tier; } tier = {};
        if (FAILED(d3d->CheckFeatureSupport(D3D12_FEATURE(77), &tier, sizeof(tier))))
            return PickRayDenoiserSupport(sm610, 0, {});

        struct Entry { UINT minWave, maxWave, a, b, sum, flags, m, k, n; };
        struct Enumeration { UINT operation; UINT count; Entry* entries; };
        Enumeration list = { 1, 0, nullptr };
        std::vector<MatrixShape> shapes;
        if (SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE(80), &list, sizeof(list))) && list.count)
        {
            std::vector<Entry> entries(list.count);
            list.entries = entries.data();
            if (SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE(80), &list, sizeof(list))))
                for (const Entry& e : entries)
                    shapes.push_back({ e.a, e.b, e.sum, e.m, e.k, e.n, e.minWave, e.maxWave, (e.flags & 1u) != 0 });
        }
        return PickRayDenoiserSupport(sm610, tier.tier, shapes);
#else
        return {};
#endif
    }
}
