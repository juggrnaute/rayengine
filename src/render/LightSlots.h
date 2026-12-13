// RayEngine - the order of the light tree's leaves (shaders/LightTree.h; research,
// docs/plans/nvidia-optional.md step 2).
//
// The tree is a full binary tree over "slots", and its boxes are only as tight as the lights in
// neighbouring slots are near each other. The light list's own order is by instance, then the Point
// and Spot lights as the scene lists them: nothing to do with where they are. So the slots are laid
// along a Morton curve (Morton, 1966: the bits of x, y and z interleaved), which keeps lights that
// are near each other in space mostly near each other in order. Groups of lights that belong
// together (one emissive geometry's triangles) keep their own order and stay side by side.
// The tree is right on average with any order; a better order only makes it less noisy.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <donut/core/math/math.h>

#include <cstdint>
#include <vector>

namespace ray
{
    // Lights `firstLight` to `firstLight + count - 1`, placed in the order by `position`.
    struct LightGroup
    {
        uint32_t firstLight = 0;
        uint32_t count = 0;
        donut::math::float3 position = donut::math::float3(0.f);
    };

    // The slot table, 2 x max(lightCount, 1) numbers: each slot's light, then each light's slot.
    // Lights no group names follow the groups, in their own order.
    [[nodiscard]] std::vector<uint32_t> BuildLightSlots(const std::vector<LightGroup>& groups, uint32_t lightCount);

    // A 30-bit Morton code of a point of the unit cube (each coordinate clamped to [0, 1]).
    [[nodiscard]] uint32_t MortonCode(donut::math::float3 unit);
}
