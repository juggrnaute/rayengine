// RayEngine - the post pass (post effects; 2026-10-15): the renderers' linear light (either
// renderer: the lighting's composite or the reference's running mean) made into the picture on screen, as
// the scene's Exposure, Bloom and Tone Mapping components ask (render/ScenePost.h):
//   Bloom, physically based (Jimenez 2014): the image halved again
//     and again (Downsample: 13 taps, the first level made from the exposed image, its fireflies
//     tamed by weighing each group of taps by its brightness, "Karis"), then built back up
//     (Upsample: each level a blend of its own and the wider one's, by Scatter), so the glow
//     spreads in proportion to brightness, with no threshold unless one is set.
//   Final: the exposed image (read through Lens Distortion, Heat Haze and Chromatic Aberration
//     where they're on), the halation's reddish fringe added around the brightest edges, blended with
//     the glow by Intensity (energy kept: the glow is the image's own light,
//     spread; the lens dirt lit by it), darkened by the Vignette, tone mapped and colour graded (one
//     lookup in the grading table, shaders/post/Grading.h, where a grading component is on), film
//     grain added, sRGB encoded, dithered.
// The exposure: Exposure's, or what Automatic measured (shaders/post/Exposure.hlsl).
// Pixels whose alpha is 0 hold a debug view's own values (roughness, distances): shown as they are.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "post/PostParameters.h"
#include "post/ToneCurves.h"
#include "post/Grading.h"
#include "post/Lens.h"

VK_PUSH_CONSTANT ConstantBuffer<PostConstants> g_Post : register(b0);
cbuffer c_Final : register(b1) { PostFinalConstants g_Final; };
Texture2D<float4> t_Source   : register(t0);   // what this step reads (the image, or a bloom level)
Texture2D<float4> t_Second   : register(t1);   // Upsample: this level's own downsample; Final: the glow
StructuredBuffer<float> t_Exposure : register(t2);   // [0]: the exposure Automatic arrived at, in stops
Texture3D<float4> t_Grading  : register(t3);   // the grading table (shaders/post/GradingLut.hlsl)
Texture2D<float4> t_Dirt     : register(t4);   // the bloom's lens dirt
Texture2D<float4> t_Tight    : register(t5);   // the bloom's second level, a tight glow (halation)
Texture2D<float>  t_Depth    : register(t6);   // the renderer's distances along the view, metres (heat haze)
Texture2D<float4> t_Sun      : register(t7);   // how much of the sun shows, 1 x 1 (SunVisibility's)
SamplerState s_Linear        : register(s0);   // bilinear, clamped
RWTexture2D<float4> u_Target : register(u0);

// The light's multiplier: the Exposure component's, or Automatic's.
float Exposure()
{
    return (g_Final.flags & POST_FLAG_AUTO_EXPOSURE) != 0 ? exp2(t_Exposure[0]) : g_Post.exposure;
}

