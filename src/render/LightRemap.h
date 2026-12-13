// RayEngine - keeping ReSTIR's history when the light list is rebuilt. Every emissive triangle
// of every drawn instance is a light, numbered in instance order. When instances are added,
// removed or switched off, the list is rebuilt and the numbers shift, so last frame's samples
// ("light 812") would point at the wrong triangles. Rather than throwing the history away (which
// made the image flicker for a few frames after every such edit), the renderer translates the
// numbers between the old and the new list (PathTranslateLightIndex).
//
// A light range is one emissive part (geometry) of one instance: its triangles are numbered
// consecutively from `first`. Ranges are matched by instance (entity) and part. No GPU here, so
// it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <vector>

namespace ray
{
    struct LightRange
    {
        uint64_t entity = 0;
        uint32_t geometry = 0;
        uint32_t first = 0;     // the first triangle's light number
        uint32_t count = 0;     // triangles
    };

    inline constexpr uint32_t kNoLight = 0xFFFFFFFFu;

    // One table for the GPU: first, for each new light number, its old number (kNoLight if it is
    // new); then, for each old number, its new one (kNoLight if it is gone). A range whose
    // triangle count changed (another mesh) counts as gone and new.
    std::vector<uint32_t> BuildLightRemap(const std::vector<LightRange>& previous, uint32_t previousCount,
        const std::vector<LightRange>& current, uint32_t currentCount);
}
