// RayEngine - frosted glass in real time (master shaders S5c): what a pixel shows through rough
// glass, blurred (a screen-space blur, as real-time renderers usually do it). The G-buffer pass follows rough glass like clear glass, so
// the image behind is lit and denoised sharp, and records how wide the blur should be (u_Frost,
// in pixels: wider for rougher glass and for things further behind it). After the composite,
// (with RayDenoiser, after it) two passes blur it, across then down, among frosted pixels only (so the blur stays inside
// the glass and nothing from around it leaks in; a pass before them marks which, BlurMask), as linear light (the post
// pass tone maps it).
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

// How much the blur reads of each frosted pixel: less the nearer it is to the glass's edge. A pixel near the edge
// isn't the glass's alone: the denoised picture is an average over jittered frames, and reaches a few pixels, so where
// something stands in front of the glass, some of its light is in the glass's pixels round it. A bright lamp's sphere
// in front of a frosted window: the pixels round its silhouette carried a little of the lamp's light, too faint to see
// and a little different every frame, and the blur spread it up to 64 pixels across and down, over the window's bars
// into the panes below: speckle on the glass round and under the lamp, shimmering with the camera still, under either
// denoiser; the picture before the blur clean (2026-12-20; with no denoiser the mask and the colour are one
// ray's and agree).
// Not a hard inset: reading only pixels 2 from the edge "helped a lot but not entirely gone"; 4 was worse, since
// where the blur is narrower than the inset, or the glass between the lamp and a bar is, no pixel in reach is inside,
// and reading all of them then brought the edge's back. By weight there is no such switch: whatever is in reach, the
// pixels furthest from the edge decide.
// LIGHTING_TEST2_FROST_READS_EDGES: every frosted pixel read alike, as before.
// The weight by how many rendered pixels the nearest pixel off the glass is away (1: touching it), from 5 on 1.
static const float c_FrostWeights[5] = { 0.001, 0.01, 0.1, 0.5, 1.0 };

bool OffGlass(int2 at)
{
    return !(u_Frost[clamp(at, 0, int2(g_Const.viewportSize) - 1)] > 0.0);   // (the picture's own edge isn't an edge of the glass)
}

// The weights, in u_FrostTemp's alpha (BlurMask, before the two passes; they keep it): 0 not frosted. Read with the
// colour, a fetch a tap as before.
[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void BlurMask(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const int2 at = int2(RenderPixelOf(pixel));
    float mask = 0.0;
    if (u_Frost[at] > 0.0)
    {
        mask = 1.0;
        if ((g_Const.testFlags2 & LIGHTING_TEST2_FROST_READS_EDGES) == 0)
        {
            // The nearest pixel off the glass: every pixel within 2, then along the 8 directions to 4 (a lamp's
            // silhouette or a bar is wide enough to be met there; every pixel to 4 would be 81 reads).
            int nearest = 5;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    if (OffGlass(at + int2(dx, dy)))
                        nearest = min(nearest, max(abs(dx), abs(dy)));
            static const int2 c_Ways[8] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1) };
            for (int d = 3; d <= 4 && nearest > d; ++d)
                for (int way = 0; way < 8; ++way)
                    if (OffGlass(at + c_Ways[way] * d))
                        nearest = d;
            mask = c_FrostWeights[nearest - 1];
        }
    }
    u_FrostTemp[pixel] = float4(0.0, 0.0, 0.0, mask);
}

// A pixel's colour and its mask. (The first pass reads the output: the composite's linear picture (Composite.hlsl
// writes the same to u_CompositeLinear for frosted pixels), or with RayDenoiser its denoised picture, the blur running
// after it; LightingPass.cpp. The second reads the first's.)
float4 FrostSource(int2 p, bool firstPass)
{
    if (any(p < 0) || any(p >= int2(g_Const.outputSize)))
        return 0.0;
    const float4 temp = u_FrostTemp[p];
    return float4(firstPass ? u_Output[p].rgb : temp.rgb, temp.a);
}

