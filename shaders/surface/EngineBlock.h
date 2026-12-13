// RayEngine - the engine's block: the first block of the materials' property buffer
// (SurfaceProperties.hlsli, t17), written by the editor every frame. What every surface shader can
// read besides its material's own values: the time and the scene's Wind (Deform D1; the author,
// 2026-10-16: the Wind component's values are global shader parameters); and the clouds, which
// every pass that sees the sun or the sky reads from here (lights and sky K4a). The sky pass's
// property buffer starts with the same block. Shared by C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_ENGINE_BLOCK_H
#define RAY_ENGINE_BLOCK_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

struct EngineBlock
{
    float time;             // seconds since the editor started (frozen while the reference accumulates)
    float previousTime;     // last frame's (Lean's motion vectors)
    // The volumetric clouds' cover map (2026-10-24; sky/CloudCover.hlsl, surface/CloudNoise.hlsli's
    // CloudCoverRead): the world's x and z at its middle (it spans CLOUD_COVER_SPAN metres across).
    float2 cloudCoverCentre;
    float3 windDirection;   // the way the wind blows: unit length, level (y = 0); 0 with no wind
    float windStrength;     // the Wind's Strength
    float gustStrength;
    float gustSize;         // metres
    float gustSpeed;        // metres a second
    float turbulence;       // 0 to 1
    // The clouds (lights and sky K4a; sky/Clouds.hlsli): the Clouds component's, for every pass
    // that sees the sky or the sun. Their shader's own values follow at CLOUD_BLOCK_OFFSET.
    uint cloudShader;       // the Clouds shader's number; CLOUD_SHADER_NONE: no clouds
    float cloudAltitude;    // metres above y = 0
    float cloudShadows;     // 0 to 1: how much of the sun the clouds' shadows take
    int clearSkyTexture;    // the sky without its clouds (SkyPass), a bindless texture; -1: none
    int cloudShadowTexture; // the clouds' shadow map (SkyPass: their density over a square of the
                            // layer, drawn each frame), a bindless texture; -1: none (shadows run the shader)
    float cloudShadowSize;  // metres of the layer it covers, across
    float2 cloudShadowCenter; // the layer's x and z at its middle
    // The simulated ocean (Water Realistic, R1; surface/Ocean.hlsli): its cascades' textures, bindless
    // (render/OceanPass): this frame's displacement and slopes, and last frame's displacement (the
    // deform pass moves vertices for last frame's time too). oceanCascades 0: no simulated ocean;
    // else its low byte the cascades' count and bits 8 and 9 the rings' detail (OceanRingQuads: the
    // detail the tiles were made at). From bit 12 up (OCEAN_WAKE_SHIFT, water/Ripples.h): the wakes' map (water/Ripples.h,
    // surface/Ocean.hlsli's OceanWake), a bindless texture's number plus 1; 0: none (nothing in the
    // water lately, or the Water's Wakes off). Here, and its corner in the map's own first texels,
    // because this block has no word to spare (256 bytes, the clouds' values after).
    uint oceanCascades;
    int oceanDisplacement[3];
    int oceanSlopes[3];
    int oceanPrevious[3];
    // Where the Ocean's rings of tiles are centred (x, z; they follow the camera in steps of a tile),
    // so the waves can meet across rings of different detail (surface/Ocean.hlsli,
    // OceanRingOffset); x 1e30 or more: no rings (a Plane, or no Ocean).
    float2 oceanCentre;
    // Living foam (water realism R3; water/Foam.h, surface/Ocean.hlsli's OceanFoam): its texture
    // (bindless; -1 none), the still water's x, z at its corner, and how far the water has drifted
    // (metres, x and z, wrapped round every 4 km: the foam's pattern drifts with it).
    int foamTexture;
    float cloudCoverTime;   // the clouds' time (CloudInput.time) the cover map was made for
    float2 foamOrigin;
    float2 foamDrift;
    int cloudCoverTexture;  // the cover map, a bindless texture; -1: none (the shader works its cover out itself)
    // Decals (D1, decision 0019): where the scene's decals start in this buffer, in bytes (after the
    // materials' blocks: scene/DecalGrid's PackDecalGrid); 0: none. Read by SceneAccess.hlsli's ApplyDecals.
    uint decalsAt;
    // Waves feeling the bottom (water realism R4a; water/Shore.h, surface/Ocean.hlsli's OceanShore):
    // the shore map's texture (bindless; -1 none), the water's level, the map's corner, the swell's
    // turning rate (radians a second) and deep-water amplitude (metres), and the way it comes (x, z).
    // (With water/Shore.h's SHORE_TEXTURE_PLAIN set in it: Tests > Shore Map Blended Plainly, a measurement.)
    int shoreTexture;
    float waterLevel;
    float2 shoreOrigin;
    float shoreOmega;
    float shoreAmplitude;
    float2 shoreSwellWay;
    // The swash (water realism R4b; water/Swash.h, surface/Ocean.hlsli's OceanSwashAt): the map of the
    // shallow water simulated over the beach round the camera (bindless; -1 none) and its corner; and
    // with Surf on, where the swell first breaks (Shore.h's ShoreBreakingDepth; 0: Surf off, no
    // curling lips, R4c): where the swash takes over from the shore's waves (Swash.h's SwashShare).
    int swashTexture;
    float breakingDepth;
    float2 swashOrigin;
    // Caustics (water realism R6; water/Caustics.h, surface/Ocean.hlsli's OceanCaustics): 1 with the
    // Water's Caustics on, 0 off; the map of the light on the bottom (bindless; -1 none: CausticsPass)
    // and its corner; and the way to the sun (unit length), whose light alone takes it.
    float caustics;
    int causticTexture;
    float2 causticOrigin;
    float3 causticSun;
    float causticSunCos;    // the cosine of the sun's disc's radius and a little: rays nearer its way than this are its light
    // The sun's glitter (water R7; water/OceanSpectrum.h, surface/Ocean.hlsli's OceanUnseenSlopes): the
    // table of the slopes each smaller level of the cascades' textures averages away (bindless; -1 none).
    int oceanGlitter;
    // Wet ground (decision 0015; surface/Ocean.hlsli's OceanWetness): the swash's map of how wet the
    // sand is (bindless; -1 none: no swash, or the Water's Wet Sand off), on the swash's grid.
    int wetTexture;
    // Volumetric clouds (decision 0016; sky/CloudVolume.h): how deep their slab is above
    // cloudAltitude, metres; 0: the Clouds shader draws a flat layer.
    float cloudThickness;
    // The volumetric clouds as the camera sees them (lights and sky K4b-2; SkyPass, sky/CloudVolume.h:
    // CloudPanoramaUv), a bindless texture: their light and how much of the sky behind shows; -1:
    // none (the real-time passes draw the flat stand-in layer).
    int cloudPanoramaTexture;
};

