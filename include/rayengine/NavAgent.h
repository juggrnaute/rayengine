// RayEngine - a Nav Agent while playing: telling it where to walk, and how it's getting on. Get it as
// any component, `self.Get<ray::NavAgent>()` or a system's `ray::NavAgent&` parameter; the object needs a
// Nav Agent component in the Inspector, and the project navigation on (View > Navigation > Use
// Navigation). It finds its way round walls and up stairs, keeps its path as its destination moves,
// and steers round the other agents; with Drive Character on it moves its object itself.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray
{
    // A Nav Agent component: its settings are fields (speed, acceleration, stopping distance: change
    // them while playing and it follows), and these calls say where it goes. They do nothing (and it
    // reads as standing, with no destination) while navigation is off.
    struct NavAgent : detail::NavAgentFields
    {

        // Where to walk to: it sets off this frame. Call it again whenever the place moves (every frame
        // is fine for something chased: a place that has barely moved keeps the path it has). `to` is
        // moved onto the nearest walkable ground (within 2 m across, 4 m up or down). False if there is
        // none there (off the map, or ground not worked out yet), or navigation is off: it keeps doing
        // what it was.
        bool SetDestination(const Vec3& to) const
        {
            const float xyz[3] = { to.x, to.y, to.z };
            return detail::g_api && detail::g_api->navAgentSetDestination(detail::g_api->engine, rayObject, xyz) != 0;
        }
        // Stands where it is, with no destination (and not Arrived).
        void Stop() const
        {
            if (detail::g_api)
                detail::g_api->navAgentStop(detail::g_api->engine, rayObject);
        }
        // Whether it has somewhere to go and isn't there yet.
        bool HasDestination() const { return (Flags() & 1u) != 0; }
        // Whether it reached the last destination it was given (within its Stopping Distance). Stays
        // true until it's given another, or stopped.
        bool Arrived() const { return (Flags() & 2u) != 0; }
        // Whether it's moving (walking, or still slowing down).
        bool Moving() const { return (Flags() & 4u) != 0; }
        // Whether its destination can't be reached (a locked room, a ledge too high): it walks as near
        // as it can and stops there, Arrived and PathBlocked both true.
        bool PathBlocked() const { return (Flags() & 8u) != 0; }
        // How far it still has to walk, in metres, about (exact on its last straight; a little short
        // before that). 0 with no destination.
        float RemainingDistance() const
        {
            float xyz[3], remaining = 0.f;
            uint32_t flags = 0;
            if (detail::g_api)
                detail::g_api->navAgentState(detail::g_api->engine, rayObject, xyz, &remaining, &flags);
            return remaining;
        }
        // How it wants to move this frame, metres a second, along the ground (as of the last frame's
        // step). With Drive Character off, this is what to move the object by: pass it to its
        // Character's Move (adding falling speed), or to your own movement code.
        Vec3 DesiredVelocity() const
        {
            float xyz[3] = { 0.f, 0.f, 0.f }, remaining = 0.f;
            uint32_t flags = 0;
            if (detail::g_api)
                detail::g_api->navAgentState(detail::g_api->engine, rayObject, xyz, &remaining, &flags);
            return { xyz[0], xyz[1], xyz[2] };
        }

    private:
        uint32_t Flags() const
        {
            float xyz[3], remaining = 0.f;
            uint32_t flags = 0;
            if (detail::g_api)
                detail::g_api->navAgentState(detail::g_api->engine, rayObject, xyz, &remaining, &flags);
            return flags;
        }
    };
    // (The engine's: what NavAgent is, for Get<NavAgent>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(NavAgent*) { return &detail::NavAgentFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(NavAgent) == sizeof(detail::NavAgentFields), "a Nav Agent is its fields, and calls");
}
