// RayEngine - the steps of closing the editor or a game, each said in the Console and the log with
// how long since the window closed (2026-11-04: Alt+F4 left the window not responding for
// 10 to 20 seconds; this says which step it is).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/log.h>

#include <chrono>

namespace ray
{
    // The first call starts the clock (the window's loop ending).
    inline void ClosingStep(const char* what)
    {
        static const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        donut::log::info("Closing: %s (%.1f s)", what, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
}
