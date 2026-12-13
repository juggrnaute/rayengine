// RayEngine - the cloud panorama (lights and sky K4b-2; decision 0016; docs/research/volumetric-
// clouds.md): the volumetric clouds as the camera sees them, every direction above the horizon,
// marched through the slab with their light (sky/Clouds.hlsli, CloudVolumeLight). One texel in 8 x 8
// a frame (CLOUD_PANORAMA_STEP), the cells in turn, each blended with what it had (half and half) so
// the march's steps don't show as noise; right after the clouds or the sun change, the new ones
// replace the old for a whole round. Every real-time pass reads it (CloudsAlong): the camera's sky,
// sharp reflections, the sky map. RGB: the clouds' light; A: how much of the sky behind still shows.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] clouds

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "SkyParameters.h"

// The clouds' shader lives beside the scene's surface shaders and reads the engine's block (t17) as
// they do; nothing else of the scene is used (as sky/Sky.hlsl).
#define CLOUDS_FULL_SHADER   // (it draws the clouds from their shader: sky/Clouds.hlsli)
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
#include "SceneAccess.hlsli"
#include "pathtrace/ReferenceSteps.h"   // (the blocks' cells' order)

struct CloudPanoramaConstants
{
    float3 camera;          // where the clouds are seen from
    uint turn;              // which cell of each block this frame (ReferenceStepCell)
    float3 sunDirection;    // towards the sun
    uint replace;           // 1: write the new march, else blend it with the old
    float3 sunIrradiance;   // the sun's light arriving above the clouds
    uint frame;             // the march's jitter
    uint step;              // one texel in step x step this frame (CLOUD_PANORAMA_STEP; 4 right after an edit)
    uint flags;             // CLOUD_PANORAMA_HALF, _ODD, _LIGHT_EVERY_STEP, _COARSE_NEAR, _FILL_SHAPE (sky/CloudVolume.h)
    uint freshLow, freshHigh;   // (Fill) the cells of each 8 x 8 block redrawn since it started over
};
VK_PUSH_CONSTANT ConstantBuffer<CloudPanoramaConstants> g_Panorama : register(b0);
RWTexture2D<float4> u_Panorama : register(u0);
// What this frame's march was given and made, for View > Debug > Find Bad Pixels to report (the first
// thread's inputs, and the brightest texel written): SkyPass::CloudPanoramaProbe.
RWByteAddressBuffer u_Probe : register(u1);
// (Fill) for each cell of an 8 x 8 block, its four nearest redrawn cells (render/SceneClouds.h,
// PanoramaFillTable): two words a cell, each offset 16 bits (x + 8, y + 8).
ByteAddressBuffer t_FillTable : register(t2);

static const float c_PanoramaStepLength = 200.0;   // metres between the march's steps (12 to 96 of them)

