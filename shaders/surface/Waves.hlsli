// RayEngine - water waves for surface shaders (water plan W1, docs/plans/water.md): the same
// waves as moved vertices (a `Deform` with MoveInWorld) or, for water far away and small ripples,
// as shading only (a normal). Available to every surface shader, as Wind.hlsli is.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_WAVES_HLSLI
#define RAY_WAVES_HLSLI

// A sea's waves: six Gerstner waves (crests sharpen, troughs flatten, as real swell does), each
// 0.62 times as long as the one before and turned a little from `direction` (degrees around the up
// axis, 0 towards +X, 90 towards +Z), all equally steep. `height` is the longest one's, crest to
// trough, metres; `longestLength` its length, metres (longer waves travel faster, as in deep water);
// `choppiness` 0 to 1 slides points towards the crests (1: crests just come to a point); `speed`
// scales time. At `p` (metres, across the water) and time `t`: how far the surface there moves
// (`offset`, world space) and its normal.
void GerstnerWaves(float2 p, float t, float height, float longestLength, float direction, float choppiness, float speed,
    out float3 offset, out float3 normal)
{
    const float turns[6] = { 0.0, 23.0, -31.0, 58.0, -67.0, 12.0 };
    const float starts[6] = { 0.0, 1.7, 4.1, 2.6, 5.3, 0.9 };
    const float longest = max(longestLength, 0.1);
    float waveLength = longest;
    offset = 0.0;
    normal = float3(0.0, 1.0, 0.0);
    for (int i = 0; i < 6; ++i)
    {
        const float angle = radians(direction + turns[i]);
        const float2 d = float2(cos(angle), sin(angle));
        const float k = 6.2831853 / waveLength;
        const float a = max(height, 0.0) * 0.5 * waveLength / longest;
        const float w = sqrt(9.81 * k) * speed;
        const float q = a > 0.0 ? saturate(choppiness) / (k * a * 6.0) : 0.0;
        const float theta = k * dot(d, p) - w * t + starts[i];
        const float s = sin(theta), c = cos(theta);
        offset += float3(q * a * d.x * c, a * s, q * a * d.y * c);
        normal -= float3(d.x * k * a * c, q * k * a * s, d.y * k * a * c);
        waveLength *= 0.62;
    }
    normal = dot(normal, normal) > 1e-8 ? normalize(normal) : float3(0.0, 1.0, 0.0);
}

// How much the waves squeeze the surface together at `p` (rest place) and time `t`, with the same
// settings as GerstnerWaves: 1 where it's untouched, less where points crowd towards a crest (the
// choppy waves' sharp tops), 0 or below where the surface would fold over itself. Foam gathers
// where it's low (water W2: crest foam). The Jacobian of the waves' sideways movement.
float GerstnerFold(float2 p, float t, float height, float longestLength, float direction, float choppiness, float speed)
{
    const float turns[6] = { 0.0, 23.0, -31.0, 58.0, -67.0, 12.0 };
    const float starts[6] = { 0.0, 1.7, 4.1, 2.6, 5.3, 0.9 };
    const float longest = max(longestLength, 0.1);
    float waveLength = longest;
    float xx = 1.0, zz = 1.0, xz = 0.0;
    for (int i = 0; i < 6; ++i)
    {
        const float angle = radians(direction + turns[i]);
        const float2 d = float2(cos(angle), sin(angle));
        const float k = 6.2831853 / waveLength;
        const float a = max(height, 0.0) * 0.5 * waveLength / longest;
        const float w = sqrt(9.81 * k) * speed;
        const float q = a > 0.0 ? saturate(choppiness) / (k * a * 6.0) : 0.0;
        const float s = sin(k * dot(d, p) - w * t + starts[i]);
        const float squeeze = q * a * k * s;   // (the sideways movement's change across the wave)
        xx -= squeeze * d.x * d.x;
        zz -= squeeze * d.y * d.y;
        xz -= squeeze * d.x * d.y;
        waveLength *= 0.62;
    }
    return xx * zz - xz * xz;
}

// A soft blotchy pattern, 0 to 1, about `size` metres across, drifting slowly with time `t`: what
// foam breaks up by (two layers of smooth noise).
float FoamPattern(float2 p, float t, float size)
{
    float value = 0.0;
    float weight = 0.5;
    float2 q = p / max(size, 0.01) + float2(0.07, 0.05) * t;
    for (int octave = 0; octave < 2; ++octave)
    {
        const float2 i = floor(q);
        const float2 f = q - i;
        const float2 u = f * f * (3.0 - 2.0 * f);
        const float a = frac(sin(dot(i, float2(127.1, 311.7))) * 43758.5453);
        const float b = frac(sin(dot(i + float2(1, 0), float2(127.1, 311.7))) * 43758.5453);
        const float c = frac(sin(dot(i + float2(0, 1), float2(127.1, 311.7))) * 43758.5453);
        const float e = frac(sin(dot(i + float2(1, 1), float2(127.1, 311.7))) * 43758.5453);
        value += weight * lerp(lerp(a, b, u.x), lerp(c, e, u.x), u.y);
        weight *= 0.5;
        q = q * 2.03 + float2(17.3, 5.1);
    }
    return saturate(value / 0.75);
}

