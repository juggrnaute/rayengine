// RayEngine - the scene's particle emitters as the GPU simulates them (particles P1,
// docs/plans/particles.md): which emitters run this frame (on, drawn, within Max Distance of the
// camera), where in the particle pool each keeps its particles (chunks it holds from frame to frame,
// so they stay put), and how many are born this frame and into which slots. No GPU, so it is
// covered by tests; render/ParticlePass does the GPU's part.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "particles/Particles.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"

#include <donut/core/math/math.h>

#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    // An emitter as the scene has it this frame.
    struct EmitterSeen
    {
        uint64_t entity = 0;
        donut::math::float3 position = donut::math::float3(0.f);
        // Its object's axes, unit length (scale left out): particles leave along `up`.
        donut::math::float3 right = donut::math::float3(1.f, 0.f, 0.f);
        donut::math::float3 up = donut::math::float3(0.f, 1.f, 0.f);
        donut::math::float3 forward = donut::math::float3(0.f, 0.f, 1.f);
        // Its settings, with the lengths scaled by its object's scale (2026-11-18: "Particle
        // effects affected by transform scale"): Radius, Speed, Gravity and Turbulence, and the
        // particles' size (`sizeScale`, applied as they're simulated). The cube root of the scale's
        // volume: a non-uniform scale scales them evenly, by its average.
        ParticleEmitter settings;
        float sizeScale = 1.f;
        // The most it keeps alive (its shader's kind: PARTICLE_MAX_SOLID for a solid one, P4).
        uint32_t most = PARTICLE_MAX_PER_EMITTER;
    };

    // Every Particle Emitter that is on, on an object that is drawn, by entity.
    std::vector<EmitterSeen> SceneEmitters(SceneWorld& world);

    // How many slots an emitter keeps: enough for Rate x Lifetime alive at once, in whole chunks
    // (at least one; at most `most`, PARTICLE_MAX_PER_EMITTER unless the kind says fewer).
    uint32_t ParticleCapacity(float rate, float lifetime, uint32_t most = PARTICLE_MAX_PER_EMITTER);
    // The same for an emitter's settings, its bursts' particles alive at once added (P5).
    uint32_t EmitterCapacity(const ParticleEmitter& settings, uint32_t most = PARTICLE_MAX_PER_EMITTER);

    // The reach of the fog's grid made for particles (no Fog in the scene), steady as the camera moves:
    // `wanted` (how far the lit particles and smoke can be from the camera now) rounded up with room to
    // spare, in 10 m steps; `held` (last frame's) kept while `wanted` stays within it and above 60% of
    // it. A reach that changed with every step of the camera moved the grid's slices each frame, so its
    // light's history never held: smoke grainy while the camera moved, not while it turned (the author,
    // 2026-11-02). 0: none held yet.
    float SteadyParticleReach(float wanted, float held);

    // The distance fade: 1 near, falling to 0 over the last fifth of Max Distance; 0 beyond.
    float ParticleDistanceFade(float distance, float maxDistance);

    // Where an emitter's particles can get to (a box in the world): followed through their whole
    // lifetime as the simulation moves them (particles/Simulate.hlsl: their cone, speeds, gravity,
    // drag), with `wind` (the scene Wind's strongest, gusts included, in metres a second) and without
    // it, plus kParticleBoundsMargin for the puffs' own size and Turbulence's wandering. Lit particles'
    // reach (the fog's grid) and the smoke's volume are made from it.
    struct ParticleBox
    {
        donut::math::float3 low = donut::math::float3(0.f);
        donut::math::float3 high = donut::math::float3(0.f);
    };
    inline constexpr float kParticleBoundsMargin = 3.f;
    // The size scale rides in the emitter data's first spare slot (pad0), read by Simulate.hlsl only: a
    // named field in Particles.h would recompile every shader (the path tracer includes it). Name it
    // when Particles.h changes anyway.
    inline void SetParticleSizeScale(shader::ParticleEmitterData& e, float scale) { std::memcpy(&e.pad0, &scale, sizeof(float)); }
    inline float ParticleSizeScale(const shader::ParticleEmitterData& e)
    {
        float scale;
        std::memcpy(&scale, &e.pad0, sizeof(float));
        return scale > 0.f && scale < 1e6f ? scale : 1.f;
    }
    // An object's scale as one number: the cube root of its volume's (1 unscaled; a non-uniform scale's average).
    float UniformScale(const donut::math::affine3& transform);
    ParticleBox ParticleBounds(const shader::ParticleEmitterData& emitter, const donut::math::float3& wind);
    // The scene Wind's strongest (metres a second, gusts and turbulence included) from the engine
    // block's wind values (render/SceneWind).
    donut::math::float3 StrongestWind(const donut::math::float3& direction, float strength, float gustStrength, float turbulence);

    // The smoke volume's memory in bytes (its sums and its texture), FOG_SMOKE_CELLS a side.
    uint64_t SmokeVolumeBytes();

    // The smoke's volume (P3; fog/FogSmoke.hlsl): `cells` cells a side (FOG_SMOKE_CELLS) fixed in the
    // world, over every soft emitter's box (`boxes`), kept within `most` metres of the camera. Each
    // axis has its own cell size (a tall plume gets tall cells, not wide ones), as small as that
    // allows, at least kSmokeSmallestCell (at High; Medium's and Low's in proportion: 0.15 and 0.2 m),
    // in steps of kSmokeCellStep (and its corner on whole cells), so a still emitter's volume doesn't
    // shift from frame to frame.
    struct SmokeVolume
    {
        donut::math::float3 origin = donut::math::float3(0.f);
        uint32_t cells = 0;   // 0: no smoke
        donut::math::float3 cell = donut::math::float3(0.f);
    };
    inline constexpr float kSmokeSmallestCell = 0.1f;
    inline constexpr float kSmokeCellStep = 0.05f;
    SmokeVolume SmokeVolumeFor(const std::vector<ParticleBox>& boxes, const donut::math::float3& camera, float most, uint32_t cells);

    // This frame's work for the simulation and the drawing pass.
    struct ParticlePlan
    {
        std::vector<shader::ParticleEmitterData> emitters;   // `block` is its index; `shader` left to the caller
        std::vector<uint64_t> entities;                      // each one's entity, in the same order
        // Each chunk to simulate and draw: its emitter's index in the high 16 bits, its chunk of the
        // pool in the low (particles/Particles.h).
        std::vector<uint32_t> chunks;
        size_t leftOut = 0;   // emitters that didn't fit in the pool this frame (not drawn)
    };

    // The pool's bookkeeping from frame to frame: which chunks each emitter holds and how many
    // particles it has given off.
    class ParticleBook
    {
    public:
        ParticleBook();

        // This frame's plan for `seen` with the camera at `camera`, `dt` seconds on (0: time stands
        // still: nothing is born or moves). An emitter that isn't seen, is beyond its Max Distance or
        // changed its capacity lets its chunks go (its particles are gone).
        ParticlePlan Update(const std::vector<EmitterSeen>& seen, const donut::math::float3& camera, float dt);
        // Every emitter's particles gone (nothing simulated for a while: the reference renderer, the
        // measurement switch).
        void Clear();

        [[nodiscard]] size_t ChunksUsed() const;

    private:
        struct Held
        {
            uint32_t firstChunk = 0;
            uint32_t chunks = 0;
            double spawned = 0.0;   // particles given off so far (less whole rounds of the slots), and the share of the next one
            uint32_t born = 0;      // particles given off so far (their seeds)
            donut::math::float3 lastPosition = donut::math::float3(0.f);
            bool fresh = true;
            double sinceBurst = 0.0;   // seconds since its last burst (P5)
        };
        bool Allocate(uint32_t chunks, uint32_t& first);
        void Release(const Held& held);

        std::unordered_map<uint64_t, Held> m_held;
        // Emitters that gave their burst at start (P5), while they stay in the scene and on: back
        // within Max Distance, or given new slots, they don't give it again (2026-11-02).
        std::unordered_set<uint64_t> m_started;
        std::vector<bool> m_used;   // a chunk of the pool held
    };
}
