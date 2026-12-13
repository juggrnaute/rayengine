// RayEngine - a Particle Emitter while playing: its settings (Rate, Lifetime, Speed and the rest: change
// them while playing), and starting and stopping its particles, a burst now. Get it as any component:
// `self.Get<ray::ParticleEmitter>()`, `self.GetInChildren<ray::ParticleEmitter>()` (its own, or the
// first on an object below it: a torch's flame), or a system's `ray::ParticleEmitter&` parameter; the
// object needs a Particle Emitter component in the Inspector.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray
{
    // A Particle Emitter component: its settings are fields (rate, lifetime, speed, ...), and these calls
    // start, stop and burst it.
    struct ParticleEmitter : detail::ParticleEmitterFields
    {
        // Starts giving off particles (at its Rate, its Burst first as when it starts), switching it on
        // if it was off.
        void Play() const
        {
            Set(3, 1.f);
            Set(0, 1.f);
        }
        // Stops giving off particles; the ones already given off live out their Lifetime (smoke drifts
        // on, debris lies where it fell). `clear` true: they're gone at once (the emitter switched off).
        void Stop(bool clear = false) const { Set(clear ? 3 : 0, 0.f); }
        // Whether it's giving off particles (switched on, and not stopped).
        bool IsPlaying() const { return Get(0) > 0.5f && Get(2) > 0.5f; }

        // Gives off `count` particles at once, now (an explosion's debris, a footstep's puff), whether
        // it's playing or not; with no count, its Burst setting's. Each costs what one particle does,
        // as long as it lives.
        void Burst(int count = -1) const { Set(2, float(count)); }

    private:
        void Set(int what, float value) const
        {
            if (rayObject != 0 && detail::g_api)
                detail::g_api->particleSet(detail::g_api->engine, rayObject, what, value);
        }
        float Get(int what) const { return rayObject != 0 && detail::g_api ? detail::g_api->particleGet(detail::g_api->engine, rayObject, what) : 0.f; }
    };
    // (The engine's: what ParticleEmitter is, for Get<ParticleEmitter>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(ParticleEmitter*) { return &detail::ParticleEmitterFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(ParticleEmitter) == sizeof(detail::ParticleEmitterFields), "a Particle Emitter is its fields, and calls");
}
