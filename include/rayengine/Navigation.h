// RayEngine - navigation: paths for things that walk by themselves (enemies, animals, companions).
// The engine works out where each agent type (Edit: View > Navigation, Agent Types) can walk from the
// scene's Colliders and Terrains, and game code asks it for a way from one place to another round
// walls, up stairs and through doorways. A Nav Agent component (NavAgent.h) walks such a path by itself;
// these calls are for the rest: a path's corners or length, a place to wander to, a point put on the ground.
//
// Navigation is off until the project turns it on (View > Navigation > Use Navigation). It's worked
// out while the game runs, the ground nearest the camera first, over the first seconds of a big scene:
// until `Ready()`, far ground may not be there yet, and a path there comes back not `complete`.
// Water doesn't stop a path (the ground under a Water is ground) unless its agent type has a Max Water
// Depth (View > Navigation): then its paths keep out of water deeper than that.
#pragma once

#include "rayengine/Math.h"
#include "rayengine/Random.h"
#include "rayengine/detail/Api.h"

#include <vector>

namespace ray
{
    // A way from one place to another along walkable ground (Navigation::FindPath): its corners, in order.
    // Use it as a true or false: false when there is no path at all.
    struct NavPath
    {
        // The corners, from where it starts to where it ends; walk from each straight to the next.
        // Empty: no path (the start is nowhere near walkable ground, or navigation is off).
        std::vector<Vec3> points;
        // Whether it ends at the place asked for. False: that place can't be reached (a locked room, an
        // island, ground not worked out yet), and the path goes as near to it as it can.
        bool complete = false;

        // Whether there is a path, complete or not.
        explicit operator bool() const { return !points.empty(); }
        // How long it is, metres, along its corners.
        float Length() const
        {
            float sum = 0.f;
            for (size_t i = 1; i < points.size(); ++i)
                sum += (points[i] - points[i - 1]).Length();
            return sum;
        }
    };

    namespace Navigation
    {
        // Whether the navigation for `agentType` (its name in View > Navigation; none: the first) is all worked
        // out. False while it's still being built, and when navigation is off or there's no such type.
        inline bool Ready(const char* agentType = nullptr)
        {
            return detail::g_api && detail::g_api->navState(detail::g_api->engine, agentType) == 1;
        }
        // Whether there is navigation for `agentType` at all (built or still building): false with navigation
        // off (View > Navigation > Use Navigation) or no such type.
        inline bool Enabled(const char* agentType = nullptr)
        {
            return detail::g_api && detail::g_api->navState(detail::g_api->engine, agentType) >= 0;
        }

        // The path from `from` to `to` for `agentType` (none: the first): each end is moved onto the nearest
        // walkable ground within 2 m across (4 m up or down), so a point at a character's feet or middle both
        // work. Costs more the longer the way (a few hundredths of a millisecond across a room, a few tenths
        // across a large level): ask when the goal moves or every half second, not every frame.
        inline NavPath FindPath(const Vec3& from, const Vec3& to, const char* agentType = nullptr)
        {
            NavPath path;
            if (!detail::g_api)
                return path;
            const float a[3] = { from.x, from.y, from.z };
            const float b[3] = { to.x, to.y, to.z };
            float corners[64 * 3];
            int complete = 0;
            uint32_t count = detail::g_api->navFindPath(detail::g_api->engine, agentType, a, b, corners, 64, &complete);
            std::vector<float> more;
            const float* read = corners;
            if (count > 64)
            {
                more.resize(size_t(count) * 3);
                count = detail::g_api->navFindPath(detail::g_api->engine, agentType, a, b, more.data(), count, &complete);
                read = more.data();
            }
            path.points.reserve(count);
            for (uint32_t i = 0; i < count; ++i)
                path.points.push_back({ read[i * 3], read[i * 3 + 1], read[i * 3 + 2] });
            path.complete = complete != 0;
            return path;
        }

        // Whether `to` can be walked to from `from` (a complete path exists). Costs as FindPath does.
        inline bool IsReachable(const Vec3& from, const Vec3& to, const char* agentType = nullptr)
        {
            return FindPath(from, to, agentType).complete;
        }

        // The walkable point nearest `at`, within `reach` metres (across, and up or down), in `out`: where to
        // put something spawned, or a click on the ground made into a place to walk to. False if there's none
        // that near.
        inline bool NearestPoint(const Vec3& at, Vec3& out, float reach = 2.f, const char* agentType = nullptr)
        {
            if (!detail::g_api)
                return false;
            const float a[3] = { at.x, at.y, at.z };
            float found[3];
            if (!detail::g_api->navNearest(detail::g_api->engine, agentType, a, reach, found))
                return false;
            out = { found[0], found[1], found[2] };
            return true;
        }

        // A walkable point picked at random within `radius` metres of `center`, among the ground that can be
        // walked to from there, in `out`: somewhere to wander to. Uses ray::Random (so Random::Seed repeats
        // it). False if `center` is nowhere near walkable ground.
        inline bool RandomPointNear(const Vec3& center, float radius, Vec3& out, const char* agentType = nullptr)
        {
            if (!detail::g_api)
                return false;
            const float c[3] = { center.x, center.y, center.z };
            float found[3];
            if (!detail::g_api->navRandomPoint(detail::g_api->engine, agentType, c, radius, Random::detail::Next(), found))
                return false;
            out = { found[0], found[1], found[2] };
            return true;
        }
    }
}
