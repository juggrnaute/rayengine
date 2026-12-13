// RayEngine - noise for shaders (lights and sky K4a, docs/shaders.md, "Noise"): smooth value noise,
// cellular (Worley) noise and their sums over octaves (fractal noise), over a plane and (K4b, for the
// volumetric Clouds) through space, for clouds and anything else a shader wants to break up. A helper in the library, as Wind and Parallax are:
// copy and change it in a shader of your own for other noise.
//
// Hashed from whole-number cells (no sin()), so it holds up far from the origin. Each octave is the
// last at twice the frequency and half the strength. `footprint`: how wide a pixel is, in the same
// units as `p`; octaves finer than about two pixels only shimmer, so they fade out and stop (with 0,
// every octave is kept).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_NOISE_HLSLI
#define RAY_NOISE_HLSLI

// A hash of a cell to 0..1 (two values for NoiseHash22), the same for the same cell everywhere.
uint NoiseHashU(int2 cell)
{
    uint h = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xd8163841u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

// One number from 0 to 1 for a cell, the same for the same cell everywhere: a random choice that
// stays put (whether a square has a cloud, how big it is).
float NoiseHash21(int2 cell)
{
    return float(NoiseHashU(cell) >> 8) * (1.0 / 16777216.0);
}

// Two numbers from 0 to 1 for a cell, as NoiseHash21's one: a random place inside it that stays put.
float2 NoiseHash22(int2 cell)
{
    const uint h = NoiseHashU(cell);
    return float2(float(h & 0xFFFFu), float(h >> 16)) * (1.0 / 65536.0);
}

// Smooth noise, 0 to 1: random values at whole-number points, blended smoothly between them.
float ValueNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = p - i;
    const float2 u = f * f * (3.0 - 2.0 * f);
    const int2 c = int2(i);
    const float a = NoiseHash21(c);
    const float b = NoiseHash21(c + int2(1, 0));
    const float d = NoiseHash21(c + int2(0, 1));
    const float e = NoiseHash21(c + int2(1, 1));
    return lerp(lerp(a, b, u.x), lerp(d, e, u.x), u.y);
}

// Cellular noise, 0 to about 1: the distance to the nearest of random points, one in each cell.
// 1 - WorleyNoise is round lumps (cloud puffs, pebbles); WorleyNoise itself, cells with bright edges.
float WorleyNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = p - i;
    float nearest = 8.0;
    [unroll]
    for (int y = -1; y <= 1; ++y)
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            const float2 toPoint = float2(x, y) + NoiseHash22(int2(i) + int2(x, y)) - f;
            nearest = min(nearest, dot(toPoint, toPoint));
        }
    return sqrt(nearest);
}

// How much of an octave of `frequency` (cycles per unit) to keep for a pixel `footprint` wide: all of
// it while a cycle spans four pixels or more, none at two.
float NoiseOctaveWeight(float frequency, float footprint)
{
    return footprint > 0.0 ? saturate(1.0 / max(frequency * footprint, 1e-6) * 0.5 - 1.0) : 1.0;
}

// Value noise summed over `octaves` (at most 8), 0 to 1.
float FractalNoise(float2 p, int octaves, float footprint)
{
    float sum = 0.0;
    float total = 0.0;
    float amplitude = 0.5;
    float frequency = 1.0;
    for (int o = 0; o < min(octaves, 8); ++o)
    {
        const float keep = NoiseOctaveWeight(frequency, footprint);
        if (keep <= 0.0)
            break;
        sum += amplitude * lerp(0.5, ValueNoise(p * frequency + float2(17.3, 5.1) * float(o)), keep);
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.03;
    }
    return total > 0.0 ? sum / total : 0.5;
}

// Round lumps summed over `octaves` (at most 8): 1 - WorleyNoise at each, 0 to 1.
float FractalLumps(float2 p, int octaves, float footprint)
{
    float sum = 0.0;
    float total = 0.0;
    float amplitude = 0.5;
    float frequency = 1.0;
    for (int o = 0; o < min(octaves, 8); ++o)
    {
        const float keep = NoiseOctaveWeight(frequency, footprint);
        if (keep <= 0.0)
            break;
        sum += amplitude * lerp(0.5, 1.0 - WorleyNoise(p * frequency + float2(31.7, 11.9) * float(o)), keep);
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.11;
    }
    return total > 0.0 ? sum / total : 0.5;
}

