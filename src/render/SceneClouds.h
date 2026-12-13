// RayEngine - the scene's clouds, as the renderers take them (lights and sky K4a): the first Clouds
// that is on, on an entity that is drawn, and the engine's block every pass reads them from
// (shaders/surface/EngineBlock.h, shaders/sky/Clouds.hlsli). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "scene/SceneWorld.h"
#include "surface/EngineBlock.h"

#include <json/json.h>

namespace ray
{
    struct SceneCloudSettings
    {
        bool enabled = false;               // false: no clouds
        Guid shader;                        // its Clouds shader; null: Clouds Simple
        Json::Value settings;               // the shader's settings the Clouds hold (decision 0006), by property name
        float altitude = 2000.f;
        float thickness = 2500.f;           // a volumetric shader's slab (decision 0016)
        float shadows = 1.f;
    };

    // No clouds (enabled false) when there are none. `count` (optional) gets how many are on.
    SceneCloudSettings SceneClouds(SceneWorld& world, size_t* count = nullptr);

    // The clouds' words of the engine's block: `shader` the Clouds shader's number (CLOUD_SHADER_NONE:
    // no clouds, as when `clouds` isn't enabled), `clearSkyTexture` the bindless index of the sky
    // without clouds (-1: none), `volumetric` whether the shader fills a slab (its Thickness then;
    // else 0: a flat layer).
    void SetEngineClouds(shader::EngineBlock& block, const SceneCloudSettings& clouds, uint32_t shader, int clearSkyTexture,
        bool volumetric = false);

    // The clouds' shadow map (SkyPass): `texture` its bindless index (-1: none, the shader is run for
    // each ray instead), over a square `size` metres across of the layer where the sun's rays from
    // round `camera` cross it (`sunDir` towards the sun), its middle moved in whole texels (`texels`
    // across) so the shadows don't crawl as the camera moves. No sun above the horizon: no map.
    void SetEngineCloudShadows(shader::EngineBlock& block, int texture, uint32_t texels, float size, const donut::math::float3& camera,
        const donut::math::float3& sunDir);
    inline constexpr float kCloudSkyRedrawsPerSecond = 4.f;   // the sky map's clouds, while they drift
    inline constexpr float kCloudShadowArea = 12000.f;   // metres across: shadows fade out past about 5 km from the camera

    // The first block of the materials' buffer as the GPU reads it: the engine's values, then the
    // clouds' shader's (the first kCloudBlockWords words of its block) at CLOUD_BLOCK_OFFSET.
    SurfaceBlock MakeEngineBlock(const shader::EngineBlock& engine, const SurfaceBlock* clouds);

    // A number that changes whenever what the clouds look like does (the block's clouds and their
    // shader's values; not the time, nor where the shadow map is): the sky pass draws its map again
    // for a new one.
    uint32_t CloudVersion(const SurfaceBlock& engineBlock);

    // The clouds' baked noise (K4b-2b; shaders/surface/CloudNoise.hlsli): their two 3D textures' bindless
    // numbers into the clouds' block's second word (the shape's in its low half, the detail's in its
    // high half; -1, or past 16 bits: not made, 0xFFFF). Every pass reads the clouds' block there.
    void SetCloudNoise(SurfaceBlock& engineBlock, int shapeTexture, int detailTexture);

    // ---- The cloud panorama (lights and sky K4b-2; render/SkyPass, shaders/sky/CloudPanorama.hlsl) ----

    // Its pass's push constants, as the shader declares them.
    struct PanoramaConstants
    {
        donut::math::float3 camera;
        uint32_t turn;
        donut::math::float3 sunDirection;
        uint32_t replace;
        donut::math::float3 sunIrradiance;
        uint32_t frame;
        uint32_t step;      // one texel in step x step marched this frame (CLOUD_PANORAMA_STEP, or fewer right after an edit)
        uint32_t flags;     // CLOUD_PANORAMA_HALF (with CLOUD_PANORAMA_ODD), _LIGHT_EVERY_STEP, _COARSE_NEAR, _FILL_SHAPE
        uint32_t freshLow, freshHigh;   // (Fill) the 8 x 8 cells redrawn since it started over (PanoramaCellsMarched)
    };
    static_assert(sizeof(PanoramaConstants) == 64, "PanoramaConstants: as sky/CloudPanorama.hlsl lays them out");

    // A number that changes whenever what the panorama shows does, the camera's place aside: the
    // clouds (CloudVersion), the sun.
    uint32_t PanoramaKey(const SurfaceBlock& engineBlock, const donut::math::float3& sunDir, const donut::math::float3& sunIrradiance);