// Foam's lacy lines, 0 to 1: 0 along winding lines about `size` metres apart, 1 between them (the
// contour lines of the same smooth noise as FoamPattern, offset): the streaks and webs foam
// makes on water.
float FoamLace(float2 p, float t, float size)
{
    const float n = FoamPattern(p + float2(31.7, -12.3), t * 1.7, size);
    return saturate(abs(n - 0.5) * 4.0);
}

// Foam's bubble walls, 0 to 1, for cells a unit across: 1 along the walls between them, 0 in their
// middles (the distance to the nearest cell's point against the second nearest's). The cells' points
// from an integer hash, so the pattern holds however far from the origin.
float2 FoamCellPoint(int2 c)
{
    uint h = uint(c.x) * 1597334677u ^ uint(c.y) * 3812015801u;
    h = (h ^ (h >> 16)) * 2246822519u;
    h ^= h >> 13;
    const uint g = h * 3266489917u;
    return float2(float(h & 0xFFFFu), float((g >> 16) & 0xFFFFu)) * (1.0 / 65535.0);
}

float FoamBubbleWalls(float2 q)
{
    const float2 cell = floor(q);
    const float2 f = q - cell;
    float nearest = 8.0, second = 8.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            const float2 g = float2(x, y);
            const float2 c = cell + g;
            const float2 o = FoamCellPoint(int2(c));
            const float2 r = g + o - f;
            const float d = dot(r, r);
            if (d < nearest)
            {
                second = nearest;
                nearest = d;
            }
            else if (d < second)
                second = d;
        }
    return 1.0 - saturate((sqrt(second) - sqrt(nearest)) * 2.5);
}

// Foam's bubbles and lace, 0 to 1 (the Water shader's living foam): high along the walls between bubbles about
// `size` metres across and the smaller ones among them, and along lace lines, low in their middles,
// where thinning foam opens first. Each part eases to its average where it's too small for the pixel
// (`footprint`, metres a pixel covers), so far foam doesn't sparkle.
float FoamDetail(float2 p, float size, float footprint)
{
    const float s = max(size, 0.01);
    float big = FoamBubbleWalls(p / s);
    float small = FoamBubbleWalls(p / (0.37 * s) + float2(19.1, 7.3));
    float lace = 1.0 - FoamLace(p, 0.0, s * 3.0);   // (high along the lace's lines)
    big = lerp(big, 0.45, saturate(footprint / (0.15 * s) - 1.0));
    small = lerp(small, 0.45, saturate(footprint / (0.05 * s) - 1.0));
    lace = lerp(lace, 0.5, saturate(footprint / (0.4 * s) - 1.0));
    return saturate(0.5 * big + 0.3 * small + 0.35 * lace);
}

// Small ripples for the shading only (too small to move vertices for): the slope of the water's
// surface at `p` (metres) and time `t`, x and z, from eight short waves `size` metres long at
// most, running every way. Tilt a normal by it with RippledNormal.
float2 RippleSlope(float2 p, float t, float size, float speed)
{
    float2 slope = 0.0;
    float waveLength = max(size, 0.01);
    for (int i = 0; i < 8; ++i)
    {
        const float angle = 2.3999632 * float(i) + 0.4;   // (the golden angle: every way)
        const float2 d = float2(cos(angle), sin(angle));
        const float k = 6.2831853 / waveLength;
        const float w = sqrt(9.81 * k) * speed;
        const float steepness = 0.12;   // (k times the amplitude: gentle)
        slope += d * (steepness * cos(k * dot(d, p) - w * t + 1.3 * float(i)));
        waveLength *= 0.77;
    }
    return slope;
}

// `normal` (world space, unit length, facing either way) tilted by a slope of the water across x
// and z (RippleSlope), `strength` 0 (flat) to about 2.
float3 RippledNormal(float3 normal, float2 slope, float strength)
{
    const float side = normal.y >= 0.0 ? 1.0 : -1.0;   // (seen from below: the same tilt, mirrored)
    const float3 n = normal + float3(-slope.x, 0.0, -slope.y) * (strength * side);
    return normalize(n);
}

#endif // RAY_WAVES_HLSLI