// The engine's block is a whole block (SURFACE_BLOCK_BYTES); its second half holds the clouds'
// shader's values, laid out as a material's block (the shader's number in word 0), at most
// kCloudBlockWords words (src/assets/ShaderHeader.h).
#define CLOUD_BLOCK_OFFSET 256
#define CLOUD_SHADER_NONE 0xFFFFFFFFu

#ifdef __cplusplus
static_assert(sizeof(EngineBlock) == 256, "EngineBlock must match HLSL (its words read by offset)");
static_assert(offsetof(EngineBlock, oceanGlitter) == 240, "surface/Ocean.hlsli reads the glitter table's number at 240");
static_assert(offsetof(EngineBlock, wetTexture) == 244, "surface/Ocean.hlsli reads the wet map's number at 244");
static_assert(offsetof(EngineBlock, cloudCoverCentre) == 8, "surface/CloudNoise.hlsli reads the cover map's middle at 8");
static_assert(offsetof(EngineBlock, decalsAt) == 156, "SceneAccess.hlsli reads where the decals start at 156 (DECALS_AT_OFFSET)");
static_assert(offsetof(EngineBlock, cloudCoverTime) == 132, "surface/CloudNoise.hlsli reads the cover map's time at 132");
static_assert(offsetof(EngineBlock, cloudCoverTexture) == 152, "surface/CloudNoise.hlsli reads the cover map's number at 152");
static_assert(offsetof(EngineBlock, cloudThickness) == 248, "sky/Clouds.hlsli reads the clouds' thickness at 248");
static_assert(offsetof(EngineBlock, cloudPanoramaTexture) == 252, "sky/Clouds.hlsli reads the cloud panorama's number at 252");
static_assert(sizeof(EngineBlock) <= CLOUD_BLOCK_OFFSET, "the engine's own values come before the clouds' block");
} // namespace ray::shader
#endif

#endif // RAY_ENGINE_BLOCK_H