float Luma(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// The first level's light: exposed, above the threshold (softly), its alpha-0 (debug) pixels left out.
float3 BloomSource(float2 uv)
{
    const float4 c = t_Source.SampleLevel(s_Linear, uv, 0);
    // Guarded: a NaN or infinite pixel (the reference's mean keeps one forever) zeroed, and the light
    // kept within half precision after exposure, or the bloom's levels would hold infinities and
    // spread NaN (a black square around the sun) through every level.
    float3 light = c.rgb;
    if (any(isnan(light)) || any(isinf(light)))
        light = 0.0;
    light = min(max(light, 0.0) * Exposure(), 60000.0) * saturate(c.a);
    if (g_Post.bloomThreshold > 0.0)
    {
        const float l = Luma(light);
        const float knee = 0.5 * g_Post.bloomThreshold;
        const float soft = clamp(l - g_Post.bloomThreshold + knee, 0.0, 2.0 * knee);
        const float above = max(l - g_Post.bloomThreshold, soft * soft / (4.0 * knee + 1e-5));
        light *= above / max(l, 1e-5);
    }
    return light;
}

float3 Tap(float2 uv)
{
    return g_Post.firstLevel != 0 ? BloomSource(uv) : t_Source.SampleLevel(s_Linear, uv, 0).rgb;
}

// A group of four taps' average, weighed down by its brightness on the first level (Karis), so a
// single very bright pixel (a path tracer's firefly) doesn't bloom into a blob.
float3 Group(float3 a, float3 b, float3 c, float3 d, out float weight)
{
    const float3 average = (a + b + c + d) * 0.25;
    weight = g_Post.firstLevel != 0 ? 1.0 / (1.0 + Luma(average)) : 1.0;
    return average * weight;
}

[numthreads(POST_GROUP_SIZE, POST_GROUP_SIZE, 1)]
void Downsample(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Post.targetSize))
        return;
    const float2 uv = (float2(pixel) + 0.5) / float2(g_Post.targetSize);
    const float2 t = g_Post.sourceTexel;
    const float3 a = Tap(uv + t * float2(-2, -2)), b = Tap(uv + t * float2(0, -2)), c = Tap(uv + t * float2(2, -2));
    const float3 d = Tap(uv + t * float2(-1, -1)), e = Tap(uv + t * float2(1, -1));
    const float3 f = Tap(uv + t * float2(-2, 0)), g = Tap(uv), h = Tap(uv + t * float2(2, 0));
    const float3 i = Tap(uv + t * float2(-1, 1)), j = Tap(uv + t * float2(1, 1));
    const float3 k = Tap(uv + t * float2(-2, 2)), l = Tap(uv + t * float2(0, 2)), m = Tap(uv + t * float2(2, 2));
    // Five overlapping groups: the centre one counts half, the four corner ones an eighth each.
    float w0, w1, w2, w3, w4;
    const float3 sum = Group(d, e, i, j, w0) * 0.5
        + Group(a, b, f, g, w1) * 0.125 + Group(b, c, g, h, w2) * 0.125
        + Group(f, g, k, l, w3) * 0.125 + Group(g, h, l, m, w4) * 0.125;
    const float weights = w0 * 0.5 + (w1 + w2 + w3 + w4) * 0.125;
    u_Target[pixel] = float4(sum / max(weights, 1e-5), 1.0);
}

[numthreads(POST_GROUP_SIZE, POST_GROUP_SIZE, 1)]
void Upsample(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Post.targetSize))
        return;
    const float2 uv = (float2(pixel) + 0.5) / float2(g_Post.targetSize);
    const float2 t = g_Post.sourceTexel;
    // A 3 x 3 tent over the wider level.
    float3 wide = t_Source.SampleLevel(s_Linear, uv, 0).rgb * 4.0;
    wide += (t_Source.SampleLevel(s_Linear, uv + t * float2(-1, 0), 0).rgb + t_Source.SampleLevel(s_Linear, uv + t * float2(1, 0), 0).rgb
        + t_Source.SampleLevel(s_Linear, uv + t * float2(0, -1), 0).rgb + t_Source.SampleLevel(s_Linear, uv + t * float2(0, 1), 0).rgb) * 2.0;
    wide += t_Source.SampleLevel(s_Linear, uv + t * float2(-1, -1), 0).rgb + t_Source.SampleLevel(s_Linear, uv + t * float2(1, -1), 0).rgb
        + t_Source.SampleLevel(s_Linear, uv + t * float2(-1, 1), 0).rgb + t_Source.SampleLevel(s_Linear, uv + t * float2(1, 1), 0).rgb;
    wide /= 16.0;
    const float3 own = t_Second[pixel].rgb;
    u_Target[pixel] = float4(lerp(own, wide, g_Post.bloomBlend), 1.0);
}

// SunVisibility (Lens Flare): how much of the sun's disc the scene covers, from the renderer's
// distances (the sky's are over a million metres), 64 points over the disc (at least a few pixels
// wide), one a thread; eased from last frame's (flareSmoothing) so trees passing in front don't flicker
// it. Points off the picture count as clear (a sun just out of shot still flares, a little).
groupshared float s_SunClear[64];

