// RayEngine - video memory use.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/GpuMemory.h"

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

namespace ray
{
    GpuMemory::GpuMemory(nvrhi::IDevice* device)
    {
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

    bool GpuMemory::Query(uint64_t& used, uint64_t& budget) const
    {
#ifdef _WIN32
        DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
        if (m_adapter && SUCCEEDED(static_cast<IDXGIAdapter3*>(m_adapter)->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
        {
            used = info.CurrentUsage;
            budget = info.Budget;
            return true;
        }
#endif
        used = budget = 0;
        return false;
    }
}
