// RayEngine - the scene's simulated ocean (the Water shader, docs/research/water-realism.md, R1): the
// first Water on whose shader is `simulated`, its waves' settings (the shader's engine properties,
// and the scene's Wind for the chop), and the starting waves the GPU moves every frame
// (shaders/water/OceanSpectrum.h, render/OceanPass). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "scene/SceneWorld.h"
#include "surface/EngineBlock.h"
#include "water/Ripples.h"

#include <unordered_map>
#include <vector>
#include "water/OceanSpectrum.h"

#include <donut/core/math/math.h>
#include <algorithm>
#include <array>
#include <vector>

namespace ray
{
    // What shapes the sea. Read from a `simulated` shader's settings by these property names (the
    // engine's, as Haze is for `atmosphere`): SwellHeight, SwellLength, SwellDirection, SceneWind,
    // WindSpeed, WindDirection, Fetch, Choppiness, Whitecaps, FoamLifetime, ShoreWaves, Surf, SprayAmount, Caustics. Directions are degrees the way the waves travel,
    // as the Wind's: 0 towards +Z, 90 towards +X.
    struct OceanSettings
    {
        bool enabled = false;
        float swellHeight = 0.25f;      // metres, crest to trough of the significant swell (0: none)
        float swellLength = 40.f;       // metres between crests (2026-10-23: 40 by default)
        float swellDirection = 0.f;
        float windSpeed = 6.f;          // metres a second (from the scene's Wind when it's used)
        float windDirection = 0.f;
        float fetch = 0.25f;              // kilometres of open water the wind has blown over
        float choppiness = 0.8f;        // 0 round waves to about 1.5 sharp crests (sideways movement)
        // Living foam (R3): how readily folding crests make it (0 none; water/Foam.h's FoamThreshold)
        // and the seconds it lasts (fading to about a third). Whitecaps, FoamLifetime.
        float whitecaps = 0.5f;
        float foamLifetime = 0.5f;
        // Waves feeling the bottom (R4a): on or off (ShoreWaves), and the water's level (its entity's
        // height: where the depths are measured from).
        bool shoreWaves = true;
        float waterLevel = 0.f;
        // The swash (R4b): the water running up the beach and back, on or off (Surf; only with
        // Shore Waves, whose waves drive it).
        bool surf = true;
        // Spray and mist over the surf (R5): how much (SprayAmount, 0 to 4; 0 none; only with Shore
        // Waves, whose breaking waves make it).
        float sprayAmount = 1.f;
        // Caustics (R6): the light the waves gather and spread on what's under the water (Caustics).
        bool caustics = true;
        // Wakes: things moving through the water push it about (Wakes; water/Ripples.h).
        bool wakes = true;
        // How much foam a wake churns up (Wake Foam, 0 to 2; 0 none): 2026-11-25, of the first
        // amount: "overly aggressive ... maybe a tunable knob in the water component?"
        float wakeFoam = 0.5f;
        // How much of the waves the shading draws far off (WaveDetail, 0 to 1; 2026-10-22: "I
        // care more about accurate reflections than shimmer"): 1 all of them at every distance (each
        // pixel a real facet, the frames adding up the sun's flashes, as the reference does); 0 only
        // what a pixel can hold (no shimmer, the rest as the averaged glitter).
        float waveDetail = 0.5f;   // (2026-10-22, after seeing 1: half)
        // The sun's glitter as separate sparks near the camera (Glints, water R8e; 2026-10-23:
        // "with a toggle to turn it on/off for sure"); off: the smooth average everywhere.
        bool glints = true;
        // The sand the swash's water has covered left wet, drying over about twenty seconds (Wet Sand,
        // decision 0015; 2026-10-23: "let's try option 1"): the engine darkens and glosses
        // the ground there. Only with Surf (the swash).
        bool wetSand = true;
        bool operator==(const OceanSettings&) const = default;
    };

    // A `simulated` shader's settings, the chop from the scene's Wind (`block`'s, SceneWind: its
    // direction, and its Strength as 1.5 m/s a unit) unless the shader's SceneWind is off.
    OceanSettings OceanSettingsFrom(const ShaderHeader& header, const MaterialValues& values, const shader::EngineBlock& wind);

    // The first Water that is on, drawn, and on a `simulated` shader (`library` decides which are);
    // none: enabled false. `count` (optional) gets how many are on.
    OceanSettings SceneOcean(SceneWorld& world, const SurfaceShaderLibrary& library, const shader::EngineBlock& wind, size_t* count = nullptr);

