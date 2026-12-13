// RayEngine - how much memory the engine process uses, for the stats panel and the scale tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    // Memory the process holds right now (Windows: private bytes; Linux: resident set), or 0 if
    // the system can't say. Good for before/after comparisons, not for exact accounting.
    uint64_t ProcessMemoryBytes();

    // Bytes currently allocated on the C/C++ heap (Linux only; 0 elsewhere). Exact, unlike the
    // process size, which doesn't shrink when memory is freed and reused. Used by the scale tests.
    uint64_t HeapBytesInUse();
}
