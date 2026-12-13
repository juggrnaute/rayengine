// RayEngine - depth of field (shaders/post/DepthOfField.h), before the bloom and exposure, on the
// renderer's light:
//   Focus: Centre's focus distance, moving smoothly towards what's at the middle of the screen.
//   Prepare: the image at half size (fireflies tamed) with each pixel's blur, signed (negative
//     nearer than the focus), from the nearest of its four depths.
//   TileMax: per 8 x 8 tile, how far the nearest blur reaches (so a blurred branch in front spreads
//     over the sharp things behind it).
//   Gather: each pixel's neighbours within that reach, golden-angle spiral, Quality's count: the
//     background (as far as or further than this pixel; it can't spread over a sharper pixel in
//     front) and the foreground (nearer, spreading over it) kept apart, then the foreground laid
//     over by how much of the disc it covers.
//   Combine: the sharp image and the blurred one, by how blurred each pixel is.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "post/DepthOfField.h"

VK_PUSH_CONSTANT ConstantBuffer<DofConstants> g_Dof : register(b0);
Texture2D<float4> t_Light     : register(t0);   // the renderer's light (Prepare, Combine)
Texture2D<float>  t_Depth     : register(t1);   // its distances along the view, metres
Texture2D<float4> t_Half      : register(t2);   // Prepare's (TileMax, Gather); Gather's (Combine)
Texture2D<float>  t_Tiles     : register(t3);   // TileMax's
SamplerState s_Linear         : register(s0);
RWTexture2D<float4> u_Target  : register(u0);
RWTexture2D<float>  u_Tiles   : register(u1);
RWStructuredBuffer<float> u_Focus : register(u2);   // [0] Centre's focus distance, [1] 1 once set

float FocusDistance()
{
    return g_Dof.autoFocus != 0 && u_Focus[1] > 0.5 ? u_Focus[0] : g_Dof.focusDistance;
}

float Coc(float distance, float focus)
{
    // (In half-size pixels: the blur works at half size.)
    return 0.5 * CircleOfConfusion(distance, focus, g_Dof.lens, g_Dof.focalLength, g_Dof.pixelsPerUnit);
}

[numthreads(1, 1, 1)]
void Focus()
{
    // The middle of the screen: the nearest of nine depths around it (a thin branch in front wins).
    float nearest = 1e30;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            const int2 at = int2(g_Dof.depthSize / 2) + int2(x, y) * int2(max(g_Dof.depthSize / 64u, 1u));
            nearest = min(nearest, t_Depth[clamp(at, int2(0, 0), int2(g_Dof.depthSize) - 1)]);
        }
    nearest = clamp(nearest, g_Dof.focalLength * 1.1, 1.0e4);
    const bool set = u_Focus[1] > 0.5;
    // (Smoothly, in stops of distance: a step from 2 m to 4 m takes as long as 20 m to 40 m.)
    u_Focus[0] = set ? exp2(lerp(log2(u_Focus[0]), log2(nearest), g_Dof.focusBlend)) : nearest;
    u_Focus[1] = 1.0;
}

float DepthAt(int2 fullPixel)
{
    const int2 at = int2((float2(fullPixel) + 0.5) * float2(g_Dof.depthSize) / float2(g_Dof.fullSize));
    return t_Depth[clamp(at, int2(0, 0), int2(g_Dof.depthSize) - 1)];
}

[numthreads(DOF_GROUP, DOF_GROUP, 1)]
void Prepare(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Dof.halfSize))
        return;
    const float focus = FocusDistance();
    float3 sum = 0.0;
    float weights = 0.0, nearest = 1e30;
    for (uint i = 0; i < 4; ++i)
    {
        const int2 full = min(int2(pixel * 2 + uint2(i & 1, i >> 1)), int2(g_Dof.fullSize) - 1);
        float3 c = t_Light[full].rgb;
        if (any(isnan(c)) || any(isinf(c)))
            c = 0.0;
        c = max(c, 0.0);
        const float w = 1.0 / (1.0 + dot(c, float3(0.2126, 0.7152, 0.0722)));   // (a lone very bright pixel doesn't become a disc)
        sum += c * w;
        weights += w;
        nearest = min(nearest, DepthAt(full));
    }
    u_Target[pixel] = float4(sum / max(weights, 1e-5), clamp(Coc(nearest, focus), -g_Dof.maxRadius, g_Dof.maxRadius));
}