[numthreads(64, 1, 1)]
void SunVisibility(uint thread : SV_GroupThreadID)
{
    uint width, height;
    t_Depth.GetDimensions(width, height);
    const float radius = max(g_Final.flareSunRadius, 3.0 / float(height));
    // (A golden-angle spiral: even over the disc.)
    const float r = sqrt((float(thread) + 0.5) / 64.0) * radius;
    const float a = float(thread) * 2.39996323;
    const float2 uv = g_Final.flareSunUv + float2(cos(a) * r / g_Final.aspect, sin(a) * r);
    float clear = 1.0;
    if (all(uv >= 0.0) && all(uv <= 1.0))
        clear = t_Depth[min(uint2(uv * float2(width, height)), uint2(width, height) - 1)] > 1.0e6 ? 1.0 : 0.0;
    s_SunClear[thread] = clear;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 32; stride > 0; stride >>= 1)
    {
        if (thread < stride)
            s_SunClear[thread] += s_SunClear[thread + stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if (thread == 0)
    {
        const float now = s_SunClear[0] / 64.0;
        const float before = u_Target[uint2(0, 0)].r;
        u_Target[uint2(0, 0)] = float4(lerp(now, saturate(before), g_Final.flareSmoothing), 0.0, 0.0, 1.0);
    }
}

// The iris's shape at `p` (relative to a ghost's centre, in its radii): 1 inside, 0 out, a soft edge,
// the rim a little brighter (light gathering at a reflection's edge). Blades 0: round.
float GhostShape(float2 p, float scale)
{
    float d = length(p) * scale;
    if (g_Final.flareBlades >= 3u)
    {
        const float sector = 6.2831853 / float(g_Final.flareBlades);
        const float angle = atan2(p.y, p.x) + 0.3;   // (the iris turned a little off square)
        const float within = angle - sector * floor(angle / sector) - 0.5 * sector;
        d *= cos(within) / cos(0.5 * sector);         // (a regular polygon's edge as distance 1)
    }
    const float inside = 1.0 - smoothstep(0.88, 1.0, d);
    return inside * (0.55 + 0.45 * smoothstep(0.55, 0.97, d));
}

// The sun's lens flare at `uv`, in the image's exposed light: a haze and rays round the sun; ghosts the
// iris's shape at fixed places along the line from the sun through the middle (1: the middle, 2: the
// sun mirrored through it), each its own size, strength and coating colour.
float3 SunFlare(float2 uv)
{
    const float shown = saturate(t_Sun.Load(int3(0, 0, 0)).r);
    if (shown <= 0.001)
        return 0.0;
    const float2 square = float2(g_Final.aspect, 1.0);
    const float2 sun = g_Final.flareSunUv;
    const float2 fromSun = (uv - sun) * square;
    const float fromSunLength = length(fromSun);
    float3 sum = 0.0;
    // The haze: bright by the sun, a long soft tail.
    sum += g_Final.flareGlow * 0.6 * pow(1.0 / (1.0 + fromSunLength * fromSunLength / (0.06 * 0.06)), 1.5);
    // The rays: two for each blade (an odd count of blades; an even count's pairs fall together), thin,
    // each its own length.
    if (g_Final.flareStarburst > 0.0 && g_Final.flareBlades >= 3u)
    {
        const float rays = float(g_Final.flareBlades) * ((g_Final.flareBlades & 1u) != 0u ? 2.0 : 1.0);
        const float angle = atan2(fromSun.y, fromSun.x) + 0.3;
        const float along = pow(abs(cos(angle * rays * 0.5)), 300.0);
        const float which = floor((angle + 3.14159265) / 6.2831853 * rays + 0.5);
        const float reach = 0.05 + 0.07 * frac(sin(which * 12.9898) * 43758.5453);
        sum += g_Final.flareStarburst * along * exp(-fromSunLength / reach) * 1.5;
    }
    // The ghosts.
    static const float kAt[8] = { 0.4, 0.75, 1.2, 1.45, 1.75, 2.1, 0.55, 2.6 };
    static const float kSize[8] = { 0.025, 0.05, 0.03, 0.08, 0.13, 0.05, 0.015, 0.2 };
    static const float kStrength[8] = { 0.5, 0.25, 0.35, 0.2, 0.12, 0.25, 0.6, 0.06 };
    static const float3 kCoating[8] = { float3(1.0, 0.75, 0.4), float3(0.5, 1.0, 0.6), float3(0.75, 0.5, 1.0), float3(0.5, 0.9, 1.0),
        float3(0.6, 1.0, 0.5), float3(1.0, 0.6, 0.3), float3(1.0, 1.0, 1.0), float3(0.8, 0.6, 1.0) };
    const float2 toMiddle = 0.5 - sun;
    for (uint i = 0; i < min(g_Final.flareGhosts, 8u); ++i)
    {
        const float2 centre = sun + toMiddle * kAt[i];
        const float size = kSize[i] * g_Final.flareGhostSize;
        const float2 p = (uv - centre) * square / size;
        if (dot(p, p) > 1.5)
            continue;
        // Red a little wider than green, blue a little narrower: a fringe at the edge.
        const float spread = g_Final.flareFringe * 0.06;
        const float3 shape = float3(GhostShape(p, 1.0 - spread), GhostShape(p, 1.0), GhostShape(p, 1.0 + spread));
        sum += shape * kStrength[i] * lerp(float3(1.0, 1.0, 1.0), kCoating[i], g_Final.flareCoating);
    }
    return sum * g_Final.flareColour * (g_Final.flareIntensity * shown);
}

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055);
}