    // The energy of the sea (its height's variance, m^2) at frequency `omega`, all directions: the swell's
    // and the wind sea's spectra added. 4 x the square root of its integral is the significant wave height.
    float OceanFrequencySpectrum(const OceanSettings& settings, float omega);

    // Cascade `cascade`'s starting waves: OCEAN_N x OCEAN_N cells, row by row (z, then x), each its wave
    // h0(k) and the complex conjugate of the opposite cell's (x, y and z, w: OceanEvolve's input).
    // The same `seed`, the same sea.
    std::vector<donut::math::float4> OceanStartingWaves(const OceanSettings& settings, int cascade, uint32_t seed = 1);
    // The few numbers the GPU makes a cascade's starting waves from (water/OceanStart.hlsl), the same
    // as OceanStartingWaves uses: cheap, so the wind can change every frame.
    shader::OceanSpectrumParameters OceanSpectrumFrom(const OceanSettings& settings, int cascade, uint32_t seed = 1);
    // The capillary ripples' slopes' covariance (x x, z z, x z): the waves shorter than the finest
    // cascade's, which no level ever draws (water R7: without them the sun's glitter stopped short of
    // the camera, a few lone glints nearer). From the wind's speed (none in calm air) and its way.
    donut::math::float3 OceanCapillarySlopes(const OceanSettings& settings);
    // The tests' copy of the scale surface/Ocean.hlsli's OceanUnseenSlopes gives the glitter's slopes:
    // the measured sea's mean square slope (OceanMeasuredSlopes) over the simulated one's, capillary
    // ripples included, where that is steeper; else 1.
    float OceanGlitterScale(const OceanSettings& settings);
    // The swell's own mean square slope (Cox and Munk measured wind seas: the glitter's target is
    // theirs for the wind plus the swell's).
    float OceanSwellSlopes(const OceanSettings& settings);
    // Whether the sea's change from `before` to `after` is the wind's alone, a little (a few degrees, a
    // few tenths of a metre a second: as when it changes over time while playing): last frame's waves
    // still stand for the sea's motion. Anything else is a new sea.
    bool OceanChangeIsContinuous(const OceanSettings& before, const OceanSettings& after);
    // The tests' copy of the GPU's glitter table (water R7): for each smaller level of a cascade's
    // textures, the slopes' covariance (x x, z z, x z) of every wave that level averages away.
    std::array<donut::math::float3, OCEAN_LOG2_N + 1> OceanUnseenSlopeTable(const OceanSettings& settings, int cascade, uint32_t seed = 1);

    // Wakes (water/Ripples.h): the things pushing the water now, from the boxes round what moves
    // (`boxes`: each with whose it is; PhysicsWorld::MovingBodies). Those crossing the water's surface
    // (its `level`, give or take `reach` metres for the waves) count, the nearest `centre` first,
    // RIPPLE_MAX_BODIES at most; each one's speed is how far its box's middle went since the last call
    // (`last` keeps where each was; `dt` seconds ago), none for one new, or moved further than a thing
    // moves in a frame (put somewhere by code: no wave for that).
    // The wakes' area's corner for a camera at `camera`: centred on it, moving RIPPLE_MOVE cells at a time.
    donut::math::float2 WakeOriginFor(const donut::math::float3& camera);
    // How many steps a frame of `dt` seconds takes, and how long each is (RIPPLE_STEP at most;
    // kWakeMostSteps at most: a slow frame slows the waves rather than shaking them). 0 for no time.
    inline constexpr int kWakeMostSteps = 4;
    int WakeStepsFor(float dt, float& each);
    // Seconds the waves are stepped on after the last thing left the water (they have died by then).
    inline constexpr float kWakeSettle = 8.f;
    struct WakeBox
    {
        uint64_t object = 0;
        donut::math::float3 min = { 0.f, 0.f, 0.f }, max = { 0.f, 0.f, 0.f };
    };
    std::vector<shader::RippleBody> WakeBodies(const std::vector<WakeBox>& boxes, float level, float reach, const donut::math::float2& centre,
        float dt, std::unordered_map<uint64_t, donut::math::float2>& last);

    // The bounces paths take from what's seen through water (water R7, each Water's Underwater
    // Bounces): the lowest any Water that's on sets, 0 if none sets one (the global Bounces).
    uint32_t SceneUnderwaterBounces(SceneWorld& world);
    // What the renderer uses: `underwater` (0: global), never more than `global`.
    inline uint32_t EffectiveUnderwaterBounces(uint32_t underwater, uint32_t global)
    {
        return underwater == 0 ? global : std::min(underwater, global);
    }
}
