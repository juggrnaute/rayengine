// RayEngine - editor selection outline, pass 2: an outline around what is selected, drawn over
// the Scene panel's image. A pixel becomes outline when it doesn't show a selected
// instance but one of its neighbours within `thickness` does: the outline hugs the visible
// silhouette, whatever the object's rotation, and stays outside it. A second set, dense mesh colliders
// (their triangles too many to draw as lines: 2026-11-03), gets a green dashed outline the same
// way, just outside the selection's where both are.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "EditorParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<OutlineConstants> g_Const : register(b0);
Texture2D<uint> t_Ids : register(t0);
StructuredBuffer<uint> t_Selected : register(t1);   // one bit per TLAS instance; then the colliders' mask, as many words; then glass geometries'
Texture2D<float4> t_Image : register(t2);           // the rendered image, read here...
RWTexture2D<float4> u_Image : register(u0);         // ...and its copy in the Scene panel, written:
                                                    // reading the 8-bit copy back isn't supported everywhere

bool InMask(int2 pixel, uint mask)
{
    if (any(pixel < 0) || pixel.x >= int(g_Const.width) || pixel.y >= int(g_Const.height))
        return false;
    const uint id = t_Ids[pixel];
    if (id == 0 || id > g_Const.instanceCount)
        return false;
    const uint index = id - 1;
    const uint words = (g_Const.instanceCount + 31u) / 32u;
    return (t_Selected[mask * words + (index >> 5)] >> (index & 31)) & 1;
}

bool IsSelected(int2 pixel)
{
    return InMask(pixel, 0u);
}

[numthreads(OUTLINE_GROUP_SIZE, OUTLINE_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (pixel.x >= g_Const.width || pixel.y >= g_Const.height || IsSelected(int2(pixel)))
        return;
    // Nearest selected pixel within the thickness: full strength at the edge, softer further out.
    const int radius = int(g_Const.thickness);
    float nearest = 1e9;
    for (int y = -radius; y <= radius; ++y)
        for (int x = -radius; x <= radius; ++x)
            if (x * x + y * y <= radius * radius && IsSelected(int2(pixel) + int2(x, y)))
                nearest = min(nearest, length(float2(x, y)));
    const float4 under = t_Image[pixel];
    if (nearest <= float(radius))
    {
        const float strength = saturate(1.25 - nearest / float(radius + 1)) * g_Const.colour.a;
        u_Image[pixel] = float4(lerp(under.rgb, g_Const.colour.rgb, strength), 1.0);
        return;
    }
    // A dense mesh collider's: a band a little wider than the selection's (so it shows outside it), in
    // dashes (blocks of 6 pixels, alternating: dashes along an edge whichever way it runs).
    if (g_Const.colliderColour.a <= 0.0 || InMask(int2(pixel), 1u) || ((pixel.x / 6u + pixel.y / 6u) & 1u) != 0u)
        return;
    const int outer = radius + 2;
    float nearestCollider = 1e9;
    for (int y = -outer; y <= outer; ++y)
        for (int x = -outer; x <= outer; ++x)
            if (x * x + y * y <= outer * outer && InMask(int2(pixel) + int2(x, y), 1u))
                nearestCollider = min(nearestCollider, length(float2(x, y)));
    if (nearestCollider > float(outer))
        return;
    u_Image[pixel] = float4(lerp(under.rgb, g_Const.colliderColour.rgb, g_Const.colliderColour.a), 1.0);
}