// A Gaussian of `width` pixels each way (twice its sigma) along `axis`, over frosted pixels, each by its weight.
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
        if (f < 1.0)
        {
            const float4 source = FrostSource(a, firstPass);
            sum += w * (1.0 - f) * source.a * source.rgb;
            weightSum += w * (1.0 - f) * source.a;
        }
        if (f > 0.0)
        {
            const float4 source = FrostSource(b, firstPass);
            sum += w * f * source.a * source.rgb;
            weightSum += w * f * source.a;
        }
    }
    return weightSum > 0.0 ? sum / weightSum : FrostSource(int2(pixel), firstPass).rgb;
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void BlurHorizontal(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const float width = u_Frost[RenderPixelOf(pixel)] * OutputPerRenderPixel();
    if (!(width > 0.0))
        return;
    // (The mask kept: the second pass reads it with this pass's colours. Other threads read this pixel's mask while
    // this is written: the same value.)
    u_FrostTemp[pixel] = float4(BlurAlong(pixel, int2(1, 0), width, true), u_FrostTemp[pixel].a);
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

// ---------------------------------------------------------------------------------------------------------------------
// What frosted glass reflects, blurred on its own (2026-12-20). The blur above has one width a pixel, set by
// how far behind the glass the thing seen is, and blurred the glass's reflection with it: a lamp's reflection came out a
// soft disc over a far room and was cut out where a post stood just behind the pane. A reflection's softness is the
// glass's and the lamp's distance, nothing behind the glass in it. So where frosted glass is seen first, what its mirror
// shows directly (u_LayerSeen: a lamp, the sky; noise free, the reflection layer's) is left out of the picture
// (ReflectionLayer.hlsl's Combine) and blurred here, across then down, among such pixels, as wide as Combine worked
// out (u_FrostSun's w, rendered pixels), then added. The light on what it mirrors stays in the picture, denoised.
// Each pixel gathers at its own width, as the blur above: where what's mirrored changes distance, so does the width.
// Every frosted pixel takes part, handed over or not (ReflectWidths).
// A pixel's part in it: x the width its reflection was handed over at (0: not handed over, its reflection is in the
// picture), y the width it gathers at: its own, or, not handed over but frosted, the width of what's seen through it.
// Those take the glow of their neighbours' reflections too, as the one blur gave it them: glassware behind a frosted
// window, whose pixels' reflections aren't the window's alone, stood out as dark specks in a lamp's reflection
// without it (2026-12-20).
float2 ReflectWidths(int2 p)
{
    if (any(p < 0) || any(p >= int2(g_Const.outputSize)))
        return 0.0;
    const uint2 at = RenderPixelOf(uint2(p));
    const float handed = max(u_FrostSun[at].a, 0.0);
    return float2(handed, handed > 0.0 ? handed : u_Frost[at]) * OutputPerRenderPixel();
}

float3 ReflectSource(int2 p, bool firstPass, bool handed)
{
    // (A pixel not handed over adds nothing of its own: its reflection is in the picture already.)
    return firstPass ? (handed ? u_LayerSeen[RenderPixelOf(uint2(p))].rgb : 0.0) : u_FrostTemp[p].rgb;
}

float3 ReflectAlong(uint2 pixel, int2 axis, float width, bool firstPass)
{
    const float sigma = width * 0.5;
    const int taps = clamp(int(ceil(width)), 1, c_FrostMaxTaps);
    const float stride = width / float(taps);
    float3 sum = 0.0;
    float weightSum = 0.0;
    for (int k = -taps; k <= taps; ++k)
    {
        const float offset = float(k) * stride;
        const float w = exp(-0.5 * (offset / sigma) * (offset / sigma));
        const float lower = floor(offset);
        const float f = offset - lower;
        const int2 a = int2(pixel) + axis * int(lower);
        const int2 b = a + axis;
        if (f < 1.0)
        {
            const float2 widths = ReflectWidths(a);
            if (widths.y > 0.0)
            {
                sum += w * (1.0 - f) * ReflectSource(a, firstPass, widths.x > 0.0);
                weightSum += w * (1.0 - f);
            }
        }
        if (f > 0.0)
        {
            const float2 widths = ReflectWidths(b);
            if (widths.y > 0.0)
            {
                sum += w * f * ReflectSource(b, firstPass, widths.x > 0.0);
                weightSum += w * f;
            }
        }
    }
    return weightSum > 0.0 ? sum / weightSum : 0.0;
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void ReflectAcross(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const float width = ReflectWidths(int2(pixel)).y;
    if (!(width > 0.0))
        return;
    u_FrostTemp[pixel] = float4(ReflectAlong(pixel, int2(1, 0), width, true), 1.0);
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void ReflectDown(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.outputSize)) || g_Const.debugView != 0)
        return;
    const float width = ReflectWidths(int2(pixel)).y;
    if (!(width > 0.0))
        return;
    // (Dimmed by the fog in front of the glass, as the picture was: the composite's transmittance, smooth. 1 with
    // DLSS-RR, which takes the fog as a layer of its own: there the reflection isn't dimmed by fog.)
    const float through = u_CaptureDiffuseFactor[RenderPixelOf(pixel)].w;
    u_Output[pixel] = float4(u_Output[pixel].rgb + ReflectAlong(pixel, int2(0, 1), width, false) * through, 1.0);
}
