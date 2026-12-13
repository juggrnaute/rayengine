// RayEngine - a Rigidbody while playing: its settings, its velocity, and pushing it. Get it as any
// component, `self.Get<ray::Rigidbody>()` or a system's `ray::Rigidbody&` parameter; the object needs a
// Rigidbody component (and a Collider) in the Inspector.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray
{
    // A Rigidbody component: its settings are fields (mass, friction, bounciness, damping: change them
    // while playing; Motion is read only then), and these calls move it. Pushes and velocities are for
    // Moving ones; one Moved By Code goes where its Transform says (move the object instead). The calls
    // do nothing (and Velocity is zero) if physics has no body for it (no Collider, or it failed).
    struct Rigidbody : detail::RigidbodyFields
    {
        // Whether physics is moving it (or it moves with its code): it has a body.
        bool HasBody() const { return rayObject != 0 && detail::g_api && detail::g_api->hasBody(detail::g_api->engine, rayObject) != 0; }

        // How fast it's moving and which way, in metres a second, as of the last physics step.
        Vec3 Velocity() const
        {
            float xyz[3] = { 0.f, 0.f, 0.f };
            if (detail::g_api)
                detail::g_api->velocity(detail::g_api->engine, rayObject, xyz);
            return { xyz[0], xyz[1], xyz[2] };
        }
        // Sets how fast it moves and which way (metres a second): a launch, a stop dead. Wakes it.
        void SetVelocity(const Vec3& velocity) const
        {
            const float xyz[3] = { velocity.x, velocity.y, velocity.z };
            if (detail::g_api)
                detail::g_api->setVelocity(detail::g_api->engine, rayObject, xyz);
        }
        // A steady push, in newtons, for this frame: call it every frame it should keep pushing (a
        // rocket, a wind, a magnet). A heavier body speeds up less from the same force. Wakes it.
        void AddForce(const Vec3& force) const
        {
            const float xyz[3] = { force.x, force.y, force.z };
            if (detail::g_api)
                detail::g_api->push(detail::g_api->engine, rayObject, xyz, 0);
        }
        // A one-off kick, at once (a jump, a hit, an explosion): its velocity changes by
        // impulse / mass, so an impulse of (0, 5, 0) on a 1 kg ball sends it up at 5 metres a second.
        // Wakes it.
        void AddImpulse(const Vec3& impulse) const
        {
            const float xyz[3] = { impulse.x, impulse.y, impulse.z };
            if (detail::g_api)
                detail::g_api->push(detail::g_api->engine, rayObject, xyz, 1);
        }
    };
    // (The engine's: what Rigidbody is, for Get<Rigidbody>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(Rigidbody*) { return &detail::RigidbodyFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(Rigidbody) == sizeof(detail::RigidbodyFields), "a Rigidbody is its fields, and calls");
}
