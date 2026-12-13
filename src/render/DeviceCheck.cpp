// RayEngine - what the GPU and driver must have before anything is drawn.
// Copyright (c) 2026 RayEngine contributors.

#include "render/DeviceCheck.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#endif

namespace ray
{
    bool SupportsShaderModel69(nvrhi::IDevice* device)
    {
#ifdef _WIN32
        if (device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return true;
        ID3D12Device* d3d = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
        if (!d3d)
            return false;
        // (0x69 is D3D_SHADER_MODEL_6_9, written as its value: older headers don't name it. The
        // driver answers with the highest model it has, at most the one asked.)
        D3D12_FEATURE_DATA_SHADER_MODEL model = { D3D_SHADER_MODEL(0x69) };
        if (FAILED(d3d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))))
            return false;
        return unsigned(model.HighestShaderModel) >= 0x69u;
#else
        (void)device;
        return true;
#endif
    }

    std::string DeviceProblem(nvrhi::IDevice* device)
    {
        if (!device->queryFeatureSupport(nvrhi::Feature::RayQuery))
            return "This GPU or driver does not support inline ray tracing (RayQuery). RayEngine needs a ray tracing capable GPU.";
        if (!SupportsShaderModel69(device))
            return "This graphics driver is too old: RayEngine's shaders need Shader Model 6.9 (DirectX 12). "
                   "Update the GPU driver (NVIDIA: a 2026 driver or newer).";
        return {};
    }
}
