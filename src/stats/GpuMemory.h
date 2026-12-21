// RayEngine - how much video memory the engine uses, as the operating system or the driver reports it:
// DirectX 12 through DXGI (Windows), Vulkan through VK_EXT_memory_budget where the driver has it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>
#include <chrono>
#include <cstdint>

namespace ray
{
    class GpuMemory
    {
    public:
        explicit GpuMemory(nvrhi::IDevice* device);
        ~GpuMemory();
        GpuMemory(const GpuMemory&) = delete;
        GpuMemory& operator=(const GpuMemory&) = delete;

        // Video memory this process uses and what the system lets it use. False if unknown.
        bool Query(uint64_t& used, uint64_t& budget);

    private:
        void* m_adapter = nullptr;          // IDXGIAdapter3*, opaque so this header stays platform-free
        // Vulkan: the VkPhysicalDevice and vkGetPhysicalDeviceMemoryProperties2; null where it can't say.
        void* m_vulkanCard = nullptr;
        void* m_vulkanAsk = nullptr;
        // (Asked twice a second, not each frame: some drivers take a while to answer.)
        std::chrono::steady_clock::time_point m_asked{};
        uint64_t m_used = 0, m_budget = 0;
        bool m_known = false;
    };
}