    // What the panorama's pass does this frame: start over (new clouds or sun, `key` against `lastKey`,
    // or the camera moved far), march a share of it, and whether that replaces what was there (the
    // first round after starting over) or blends with it. Still clouds (not `moving`) stop being
    // marched once settled: `settledRounds` rounds of CLOUD_PANORAMA_STEP^2 frames.
    struct PanoramaPlan
    {
        bool startOver = false;
        bool march = false;
        bool replace = false;
    };
    // The clouds' cover map (sky/CloudCover.hlsl; CLOUD_COVER_* in sky/CloudVolume.h): one copy read by
    // the passes, a second being made a few rows a frame, which takes over once finished.
    struct CloudCoverCopy
    {
        bool made = false;              // finished (the one read), or being made (the other)
        donut::math::float2 centre = donut::math::float2(0.f);   // the world's x, z at its middle
        float time = 0.f;               // the clouds' time it's made for
        uint32_t key = 0;               // the clouds' settings it's made for (CloudVersion)
    };
    // How long a cover map is kept while the clouds drift (seconds of the clouds' time): the wind
    // carries them under CLOUD_COVER_MOVE in that even at 100 m/s, times a layer's 1.3.
    inline constexpr float kCloudCoverKeepSeconds = 60.f;
    // What to do this frame: `ready` is the copy read, `making` the one being made (made: false while
    // rows are left). Wanted: the clouds' shader has a cover map (`covermap`) and they are marched.
    struct CloudCoverPlan
    {
        bool dropReady = false;   // the copy read is wrong now (the settings changed, or none is wanted): stop reading it
        bool start = false;       // start making a new one, for `key`, round the camera, at `time`
    };
    CloudCoverPlan PlanCloudCover(bool wanted, uint32_t key, const donut::math::float2& camera, float time, const CloudCoverCopy& ready,
        bool makingOne, const CloudCoverCopy& making);

    // Whether the sky pass draws the cloud panorama this frame: any clouds' shader with a panorama to
    // draw into, flat ones too since 2026-10-26 (it was for volumetric ones only, and a flat shader's
    // panorama, never drawn, read as cloud everywhere: a black sky, 2026-10-26).
    inline bool CloudPanoramaDrawn(const shader::EngineBlock& block)
    {
        return block.cloudShader != CLOUD_SHADER_NONE && block.cloudPanoramaTexture >= 0;
    }

    // `framesPerTurn`: 2 when redrawn at half the rate (View > Debug > Cloud Redraw: each cell's turn
    // takes two frames, half the blocks each), so a round is twice the frames.
    PanoramaPlan PlanCloudPanorama(uint32_t key, uint32_t lastKey, uint32_t framesMarched, bool moving, bool cameraMoved,
        uint32_t settledRounds = 4, uint32_t framesPerTurn = 1);

    // ---- Filling in while it's redrawn (2026-10-26: the dots while the sun is dragged) ----
    // The panorama is redrawn one texel in `step` x `step` a frame; right after the sun or the clouds
    // change, the texels not yet redrawn showed the old look among the new, a grid of dots for about a
    // second. Now each of them takes the new look from the nearest texels redrawn since (sky/
    // CloudPanorama.hlsl, Fill), so the sky is a little soft for a moment instead of dotted.

    // The cells of every 8 x 8 block (CLOUD_PANORAMA_STEP) a march at `turn` with `step` (8, or 4 when
    // quick) redraws: bit y * 8 + x. With step 4, four of them (one in each 4 x 4 quarter).
    uint64_t PanoramaCellsMarched(uint32_t turn, uint32_t step);

    // For each cell of an 8 x 8 block not in `fresh` (bit y * 8 + x), the four nearest cells that are,
    // in its own block or the next ones (as offsets, -8 to 8): two words a cell, each offset 16 bits
    // (x + 8 in the low byte, y + 8 in the high). The cells in `fresh` get zeros (not read).
    inline constexpr size_t kPanoramaFillWords = 128;
    void PanoramaFillTable(uint64_t fresh, uint32_t table[kPanoramaFillWords]);

    // Whether the sun has moved far enough since `then` for the redraw to go quick (one texel in 4 x 4
    // a frame, the sky in 16 frames, as after an edit): more than kPanoramaQuickSunDegrees. A sun moved
    // slowly (a day going by) goes on being redrawn at the usual rate.
    inline constexpr float kPanoramaQuickSunDegrees = 1.f;

    // A moving sun (a time of day the game runs, 2026-10-27: the player's clouds flickered
    // between sharp and grainy, the panorama starting over whenever the sun moved a little: each start
    // a fresh, unblended round). How the panorama follows it depends on how fast it moves in a frame:
    // - slowly (less than kPanoramaSunFastDegrees a frame, its light by less than kPanoramaSunFastLight):
    //   no start over; the march goes on with the new sun and blends it in, its light a round behind;
    // - fast (dragged in the editor), set or risen: started over (and quick, filled in: as before).
    inline constexpr float kPanoramaSunFastDegrees = 0.1f;
    inline constexpr float kPanoramaSunFastLight = 0.05f;
    // Whether `now` (direction, light) differs from `then` by more than `degrees` or by more than
    // `lightShare` of its light; a sun set or risen (no light either side) always counts.
    bool PanoramaSunChanged(const donut::math::float3& nowDirection, const donut::math::float3& nowLight,
        const donut::math::float3& thenDirection, const donut::math::float3& thenLight, float degrees, float lightShare);
    bool PanoramaSunMovedFar(const donut::math::float3& now, const donut::math::float3& then);
}