[numthreads(8, 8, 1)]
void main(uint2 thread : SV_DispatchThreadID)
{
    const uint step = max(g_Panorama.step, 1u);
    // (At half the rate, half the blocks a frame: this frame's every other row of them.)
    const bool half = (g_Panorama.flags & CLOUD_PANORAMA_HALF) != 0u;
    const uint2 block = half ? uint2(thread.x, thread.y * 2u + ((g_Panorama.flags & CLOUD_PANORAMA_ODD) != 0u ? 1u : 0u)) : thread;
    const uint2 pixel = block * step + ReferenceStepCell(g_Panorama.turn, step);
    if (any(pixel >= uint2(CLOUD_PANORAMA_WIDTH, CLOUD_PANORAMA_HEIGHT)))
        return;
    const float2 uv = (float2(pixel) + 0.5) / float2(CLOUD_PANORAMA_WIDTH, CLOUD_PANORAMA_HEIGHT);
    const float3 dir = CloudPanoramaDirection(uv);
    const CloudLayer layer = LoadCloudLayer();
    float3 light = 0.0;
    float clear = 1.0;
    float enter, leave;
    if (layer.on && layer.thickness > 0.0
        && CloudSlabSpan(g_Panorama.camera, dir, layer.altitude, layer.altitude + layer.thickness, enter, leave))
    {
        const float3 origin = g_Panorama.camera;
        const float2 centre = origin.xz;
        const uint steps = clamp(uint(ceil((leave - enter) / c_PanoramaStepLength)), 12u, 96u);   // (12 at least: 40 spent most of its steps in empty sky overhead, 2026-10-24)
        const float dt = (leave - enter) / float(steps);
        const float jitter = NoiseHash31(int3(int2(pixel), int(g_Panorama.frame)));
        // The sky's light on the clouds: from straight up and the horizon under the view (as the layer's).
        const float2 level = length(dir.xz) > 1e-4 ? normalize(dir.xz) : float2(1.0, 0.0);
        const float3 skyLight = 0.5 * (CloudClearSky(layer, float3(0.0, 1.0, 0.0)) + CloudClearSky(layer, float3(level.x, 0.02, level.y)));
        // A texel's width: about a tenth of a degree. Only detail finer than that is left out, not
        // finer than the steps: the shader's finest puffs eat the clouds' edges into wisps (as the
        // reference sees them), and leaving them out would draw softer, fuller clouds; the steps
        // jitter from frame to frame and blend, so they show as no noise.
        const float texelAngle = 0.0018;
        // Long steps through clear sky; at the first cloud a step back and finer steps through it, until
        // three long steps' worth of clear sky again (a thin cloud got only a sample or two: bands across
        // it, 2026-10-24). The fine steps a quarter of the long ones, and shorter on near clouds,
        // CLOUD_NEAR_STEP of the distance: a near cloud's crisp edge, stepped through 50 m at a time, was
        // hit or missed as the steps jittered, a grainy fringe (2026-10-24); a fifth more work.
        // The long steps through clear sky shorter near by too, CLOUD_NEAR_LONG of the distance: a near
        // cloud's thin outer wisps, 200 m steps found them or stepped over them as the steps jittered,
        // and the blend of a texel's last few marches showed that as speckle round the edges (the author,
        // 2026-10-25: "the graininess is also still there, its very noticeable"; tools/cloudsim
        // updates=8 shows it).
        const bool nearSteps = (g_Panorama.flags & CLOUD_PANORAMA_COARSE_NEAR) == 0u;
        float t = enter + jitter * (nearSteps ? min(dt, max(CLOUD_NEAR_LONG * enter, 40.0)) : dt);
        float fineLeft = 0.0;   // (metres of clear sky still to cross in fine steps)
        uint litSteps = 0;
        float3 scattered = 0.0;
        [loop]
        for (uint i = 0; i < 512 && t < leave; ++i)
        {
            const bool fine = fineLeft > 0.0;
            const float fineStep = nearSteps ? min(0.25 * dt, max(CLOUD_NEAR_STEP * t, 4.0)) : 0.25 * dt;
            const float coarse = nearSteps ? min(dt, max(CLOUD_NEAR_LONG * t, 40.0)) : dt;
            const float stepLength = fine ? fineStep : coarse;
            const float3 p = origin + dir * t;
            const float density = CloudDensityAt(layer, p, centre, t * texelAngle, false);
            if (!(density > 0.0))
            {
                if (fine)
                    fineLeft -= stepLength;
                t += stepLength;
                continue;
            }
            const float clearRun = min(3.0 * dt, 24.0 * fineStep);
            if (!fine)
            {
                fineLeft = clearRun;
                t = max(t - coarse, enter);
                continue;
            }
            fineLeft = clearRun;
            const float sigma = density * CLOUD_EXTINCTION;
            // In thin cloud, a longer step: until it dims the light by about CLOUD_THIN_STEP_DEPTH, at most
            // CLOUD_THIN_STEP_MOST times as long. See-through clouds (Density 1 since 2026-10-26) let the
            // march go through every cloud on the way instead of stopping at the first, three times the
            // work; their thin insides change little over a short step (tools/cloudsim: the same picture,
            // a third of the work).
            const float taken = stepLength * clamp(CLOUD_THIN_STEP_DEPTH / max(sigma * stepLength, 1e-6), 1.0, CLOUD_THIN_STEP_MOST);
            t += taken;
            const float through = exp(-sigma * taken);
            // The step's light: what scatters towards the viewer, over the step, dimmed by the cloud
            // before it (the step's exact integral, Hillaire 2016). Worked out afresh every other step,
            // and kept once less than CLOUD_LIGHT_KEEP of the sky behind shows through: it changes
            // little from one step to the next, and once the cloud is that thick what's behind adds
            // little. Its look-ups (towards the sun, and up) were three quarters of the panorama's time
            // (the author's measurement, 2026-10-24); kept this way, a third as many, the picture the same
            // within a few levels in 255 (tools/cloudsim).
            const bool every = (g_Panorama.flags & CLOUD_PANORAMA_LIGHT_EVERY_STEP) != 0u;
            if (every || (litSteps % 2u == 0u && clear >= CLOUD_LIGHT_KEEP))
                scattered = CloudVolumeLight(layer, p, centre, dir, g_Panorama.sunDirection, g_Panorama.sunIrradiance, skyLight);
            ++litSteps;
            const float thin = 1.0 - CLOUD_THIN_DARKENING * (1.0 - min(density * CLOUD_THIN_FULL, 1.0));   // (CloudVolume.h)
            light += clear * CLOUD_ALBEDO * scattered * thin * (1.0 - through);
            clear *= through;
            if (clear < 0.003)
            {
                clear = 0.0;
                break;
            }
        }
    }
    // A flat shader's layer (Clouds Simple, 2026-10-26): drawn here too, so the real-time passes only
    // read this picture (worked out per pixel there it cost the G-buffer pass about 2 ms, the author).
    if (layer.on && !(layer.thickness > 0.0))
    {
        const CloudsSeen flat = CloudsFlatAlong(layer, g_Panorama.camera, dir, 0.0018, g_Panorama.sunDirection, g_Panorama.sunIrradiance);
        light = flat.light;
        clear = flat.clear;
    }
    // A high flat layer (the Clouds shader's Cirrus), behind the slab's clouds.
    if (layer.on && layer.thickness > 0.0 && clear > 0.0)
    {
        const float2 level = length(dir.xz) > 1e-4 ? normalize(dir.xz) : float2(1.0, 0.0);
        const float3 skyLight = 0.5 * (CloudClearSky(layer, float3(0.0, 1.0, 0.0)) + CloudClearSky(layer, float3(level.x, 0.02, level.y)));
        const CloudsSeen high = CloudHighAlong(layer, g_Panorama.camera, dir, 0.0018, g_Panorama.sunDirection, g_Panorama.sunIrradiance, skyLight);
        light += clear * high.light;
        clear *= high.clear;
    }
    float4 result = float4(light, clear);
    if (any(isnan(result)) || any(isinf(result)))
        result = float4(0.0, 0.0, 0.0, 1.0);
    result.rgb = min(result.rgb, 60000.0);
    if (all(thread == 0u))
    {
        const float2 probeLevel = length(dir.xz) > 1e-4 ? normalize(dir.xz) : float2(1.0, 0.0);
        u_Probe.Store4(0, asuint(float4(g_Panorama.sunIrradiance, g_Panorama.sunDirection.y)));
        u_Probe.Store4(16, asuint(float4(CloudClearSky(layer, float3(0.0, 1.0, 0.0)), float(layer.clearSky))));
        u_Probe.Store4(32, asuint(float4(CloudClearSky(layer, float3(probeLevel.x, 0.02, probeLevel.y)), layer.on ? 1.0 : 0.0)));
        u_Probe.Store4(48, asuint(result));
    }
    uint before;
    u_Probe.InterlockedMax(64, asuint(max(max(result.r, result.g), result.b)), before);
    if (g_Panorama.replace == 0)
        result = lerp(u_Panorama[pixel], result, 0.5);
    u_Panorama[pixel] = result;
}

