// RayEngine - how much of the screen the reference path tracer traces each frame (the author,
// 2026-10-23: the editor a slideshow with volumetric clouds): all of it while a frame of it takes
// under kSlowMs, one pixel in each step x step block when it would take longer (shaders/pathtrace/
// ReferenceSteps.h), so a frame stays near kTargetMs and Windows never sees GPU work long enough to
// reset the driver. GPU-free, tested (tests/ReferencePacingTests.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    struct ReferencePacing
    {
        static constexpr double kSlowMs = 100.0;    // a frame of the reference slower than this: trace less
        static constexpr double kTargetMs = 50.0;   // what a frame aims at when it traces less
        static constexpr double kFastMs = 10.0;     // faster than this: trace four times as much (still under kTargetMs)
        static constexpr uint32_t kSettle = 5;      // timings to wait for after a change (the GPU's come back a few frames late)
        static constexpr uint32_t kMostStep = 16;   // REFERENCE_STEP_MOST
        static constexpr uint32_t kStartStep = 4;   // switching to the reference: at least this, until timed

        uint32_t step = 1;      // one pixel in step x step a frame: 1, 2, 4, 8 or 16
        uint32_t waiting = 0;   // timings still to come before the next decision

        // Switching to the reference: start at kStartStep or more, so the first frame (untimed) can't run
        // for seconds; fast scenes are back to every pixel within a few dozen frames.
        void Start()
        {
            step = step > kStartStep ? step : kStartStep;
            waiting = 0;
        }

        // A new timing of the reference's frame (milliseconds, at the current step). True when the step
        // changed: the picture starts over.
        bool Update(double passMs)
        {
            if (waiting > 0)
            {
                --waiting;
                return false;
            }
            uint32_t next = step;
            if (passMs > kSlowMs)
            {
                // Each halving of the pixels a side quarters the work: as many as reach the target.
                double cost = passMs;
                while (cost > kTargetMs && next < kMostStep)
                {
                    next *= 2;
                    cost *= 0.25;
                }
            }
            else if (passMs < kFastMs && step > 1)
                next = step / 2;
            if (next == step)
                return false;
            step = next;
            waiting = kSettle;
            return true;
        }
    };
}
