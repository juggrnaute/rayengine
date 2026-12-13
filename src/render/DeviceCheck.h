// RayEngine - what the GPU and driver must have before anything is drawn.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <string>

namespace ray
{
    // Whether the device runs Shader Model 6.9 shaders, which every shader of the engine is (for
    // opacity micromaps, performance P4). D3D12 asks the driver (a 2026 driver; older ones stop at
    // 6.8); Vulkan has no shader models: true.
    bool SupportsShaderModel69(nvrhi::IDevice* device);

    // Why the engine can't draw on this device (ray queries missing, a driver too old for the shaders),
    // in words for the log; empty if it can. The player tries Vulkan when DirectX 12 has a problem.
    std::string DeviceProblem(nvrhi::IDevice* device);
}