// Right after the sun or the clouds change, the texels not redrawn since show the old look among the
// new: a grid of dots for about a second, while the sun is dragged fast (2026-10-26). Each of
// them takes the new look from its four nearest redrawn texels instead (closer ones counting more),
// run after the march while a round is under way. The sun moved: only the light changed, so a texel
// keeps its own shape (how much sky shows) and takes their light for each unit of cloud; the clouds
// changed (CLOUD_PANORAMA_FILL_SHAPE): their shape too. A little soft until the round ends, never
// dotted (tools/cloudsim/redraw.py: within a few levels in 255 of the whole sky redrawn).
[numthreads(8, 8, 1)]
void Fill(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(CLOUD_PANORAMA_WIDTH, CLOUD_PANORAMA_HEIGHT)))
        return;
    const uint at = (pixel.y % CLOUD_PANORAMA_STEP) * CLOUD_PANORAMA_STEP + pixel.x % CLOUD_PANORAMA_STEP;
    const uint freshWord = at < 32u ? g_Panorama.freshLow : g_Panorama.freshHigh;
    if (((freshWord >> (at % 32u)) & 1u) != 0u)
        return;   // (redrawn since: it is the new look)
    const uint2 words = t_FillTable.Load2(at * 8u);
    float3 light = 0.0;
    float cloud = 0.0, total = 0.0;
    [unroll]
    for (uint i = 0; i < 4u; ++i)
    {
        const uint packed = (i < 2u ? words.x : words.y) >> (16u * (i % 2u));
        const int2 offset = int2(int(packed & 0xFFu), int((packed >> 8u) & 0xFFu)) - int(CLOUD_PANORAMA_STEP);
        // (Round the panorama's sides, which meet; stopped at its top and bottom.)
        const int2 from = int2((int(pixel.x) + offset.x + CLOUD_PANORAMA_WIDTH) % CLOUD_PANORAMA_WIDTH,
            clamp(int(pixel.y) + offset.y, 0, int(CLOUD_PANORAMA_HEIGHT) - 1));
        const float4 near = u_Panorama[uint2(from)];
        const float weight = 1.0 / max(float(dot(offset, offset)), 1.0);
        light += weight * near.rgb;
        cloud += weight * (1.0 - near.a);
        total += weight;
    }
    float4 own = u_Panorama[pixel];
    if ((g_Panorama.flags & CLOUD_PANORAMA_FILL_SHAPE) != 0u)
        own = float4(light, total - cloud) / total;
    else if (cloud > 1e-3 * total)
        own.rgb = light / cloud * (1.0 - own.a);   // (their light for each unit of cloud, on its own cloud)
    u_Panorama[pixel] = own;
}
