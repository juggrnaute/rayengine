// RayEngine - FSR 3.1's Vulkan side (FsrUpscaler.cpp): the device and the images as AMD's Vulkan library takes them.
// A file of its own because AMD's DirectX 12 and Vulkan headers declare the same names and can't be read together.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#ifndef _WIN32
#define __declspec(x)   // (AMD's header marks its functions with it)
#endif
#include <ffx_api/ffx_api.h>
#include <ffx_api/ffx_api_types.h>
#include <nvrhi/nvrhi.h>

#include <memory>

namespace ray
{
    // The description of the device a context is made with: kept alive until the context is made. Null if
    // Vulkan's functions can't be found.
    std::shared_ptr<ffxApiHeader> FsrVulkanBackend(nvrhi::IDevice* device);
    // An image, and the state nvrhi has it in (FSR gives it back in that one).
    FfxApiResource FsrVulkanImage(nvrhi::ITexture* texture, uint32_t state);
}
