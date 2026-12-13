// RayEngine - why the TLAS was built rather than refitted, tallied over the last second for Stats
// (2026-11-19; "TLAS build can go up to 1.7ms and its almost always there during motion").
// A refit keeps the TLAS's layout and only resizes its boxes (about a fifth of a build's cost); a
// build lays it out again. GPU-free, tested.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ray
{
    // What the TLAS had this frame. The first that applies, in this order, is the reason.
    enum class TlasWhy : uint8_t
    {
        Refit,          // refitted: only sway and shape changes
        Switch,         // View > Debug > Measurements > Rebuild the TLAS Every Frame
        Changed,        // things placed, added, removed, given another mesh, or a terrain tile sculpted
        Moved,          // instances moved (gameplay, dragging, grass streaming at its Detail Distance)
        Particles,      // solid particles alive (they fly about)
        Count
    };

    // Instances moved in one frame: how many, how many of them jumped (a teleport: grass streaming,
    // an ocean tile stepping with the camera), and the farthest any went, in metres.
    struct MoveTally
    {
        size_t moved = 0;
        size_t jumped = 0;
        float farthest = 0.f;

        void Add(float distance, bool jump)
        {
            ++moved;
            jumped += jump ? 1 : 0;
            farthest = distance > farthest ? distance : farthest;
        }
    };

    // One second of TLAS updates.
    struct TlasSecond
    {
        uint32_t frames = 0;
        std::array<uint32_t, size_t(TlasWhy::Count)> by = {};   // frames, by why
        size_t moved = 0;           // instances moved, summed over the frames built for moves
        size_t jumped = 0;
        size_t mostMoved = 0;       // in one frame
        float farthest = 0.f;       // any instance in one frame, metres

        [[nodiscard]] uint32_t Builds() const { return frames - by[size_t(TlasWhy::Refit)]; }
    };

    class TlasTally
    {
    public:
        // One frame's TLAS update at `seconds` (any steadily rising clock); `moves`: that frame's.
        void Add(TlasWhy why, const MoveTally& moves, double seconds)
        {
            if (m_start < 0.0)
                m_start = seconds;
            if (seconds - m_start >= 1.0)
            {
                m_last = m_now;
                m_now = {};
                m_start = seconds;
            }
            ++m_now.frames;
            ++m_now.by[size_t(why)];
            if (why == TlasWhy::Moved)
            {
                m_now.moved += moves.moved;
                m_now.jumped += moves.jumped;
                m_now.mostMoved = moves.moved > m_now.mostMoved ? moves.moved : m_now.mostMoved;
                m_now.farthest = moves.farthest > m_now.farthest ? moves.farthest : m_now.farthest;
            }
        }
        // The last whole second (none yet: all zero).
        [[nodiscard]] const TlasSecond& LastSecond() const { return m_last; }

    private:
        TlasSecond m_now;
        TlasSecond m_last;
        double m_start = -1.0;
    };

    // Stats' lines for a second: "TLAS, last second: 58 built, 2 refitted", then (with builds) what
    // they were for, e.g. "Built for: moves 55 (up to 412 a frame, 98% jumps, farthest 152 m), changes 3".
    inline std::string TlasSummary(const TlasSecond& s)
    {
        char line[256];
        std::snprintf(line, sizeof(line), "TLAS, last second: %u built, %u refitted", s.Builds(), s.by[size_t(TlasWhy::Refit)]);
        std::string text = line;
        if (s.Builds() == 0)
            return text;
        text += "\nBuilt for:";
        const char* sep = " ";
        const auto part = [&](TlasWhy why, const char* name) {
            const uint32_t n = s.by[size_t(why)];
            if (n == 0)
                return;
            std::snprintf(line, sizeof(line), "%s%s %u", sep, name, n);
            text += line;
            if (why == TlasWhy::Moved)
            {
                const unsigned jumps = s.moved ? unsigned((s.jumped * 100 + s.moved / 2) / s.moved) : 0u;
                std::snprintf(line, sizeof(line), " (up to %zu a frame, %u%% jumps, farthest %.0f m)", s.mostMoved, jumps, s.farthest);
                text += line;
            }
            sep = ", ";
        };
        part(TlasWhy::Moved, "moves");
        part(TlasWhy::Changed, "changes");
        part(TlasWhy::Particles, "solid particles");
        part(TlasWhy::Switch, "the measurement switch");
        return text;
    }
}
