// RayEngine's DLSS plugin - which of Streamline's "viewports" a frame uses, and when a left one may be freed.
// Streamline keeps one DLSS instance a viewport. Asked for another size or mode on the same viewport it makes a new
// instance and puts the old one's release in a queue, which it works through only when it sees the program present
// a frame. It never sees the engine's (the swap chain is Donut's, not made through Streamline), so the queue waited
// until slShutdown, which unloads the library the queued work is in and then runs it: a fault on every quit (the
// dumps it left, 2026-12-08 to 12-19), and every old instance kept until then. So the plugin never changes a
// viewport's size or mode: a change moves to another viewport, and the one left is freed here, at the first change a
// few frames on or at the end. At a change, not between: freeing an instance turns off a setting the instances share
// (NGX's denoise mode), which only making one, as a change does right after, turns on again.
// No Streamline types in here, so the engine's tests can run it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class ViewportSlots
{
public:
    // Frames between a viewport's last use and its freeing: the graphics card has finished with it by then (the
    // engine has at most three frames in flight; Streamline's own queue waits three too).
    static constexpr uint32_t kWait = 3;

    // The viewport for a frame of this mode and output size. Where they changed, `free(viewport)` is called first for
    // each left long enough ago.
    template <typename Free>
    uint32_t For(uint32_t mode, uint32_t width, uint32_t height, uint32_t frameIndex, Free&& free)
    {
        // (Counted here, not by the engine's index: that may start again from 0.)
        if (!m_used || frameIndex != m_lastIndex)
            ++m_frame;
        m_lastIndex = frameIndex;
        if (m_used && (mode != m_mode || width != m_width || height != m_height))
        {
            for (size_t i = 0; i < m_left.size();)
            {
                if (m_frame - m_left[i].frame < kWait)
                {
                    ++i;
                    continue;
                }
                free(m_left[i].viewport);
                m_left.erase(m_left.begin() + std::ptrdiff_t(i));
            }
            m_left.push_back({ m_current, m_frame });
            m_current = Unused();
        }
        m_used = true;
        m_mode = mode;
        m_width = width;
        m_height = height;
        return m_current;
    }

    // Every viewport used and not freed yet, freed now: the graphics card has finished with them all.
    template <typename Free>
    void FreeAll(Free&& free)
    {
        for (const Left& left : m_left)
            free(left.viewport);
        if (m_used)
            free(m_current);
        *this = ViewportSlots();
    }

private:
    struct Left
    {
        uint32_t viewport;
        uint32_t frame;   // the first frame that didn't use it
    };

    // The lowest number not waiting to be freed: a window dragged larger takes four in turn, not one a frame.
    uint32_t Unused() const
    {
        for (uint32_t viewport = 0;; ++viewport)
        {
            bool waiting = false;
            for (const Left& left : m_left)
                waiting = waiting || left.viewport == viewport;
            if (!waiting)
                return viewport;
        }
    }

    std::vector<Left> m_left;
    bool m_used = false;
    uint32_t m_current = 0;
    uint32_t m_mode = 0, m_width = 0, m_height = 0;
    uint32_t m_lastIndex = 0, m_frame = 0;
};
