// RayEngine - the engine's graphics memory by what it's for, as the Stats panel lists it (made by
// GpuMemoryTally; plain data, so the stats and their tests need no graphics API).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct MemoryItem
    {
        std::string name;
        uint64_t bytes = 0;
        bool screen = false;    // an image whose size follows the screen's
    };

    struct MemoryGroup
    {
        std::string name;
        uint64_t bytes = 0;
        uint64_t screenBytes = 0;       // of it, images whose size follows the screen's
        std::vector<MemoryItem> items;  // biggest first
    };
}
