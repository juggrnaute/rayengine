// RayEngine - the froxel fog passes' constants (step F2 of the fog spike).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_FOG_PASS_PARAMETERS_H
#define RAY_FOG_PASS_PARAMETERS_H

#ifdef __cplusplus
#include <cstdint>
#endif
#include "LightingParameters.h"   // CameraConstants, TriangleLight

#ifdef __cplusplus
namespace ray::shader
{
#endif

struct FogPassConstants
{
    CameraConstants camera;
    CameraConstants prevCamera;
    FogConstants fog;
    uint3 gridSize;         // cells across, down, and slices
    uint  frameIndex;
    uint  lightCount;       // emissive triangles in the light list
    uint  historyValid;     // 0: last frame's grid isn't usable (resized, settings changed)
    float temporalAlpha;    // how much of this frame goes into the running result
    uint  candidates;       // lights tried per sample (one kept, shadow-tested)
    uint  samples;          // samples per cell per frame, each at its own point with its own shadow ray
    uint  debugMode;        // FOG_DEBUG_*: 0 the fog as shown; else one of the fog debug views
    uint  sceneMoving;      // 1: something moved in the last half second (FogHistoryAlpha applies, F4d)
    uint  skipHidden;       // 1: t_TileDepth holds this frame's farthest surfaces (FogTileDepth); skip cells behind them (F4e)
    SunConstants sun;       // the sun (lights and sky L1): every sample takes it too, with its own shadow ray
    // Spray and mist over the surf (water realism R5; water/Spray.h): the spray grid's corner, and
    // whether it holds any (FogCommon.hlsli's SprayAt reads t_Spray).
    float3 sprayOrigin;
    uint  sprayOn;
    // The sky's light (FogLight's SampleSky: t_SkyEnvironment, the sky with its clouds), 1: on (all
    // round, dimmed by what the fog absorbs); 2: as before 2026-11-13 (the upper half, dimmed by all
    // the fog: View > Debug > Measurements > Fog Sky Light, Single Bounce); 3: per ray, all round (#392:
    // ... > Fog Sky Light, Per Ray). Off without a lit sky, or
    // with View > Debug > Measurements > Fog Without Sky Light.
    uint  skyLight;
    // Lit particles (particles P2a; fog/FogParticles.hlsl): 1, the cells they're in (t_ParticleCells)
    // are lit even where there's no fog.
    uint  particlesOn;
    uint  particleChunks;   // chunks of the particle pool to mark (as the simulation's chunk list)
    // Smoke (particles P3; fog/FogSmoke.hlsl): 1, soft particles were added to the smoke's volume this
    // frame (t_SmokeVolume): lit, self-shadowed and drawn with the fog.
    uint  smokeOn;
    // The smoke's volume: smokeCells (particles/Particles.h, FOG_SMOKE_CELLS) cells a side, fixed in the
    // world (round the smoke's emitters, made again each frame), its corner and its cells' size in
    // metres along x, y and z (a box: a tall plume's cells are taller than they're wide).
    float3 smokeOrigin;
    uint smokeCells;
    float3 smokeCell;
    uint volumeCount;       // Volumes to look through (fog/VolumeBoxes.hlsli; 0: none)
};

// The fog debug views (View > Show; DebugView in src/Options.h), for finding where noise comes from.
#define FOG_DEBUG_NONE 0
#define FOG_DEBUG_THIS_FRAME 1   // this frame's light only: no firefly rejection, blur or blend
#define FOG_DEBUG_SPIKES 2       // like THIS_FRAME, and each column shows its cell that stands out most
#define FOG_SPIKE_RATIO 4.0      // the spikes view ranks cells by their light over this many times their neighbours' average

// The cell of this frame's raw light that stands out most from its 26 neighbours (FOG_DEBUG_SPIKES):
// one per column from FogIntegrate, then the whole grid's from FogSpikeReduce, read back by the CPU.
struct FogSpike
{
    float ratio;            // its light over its neighbours' average (1e6: alone in the dark; 0: no light anywhere)
    float luminance;        // its light
    float othersMax;        // the brightest neighbour's
    float through;          // how many of its shadow rays got through (of `samples`)
    uint3 cell;
    float sigmaT;           // the fog's extinction there
    float3 position;        // the cell's centre in the world
    float distance;         // from the camera, metres
    float excess;           // its light over FOG_SPIKE_RATIO x the average
    float othersMean;       // its neighbours' average
    float pad0;
    float pad1;
};

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_FOG_PASS_PARAMETERS_H
