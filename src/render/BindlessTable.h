// RayEngine - how many meshes' buffers and textures the shaders' bindless table can hold.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <cstdint>

namespace ray
{
    // Each mesh takes two places (its indices, its vertices) and each texture one. DirectX 12's table
    // grows as it fills, whatever this says; Vulkan's is made this size once and never grows: NVRHI's
    // resizeDescriptorTable does nothing there, a write past the end is dropped, and shaders then read
    // past the end of the table ("Device Removed!", 2026-12-19, switching scenes: it was 1024).
    // A scene switch needs room for two scenes at once: the old one's meshes are let go only once the
    // new one's are uploaded (one 1 km Terrain is about 560 places by itself).
    // Well inside what Vulkan promises wherever such tables exist (500,000 of each kind).
    inline constexpr uint32_t kBindlessCapacity = 65536;

    // Whether that many places are more than the table has (DirectX 12's grows: never).
    constexpr bool BindlessTableOverflows(bool vulkan, uint32_t used)
    {
        return vulkan && used > kBindlessCapacity;
    }
}
