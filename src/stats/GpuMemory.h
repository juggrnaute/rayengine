// RayEngine - how much video memory the engine uses, as the operating system reports it.
// DirectX 12 only for now (Windows reports it through DXGI); Vulkan needs a device extension
// (VK_EXT_memory_budget) that we don't enable yet, so the stats panel shows "n/a" there.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>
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
        bool Query(uint64_t& used, uint64_t& budget) const;

    private:
        void* m_adapter = nullptr;   // IDXGIAdapter3*, opaque so this header stays platform-free
    };
}
