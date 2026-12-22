// RayEngine - video memory use.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/GpuMemory.h"
#include "render/DeviceFeatures.h"
#include "stats/VideoMemoryHeaps.h"

#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#endif
#ifdef __APPLE__
#include "render/mac/NriBackend.h"
#endif
#if DONUT_WITH_VULKAN
#include <vulkan/vulkan.h>
#endif

namespace ray
{
    GpuMemory::GpuMemory(nvrhi::IDevice* device)
    {
#if DONUT_WITH_VULKAN
        if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
        {
            VkPhysicalDevice card = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
            const auto list = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(VulkanFunction(device, "vkEnumerateDeviceExtensionProperties"));
            uint32_t count = 0;
            if (!card || !list || list(card, nullptr, &count, nullptr) != VK_SUCCESS)
                return;
            std::vector<VkExtensionProperties> extensions(count);
            if (list(card, nullptr, &count, extensions.data()) != VK_SUCCESS)
                return;
            for (const VkExtensionProperties& extension : extensions)
                if (std::strcmp(extension.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0)
                {
                    m_vulkanCard = card;
                    m_vulkanAsk = VulkanFunction(device, "vkGetPhysicalDeviceMemoryProperties2");
                }
            return;
        }
#endif
#ifdef _WIN32
        if (device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return;
        ID3D12Device* d3d = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
        if (!d3d)
            return;
        IDXGIFactory4* factory = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
            return;
        IDXGIAdapter3* adapter = nullptr;
        if (SUCCEEDED(factory->EnumAdapterByLuid(d3d->GetAdapterLuid(), IID_PPV_ARGS(&adapter))))
            m_adapter = adapter;
        factory->Release();
#else
        (void)device;
#endif
    }

    GpuMemory::~GpuMemory()
    {
#ifdef _WIN32
        if (m_adapter)
            static_cast<IDXGIAdapter3*>(m_adapter)->Release();
#endif
    }

    bool GpuMemory::Query(uint64_t& used, uint64_t& budget)
    {
#if DONUT_WITH_VULKAN
        if (m_vulkanCard && m_vulkanAsk)
        {
            const auto now = std::chrono::steady_clock::now();
            if (m_asked == std::chrono::steady_clock::time_point{} || now - m_asked >= std::chrono::milliseconds(500))
            {
                m_asked = now;
                VkPhysicalDeviceMemoryBudgetPropertiesEXT figures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
                VkPhysicalDeviceMemoryProperties2 memory{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
                memory.pNext = &figures;
                reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(m_vulkanAsk)(static_cast<VkPhysicalDevice>(m_vulkanCard), &memory);
                std::vector<VideoMemoryHeap> heaps;
                for (uint32_t i = 0; i < memory.memoryProperties.memoryHeapCount; ++i)
                    heaps.push_back({ (memory.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0,
                        figures.heapUsage[i], figures.heapBudget[i] });
                m_known = SumVideoMemory(heaps, m_used, m_budget);
            }
            used = m_used;
            budget = m_budget;
            return m_known;
        }
#endif
#ifdef _WIN32
        DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
        if (m_adapter && SUCCEEDED(static_cast<IDXGIAdapter3*>(m_adapter)->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
        {
            used = info.CurrentUsage;
            budget = info.Budget;
            return true;
        }
#endif
#ifdef __APPLE__
        if (mac::VideoMemory(used, budget))
            return true;
#endif
        used = budget = 0;
        return false;
    }
}