[numthreads(DOF_GROUP, DOF_GROUP, 1)]
void TileMax(uint2 tile : SV_DispatchThreadID)
{
    if (any(tile >= g_Dof.tiles))
        return;
    float reach = 0.0;
    for (uint y = 0; y < DOF_TILE; ++y)
        for (uint x = 0; x < DOF_TILE; ++x)
        {
            const uint2 p = min(tile * DOF_TILE + uint2(x, y), g_Dof.halfSize - 1);
            reach = max(reach, -t_Half[p].a);   // (the nearer-than-focus blur only)
        }
    u_Tiles[tile] = reach;
}

[numthreads(DOF_GROUP, DOF_GROUP, 1)]
void Gather(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Dof.halfSize))
        return;
    const float4 centre = t_Half[pixel];
    const float c0 = centre.a;
    // How far to look: this pixel's own blur, or a nearby nearer one's that may spread over it.
    float near = 0.0;
    const int2 tile = int2(pixel / DOF_TILE);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            near = max(near, t_Tiles[clamp(tile + int2(x, y), int2(0, 0), int2(g_Dof.tiles) - 1)]);
    const float radius = min(max(abs(c0), near), g_Dof.maxRadius);
    if (radius < 0.5)
    {
        u_Target[pixel] = float4(centre.rgb, 0.0);
        return;
    }
    float3 background = centre.rgb / max(c0 * c0, 1.0);
    float backgroundWeight = 1.0 / max(c0 * c0, 1.0);
    float3 foreground = 0.0;
    float foregroundWeight = 0.0, foregroundCover = 0.0;
    const uint n = g_Dof.samples;
    for (uint i = 0; i < n; ++i)
    {
        // A golden-angle spiral: samples spread evenly over the disc.
        const float r = sqrt((float(i) + 0.5) / float(n)) * radius;
        const float angle = float(i) * 2.39996323;
        const float2 offset = r * float2(cos(angle), sin(angle));
        const int2 at = clamp(int2(float2(pixel) + offset + 0.5), int2(0, 0), int2(g_Dof.halfSize) - 1);
        const float4 s = t_Half[at];
        if (s.a < c0 - 0.5)
        {
            // Nearer: spreads over this pixel as far as its own blur reaches.
            const float w = saturate(abs(s.a) - r + 1.0);
            foreground += s.rgb * w;
            foregroundWeight += w;
            foregroundCover += w;
        }
        else
        {
            // As far or further: no further than this pixel's own blur (a sharp thing in front stays sharp).
            const float reach = min(abs(s.a), abs(c0));
            const float w = saturate(reach - r + 1.0) / max(reach * reach, 1.0);
            background += s.rgb * w;
            backgroundWeight += w;
        }
    }
    background /= max(backgroundWeight, 1e-5);
    foreground = foregroundWeight > 0.0 ? foreground / foregroundWeight : background;
    const float cover = saturate(2.0 * foregroundCover / float(n));
    const float3 blurred = lerp(background, foreground, cover);
    u_Target[pixel] = float4(blurred, max(saturate(abs(c0) - 0.5), cover));
}

[numthreads(DOF_GROUP, DOF_GROUP, 1)]
void Combine(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Dof.fullSize))
        return;
    const float4 light = t_Light[pixel];
    const float2 uv = (float2(pixel) + 0.5) / float2(g_Dof.fullSize);
    const float4 blurred = t_Half.SampleLevel(s_Linear, uv * float2(g_Dof.fullSize) / float2(g_Dof.halfSize * 2), 0);
    u_Target[pixel] = light.a < 0.5 ? light : float4(lerp(light.rgb, blurred.rgb, saturate(blurred.a)), light.a);
}