// The image is stored with 8 bits per colour, so smooth dark gradients show steps. A tiny per-pixel
// offset (interleaved gradient noise, about half a step either way) hides them; it doesn't move
// from frame to frame, so the image stays still.
float3 Dither(uint2 pixel)
{
    const float noise = frac(52.9829189 * frac(dot(float2(pixel), float2(0.06711056, 0.00583715))));
    return (noise - 0.5) / 255.0;
}

// A hash of a pixel and a frame: 0 to 1 (film grain).
float Hash(uint2 p, uint frame)
{
    uint h = p.x * 1973u + p.y * 9277u + frame * 26699u;
    h = (h ^ (h >> 15)) * 0x2c1b3c6du;
    h = (h ^ (h >> 12)) * 0x297a2d39u;
    return float(h ^ (h >> 15)) / 4294967295.0;
}

// Film grain at `pixel`: noise with zero average, in cells of Size pixels (smoothly blended), new
// every frame, as film's grain is.
float Grain(float2 pixel)
{
    const float2 cell = pixel / max(g_Final.grainSize, 1.0);
    const uint2 base = uint2(floor(cell));
    const float2 f = smoothstep(0.0, 1.0, frac(cell));
    const float a = Hash(base, g_Final.frame), b = Hash(base + uint2(1, 0), g_Final.frame);
    const float c = Hash(base + uint2(0, 1), g_Final.frame), d = Hash(base + uint2(1, 1), g_Final.frame);
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y) - 0.5;
}

// Smooth noise, 0 to 1 (heat haze's ripples): a hash at whole coordinates, blended between.
float Noise(float2 p)
{
    const float2 cell = floor(p);
    const float2 f = smoothstep(0.0, 1.0, p - cell);
    const uint2 c = uint2(int2(cell) + 32768);
    const float a = Hash(c, 7u), b = Hash(c + uint2(1, 0), 7u), d = Hash(c + uint2(0, 1), 7u), e = Hash(c + uint2(1, 1), 7u);
    return lerp(lerp(a, b, f.x), lerp(d, e, f.x), f.y);
}

// Heat haze: how far the pixel at `uv` reads from elsewhere, by its distance (none for the sky: the
// ground's edge against it wobbles).
float2 HeatHaze(float2 uv)
{
    uint depthWidth, depthHeight;
    t_Depth.GetDimensions(depthWidth, depthHeight);
    const float distance = t_Depth[min(uint2(uv * float2(depthWidth, depthHeight)), uint2(depthWidth, depthHeight) - 1)];
    if (distance > 1.0e6)
        return 0.0;
    const float strength = saturate((distance - g_Final.hazeStart) / max(g_Final.hazeFull - g_Final.hazeStart, 0.1)) * g_Final.hazeIntensity;
    if (strength <= 0.0)
        return 0.0;
    // Rising ripples, about a hundredth of the screen's height at Size 1; more up and down than across.
    const float2 p = float2(uv.x * g_Final.aspect, uv.y) * (100.0 / g_Final.hazeSize);
    const float t = g_Final.time * g_Final.hazeSpeed * 2.0;
    const float2 wobble = float2(Noise(p + float2(0.0, t)), Noise(p * 1.37 + float2(17.3, t * 1.21))) * 2.0 - 1.0;
    return wobble * float2(0.5, 1.0) * strength * 0.004;
}