// ---- In space (lights and sky K4b: the volumetric Clouds) ----

// A hash of a cell in space to 0..1 (three values for NoiseHash33).
uint NoiseHashU3(int3 cell)
{
    uint h = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xd8163841u ^ uint(cell.z) * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

float NoiseHash31(int3 cell)
{
    return float(NoiseHashU3(cell) >> 8) * (1.0 / 16777216.0);
}

float3 NoiseHash33(int3 cell)
{
    const uint h = NoiseHashU3(cell);
    const uint g = NoiseHashU3(cell + int3(71, 113, 197));
    return float3(float(h & 0xFFFFu), float(h >> 16), float(g & 0xFFFFu)) * (1.0 / 65536.0);
}

// Smooth noise in space, 0 to 1: as ValueNoise, at whole-number points of space.
float ValueNoise3D(float3 p)
{
    const float3 i = floor(p);
    const float3 f = p - i;
    const float3 u = f * f * (3.0 - 2.0 * f);
    const int3 c = int3(i);
    const float a = lerp(NoiseHash31(c), NoiseHash31(c + int3(1, 0, 0)), u.x);
    const float b = lerp(NoiseHash31(c + int3(0, 1, 0)), NoiseHash31(c + int3(1, 1, 0)), u.x);
    const float d = lerp(NoiseHash31(c + int3(0, 0, 1)), NoiseHash31(c + int3(1, 0, 1)), u.x);
    const float e = lerp(NoiseHash31(c + int3(0, 1, 1)), NoiseHash31(c + int3(1, 1, 1)), u.x);
    return lerp(lerp(a, b, u.y), lerp(d, e, u.y), u.z);
}

// Cellular noise in space, 0 to about 1: the distance to the nearest of random points, one in each
// cell. 1 - WorleyNoise3D is round puffs (a cumulus's billows). Each cell's point keeps to the
// middle half of it, so the 8 cells round the nearest corner hold the nearest one (all but never
// otherwise, and then only past a whole cell away, where the puffs are gone; 27 cells to be sure: the volumetric clouds' tracking asks for it thousands of times a pixel).
float WorleyNoise3D(float3 p)
{
    const float3 i = floor(p);
    const float3 f = p - i;
    const int3 from = int3(f.x < 0.5 ? -1 : 0, f.y < 0.5 ? -1 : 0, f.z < 0.5 ? -1 : 0);
    float nearest = 8.0;
    [unroll]
    for (int z = 0; z <= 1; ++z)
        [unroll]
        for (int y = 0; y <= 1; ++y)
            [unroll]
            for (int x = 0; x <= 1; ++x)
            {
                const int3 cell = from + int3(x, y, z);
                const float3 toPoint = float3(cell) + 0.25 + 0.5 * NoiseHash33(int3(i) + cell) - f;
                nearest = min(nearest, dot(toPoint, toPoint));
            }
    return sqrt(nearest);
}

// Value noise in space summed over `octaves` (at most 8), 0 to 1.
float FractalNoise3D(float3 p, int octaves, float footprint)
{
    float sum = 0.0;
    float total = 0.0;
    float amplitude = 0.5;
    float frequency = 1.0;
    for (int o = 0; o < min(octaves, 8); ++o)
    {
        const float keep = NoiseOctaveWeight(frequency, footprint);
        if (keep <= 0.0)
            break;
        sum += amplitude * lerp(0.5, ValueNoise3D(p * frequency + float3(17.3, 5.1, 9.7) * float(o)), keep);
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.03;
    }
    return total > 0.0 ? sum / total : 0.5;
}

// Round puffs in space summed over `octaves` (at most 8): 1 - WorleyNoise3D at each, 0 to 1.
float FractalPuffs3D(float3 p, int octaves, float footprint)
{
    float sum = 0.0;
    float total = 0.0;
    float amplitude = 0.5;
    float frequency = 1.0;
    for (int o = 0; o < min(octaves, 8); ++o)
    {
        const float keep = NoiseOctaveWeight(frequency, footprint);
        if (keep <= 0.0)
            break;
        sum += amplitude * lerp(0.5, 1.0 - WorleyNoise3D(p * frequency + float3(31.7, 11.9, 23.3) * float(o)), keep);
        total += amplitude;
        amplitude *= 0.5;
        frequency *= 2.11;
    }
    return total > 0.0 ? sum / total : 0.5;
}

#endif // RAY_NOISE_HLSLI
