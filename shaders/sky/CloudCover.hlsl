// RayEngine - the clouds' cover map (2026-10-24; sky/CloudVolume.h, CLOUD_COVER_*): where a
// volumetric Clouds shader's layers have cloud, seen from above, over a square round the camera: the
// shader asked with CloudInput.height -4 at each texel's middle, at the clouds' time it's made for,
// its four layers' cover a channel each. The marching passes then read it (surface/CloudNoise.hlsli,
// CloudCoverRead) instead of having the shader work its cover out at every step: four fifths of the
// panorama's work was stepping through empty sky. Made CLOUD_COVER_ROWS rows a frame into the copy not
// being read, which takes over once finished (SkyPass::UpdateCloudCover).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] clouds

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "SkyParameters.h"

// The clouds' shader lives beside the scene's surface shaders and reads the engine's block (t17) as
// they do; nothing else of the scene is used (as sky/CloudPanorama.hlsl).
#define CLOUDS_FULL_SHADER   // (it draws the clouds from their shader: sky/Clouds.hlsli)
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
#include "SceneAccess.hlsli"
#include "sky/Clouds.hlsli"

struct CloudCoverConstants
{
    float2 centre;      // the world's x and z at the map's middle
    float time;         // the clouds' time it's made for
    uint firstRow;      // the rows made this dispatch: firstRow on, CLOUD_COVER_ROWS of them
};
VK_PUSH_CONSTANT ConstantBuffer<CloudCoverConstants> g_Cover : register(b0);
RWTexture2D<float4> u_Cover : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 thread : SV_DispatchThreadID)
{
    const uint2 texel = uint2(thread.x, thread.y + g_Cover.firstRow);
    if (texel.x >= CLOUD_COVER_SIZE || texel.y >= CLOUD_COVER_SIZE)
        return;
    const CloudLayer layer = LoadCloudLayer();
    float4 cover = 0.0;
    if (layer.on)
    {
        const uint saved = s_SurfaceBlock;
        s_SurfaceBlock = CLOUD_BLOCK_OFFSET;
        CloudInput input;
        input.position = CloudCoverPosition(float2(texel), g_Cover.centre);
        input.time = g_Cover.time;
        input.footprint = CLOUD_COVER_SPAN / float(CLOUD_COVER_SIZE);   // (a texel: finer detail would only alias)
        input.shadow = false;
        input.height = -4.0;
        input.thickness = layer.thickness;
        CloudOutput o;
        o.density = 0.0;
        o.color = 0.0;
        RunCloudShader(layer.shader, input, o);
        s_SurfaceBlock = saved;
        cover = saturate(float4(o.density, o.color));
        if (any(isnan(cover)))
            cover = 0.0;
    }
    u_Cover[texel] = cover;
}