[numthreads(POST_GROUP_SIZE, POST_GROUP_SIZE, 1)]
void Final(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Post.targetSize))
        return;
    const float4 source = t_Source[pixel];
    if (source.a < 0.5)
    {
        u_Target[pixel] = float4(saturate(source.rgb), 1.0);   // (a debug view's own values)
        return;
    }
    const float2 uv = (float2(pixel) + 0.5) / float2(g_Post.targetSize);
    float3 light = max(source.rgb, 0.0);
    float2 glowUv = uv;
    if ((g_Final.flags & POST_FLAG_LENS) != 0)
    {
        // Lens Distortion: the image read from elsewhere; Chromatic Aberration: red and blue read a
        // little apart, away from the centre (as a lens bends colours by different amounts).
        uint sourceWidth, sourceHeight;
        t_Source.GetDimensions(sourceWidth, sourceHeight);
        const float2 toSource = float2(g_Post.targetSize) / float2(sourceWidth, sourceHeight);
        float2 at = LensDistort(uv, g_Final.distortion, g_Final.distortionScale, g_Final.aspect);
        if ((g_Final.flags & POST_FLAG_HAZE) != 0)
            at += HeatHaze(at);
        const float2 fringe = (at - 0.5) * g_Final.chromatic * 0.03;
        const float2 edge = (float2(g_Post.targetSize) - 0.5) / float2(g_Post.targetSize);
        const float2 r = clamp(at - fringe, 0.0, edge), g = clamp(at, 0.0, edge), b = clamp(at + fringe, 0.0, edge);
        light = max(float3(t_Source.SampleLevel(s_Linear, r * toSource, 0).r, t_Source.SampleLevel(s_Linear, g * toSource, 0).g,
            t_Source.SampleLevel(s_Linear, b * toSource, 0).b), 0.0);
        glowUv = at;
    }
    light *= Exposure();
    if ((g_Final.flags & POST_FLAG_HALATION) != 0)
    {
        // Where the tight glow is brighter than the pixel (just outside a bright edge), a fringe of the
        // halation's colour: light that went through the film, bounced off its back and came back red.
        const float3 tight = t_Tight.SampleLevel(s_Linear, glowUv, 0).rgb;
        // (Only from light brighter than white: a bright sky against a dark dune, the sun, a lamp.)
        const float3 luma = float3(0.2126, 0.7152, 0.0722);
        const float fringe = max(dot(tight, luma) - max(dot(light, luma), 1.0), 0.0);
        light += fringe * g_Final.halationColour * g_Final.halation;
    }
    if (g_Post.bloomIntensity > 0.0)
    {
        float3 glow = t_Second.SampleLevel(s_Linear, glowUv, 0).rgb * g_Post.bloomTint;
        if ((g_Final.flags & POST_FLAG_DIRT) != 0)
            glow += glow * t_Dirt.SampleLevel(s_Linear, uv, 0).rgb * g_Final.dirtIntensity;
        light = lerp(light, glow, g_Post.bloomIntensity);
    }
    if ((g_Final.flags & POST_FLAG_SUN_FLARE) != 0)
    {
        // The sun's flare, on the lens: the dirt lit by it as by the glow.
        float3 flare = SunFlare(uv);
        if ((g_Final.flags & POST_FLAG_DIRT) != 0)
            flare += flare * t_Dirt.SampleLevel(s_Linear, uv, 0).rgb * g_Final.dirtIntensity;
        light += flare;
    }
    if (g_Final.vignetteIntensity > 0.0)
        light *= lerp(g_Final.vignetteColour, 1.0, VignetteMask(uv, g_Final.vignetteIntensity, g_Final.vignetteSmoothness, g_Final.aspect));
    float3 shown;
    if ((g_Final.flags & POST_FLAG_GRADING) != 0)
    {
        // One lookup in the grading table, its entries' centres lined up.
        const float n = float(GRADING_LUT_SIZE);
        const float3 at = GradingLutEncode(min(light, GRADING_LUT_MAX)) * ((n - 1.0) / n) + 0.5 / n;
        shown = t_Grading.SampleLevel(s_Linear, at, 0).rgb;
    }
    else
        shown = ToneMapWith(g_Post.toneMapper, light);
    if (g_Final.grainIntensity > 0.0)
    {
        // Film grain, on the screen's colours: less in the brights as Response asks.
        const float l = dot(shown, float3(0.2126, 0.7152, 0.0722));
        shown = max(shown + Grain(float2(pixel)) * g_Final.grainIntensity * 0.25 * (1.0 - g_Final.grainResponse * sqrt(saturate(l))), 0.0);
    }
    u_Target[pixel] = float4(LinearToSrgb(shown) + Dither(pixel), 1.0);
}
