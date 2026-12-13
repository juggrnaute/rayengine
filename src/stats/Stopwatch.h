// RayEngine - CPU timing for the stats panel and the scale tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <chrono>

namespace ray
{
    class Stopwatch
    {
    public:
        void Restart() { m_start = Clock::now(); }
        [[nodiscard]] double Milliseconds() const
        {
            return std::chrono::duration<double, std::milli>(Clock::now() - m_start).count();
        }

    private:
        using Clock = std::chrono::steady_clock;
        Clock::time_point m_start = Clock::now();
    };
}
