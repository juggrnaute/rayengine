// RayEngine - frosted glass in real time (master shaders S5c): what a pixel shows through rough
// glass, blurred (a screen-space blur, as real-time renderers usually do it). The G-buffer pass follows rough glass like clear glass, so
// the image behind is lit and denoised sharp, and records how wide the blur should be (u_Frost,
// in pixels: wider for rougher glass and for things further behind it). After the composite,
// (with RayDenoiser, after it) two passes blur it, across then down, among frosted pixels only (so the blur stays inside
// the glass and nothing from around it leaks in), as linear light (the post pass tone maps it).
// Over the output size (R4: larger than the rendered one when DLSS-RR enlarges the image; the
// blur's width is in rendered pixels, so it is scaled up with it).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] none

#include "lighting/Bridge.hlsli"

// Each side: a tap for every pixel out to the blur's width, at most this many (wider blurs space
// them up to 2 pixels apart and read between pixels, so every pixel still counts). Spacing the taps
// further, as before (12 a side), skipped the pixels between them: something far brighter than its
// surroundings, such as the sun behind the glass, came out as a grid of dots (2026-10-18).
static const int c_FrostMaxTaps = 64;

// (The first pass reads the output: the composite's linear picture (Composite.hlsl writes the same to u_CompositeLinear for
// frosted pixels), or with RayDenoiser its denoised picture, the blur running after it; LightingPass.cpp.)
float3 FrostSource(int2 p, bool firstPass)
{
    return firstPass ? u_Output[p].rgb : u_FrostTemp[p].rgb;
}

bool Frosted(int2 p)
{
    return all(p >= 0) && all(p < int2(g_Const.outputSize)) && u_Frost[RenderPixelOf(uint2(p))] > 0.0;
}

// A Gaussian of `width` pixels each way (twice its sigma) along `axis`, over frosted pixels.
float3 BlurAlong(uint2 pixel, int2 axis, float width, bool firstPass)
{
    const float sigma = width * 0.5;
    const int taps = clamp(int(ceil(width)), 1, c_FrostMaxTaps);
    const float stride = width / float(taps);   // 1 to 2 pixels
    float3 sum = 0.0;
    float weightSum = 0.0;
    for (int k = -taps; k <= taps; ++k)
    {
        const float offset = float(k) * stride;
        const float w = exp(-0.5 * (offset / sigma) * (offset / sigma));
        // Between the two pixels around the tap (weighed by how close), each only if frosted.
        const float lower = floor(offset);
        const float f = offset - lower;
        const int2 a = int2(pixel) + axis * int(lower);
        const int2 b = a + axis;
        if (f < 1.0 && Frosted(a))
        {
            sum += w * (1.0 - f) * FrostSource(a, firstPass);
            weightSum += w * (1.0 - f);
        }
        if (f > 0.0 && Frosted(b))
        {
            sum += w * f * FrostSource(b, firstPass);
            weightSum += w * f;
        }
    }
    return weightSum > 0.0 ? sum / weightSum : FrostSource(int2(pixel), firstPass);
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void BlurHorizontal(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const float width = u_Frost[RenderPixelOf(pixel)] * OutputPerRenderPixel();
    if (!(width > 0.0))
        return;
    u_FrostTemp[pixel] = float4(BlurAlong(pixel, int2(1, 0), width, true), 1.0);
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void BlurVertical(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const float width = u_Frost[RenderPixelOf(pixel)] * OutputPerRenderPixel();
    if (!(width > 0.0))
        return;
    const float3 color = BlurAlong(pixel, int2(0, 1), width, false);
    // The sun through the glass, as its glow (smooth: read at the rendered pixel under this one).
    u_Output[pixel] = float4(color + u_FrostSun[RenderPixelOf(pixel)].rgb, 1.0);
}
