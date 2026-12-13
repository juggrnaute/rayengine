// RayEngine - the Stats panel's contents: frame and per-pass times, the scene's size and storage
// tables, memory, and how long the last prefab edit took to reach every instance. The start of
// the profiler (see "After Milestone 1" in docs/plans/milestone-1.md). Drawn inside the editor's
// Stats window.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "stats/EngineStats.h"

namespace ray
{
    // The physics' line while playing (the CPU's: Jolt's steps).
    struct PhysicsLine
    {
        double milliseconds = 0.0;
        uint32_t steps = 0;
        uint32_t bodies = 0;
        uint32_t moving = 0;
    };
    // `physics`: null while not playing. The GPU groups start folded; which are open is the same
    // wherever the panel is drawn (the Scene view, maximized or not) for as long as the editor runs.
    void DrawStatsPanel(const EngineStats& stats, const Profiler& profiler, const PhysicsLine* physics = nullptr);
}
