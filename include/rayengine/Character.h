// RayEngine - a Character while playing: moving it, and whether it stands on the ground. Get it as any
// component, `self.Get<ray::Character>()` or a system's `ray::Character&` parameter; the object needs a
// Character component in the Inspector.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray
{
    // A Character component: its settings are fields (height, radius, step height: read only while
    // playing), and these calls move it. They do nothing (and it reads as standing still, not grounded)
    // if physics has no character for it.
    struct Character : detail::CharacterFields
    {

        // Moves it at `velocity` (metres a second) until physics has stepped: call it every frame
        // it should move, including standing still with gravity pulling (it doesn't fall on its
        // own: add falling speed while it isn't grounded, as the guide's first-person recipe does).
        // It keeps to the ground, walks up steps and slopes, slides along walls and pushes
        // Rigidbodies; it never goes through things.
        void Move(const Vec3& velocity) const
        {
            const float xyz[3] = { velocity.x, velocity.y, velocity.z };
            if (detail::g_api)
                detail::g_api->moveCharacter(detail::g_api->engine, rayObject, xyz);
        }
        // Whether it stands on ground it can walk on (not in the air, not on a slope too steep), as
        // of the last physics step.
        bool IsGrounded() const
        {
            float xyz[3] = { 0.f, 0.f, 0.f };
            int grounded = 0;
            return detail::g_api && detail::g_api->characterState(detail::g_api->engine, rayObject, xyz, &grounded) && grounded != 0;
        }
        // How it actually moved in the last physics step, in metres a second: what Move asked for,
        // less what walls and the ground stopped.
        Vec3 Velocity() const
        {
            float xyz[3] = { 0.f, 0.f, 0.f };
            int grounded = 0;
            if (detail::g_api)
                detail::g_api->characterState(detail::g_api->engine, rayObject, xyz, &grounded);
            return { xyz[0], xyz[1], xyz[2] };
        }
    };
    // (The engine's: what Character is, for Get<Character>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(Character*) { return &detail::CharacterFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(Character) == sizeof(detail::CharacterFields), "a Character is its fields, and calls");
}
