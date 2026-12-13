// RayEngine - the simulated ocean's waves (Water Realistic, docs/research/water-realism.md, R1):
// what the C++ side (which draws the starting waves and tests all of it) and the GPU (which moves
// them every frame and turns them into heights and slopes with FFTs: water/Ocean.hlsl) share.
//
// The sea is thousands of waves summed (Tessendorf, "Simulating Ocean Water", 2001): on a grid of
// wavenumbers, each cell a wave with a random start drawn from a spectrum, the measured shape of how
// much wave there is at each length and direction (JONSWAP: a peak, sharper for swell, falling off
// for short waves). Two spectra add up: the **swell** (long, regular waves from storms far away: the
// Water's Swell Height, Length and Direction) and the **wind sea** (the local wind's chop: from the
// scene's Wind, or the Water's own). Every wave moves at its own deep-water speed, so the pattern
// never repeats in time. Three grids of different sizes (cascades) share the wavenumbers out: the
// big one the long waves, the small one the ripples, so no grid's repeat shows.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_OCEAN_SPECTRUM_H
#define RAY_OCEAN_SPECTRUM_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
#include <cstdint>
namespace ray::shader
{
using namespace donut::math;
#define OCEAN_INLINE inline
#define OCEAN_OUT(type) type&
inline float OceanSqrt(float x) { return std::sqrt(x); }
inline float OceanExp(float x) { return std::exp(x); }
inline float OceanPow(float x, float y) { return std::pow(x, y); }
inline float OceanCos(float x) { return std::cos(x); }
inline float OceanSin(float x) { return std::sin(x); }
inline float OceanAtan2(float y, float x) { return std::atan2(y, x); }
inline float OceanFrac(float x) { return x - std::floor(x); }
inline float OceanLog(float x) { return std::log(x); }
inline float OceanFloor(float x) { return std::floor(x); }
#else
#define OCEAN_INLINE
#define OCEAN_OUT(type) out type
float OceanSqrt(float x) { return sqrt(x); }
float OceanExp(float x) { return exp(x); }
float OceanPow(float x, float y) { return pow(x, y); }
float OceanCos(float x) { return cos(x); }
float OceanSin(float x) { return sin(x); }
float OceanAtan2(float y, float x) { return atan2(y, x); }
float OceanFrac(float x) { return frac(x); }
float OceanLog(float x) { return log(x); }
float OceanFloor(float x) { return floor(x); }
#endif

#define OCEAN_N 256                 // each cascade's grid: 256 x 256 waves
#define OCEAN_LOG2_N 8
#define OCEAN_CASCADES 3
#define OCEAN_GRAVITY 9.81f
#define OCEAN_PI 3.14159265f

// The Ocean's rings of tiles round the camera (src/WaterContent.h: kWaterTileSize, kOceanLevels and
// their squares), for the waves to meet across rings: ring 0 a 4 x 4 of the smallest tiles, ring L
// beyond it the same of tiles twice as big with the middle 2 x 2 left out, so the edge between ring
// L and L + 1 is 16 x 2^L metres out (the bigger of x and z from the centre). The near rings have
// OCEAN_RING_QUADS squares a tile across, the far ones OCEAN_FAR_QUADS.
#define OCEAN_RING_TILE 8.0f
#define OCEAN_RING_LEVELS 4
#define OCEAN_RING_QUADS 80.0f
#define OCEAN_FAR_QUADS 16.0f

// The Ocean's detail (View > Debug > Ocean Detail; 2026-11-10: its rings' Deform and refit
// about 1 ms a frame on the laptop, every ring at 80 squares): how many squares each near ring's
// tiles have. High, every ring OCEAN_RING_QUADS (10 cm at the camera to 80 cm out at 128 m); Medium,
// 80 80 40 40; Low, 80 40 40 16. Each ring's spacing a whole number of times the ring inside it,
// the far water's too, so a coarser ring's edge lands on the finer one's vertices (no cracks:
// OceanRingOffset). The nearest ring is always at 10 cm.
#define OCEAN_DETAIL_HIGH 0u
#define OCEAN_DETAIL_MEDIUM 1u
#define OCEAN_DETAIL_LOW 2u
OCEAN_INLINE float OceanRingQuads(uint detail, int level)
{
    if (level >= OCEAN_RING_LEVELS)
        return OCEAN_FAR_QUADS;
    if (detail == OCEAN_DETAIL_MEDIUM)
        return level < 2 ? 80.0f : 40.0f;
    if (detail == OCEAN_DETAIL_LOW)
        return level == 0 ? 80.0f : (level < 3 ? 40.0f : 16.0f);
    return OCEAN_RING_QUADS;
}

// The cascades' sizes, metres across (each grid repeats every that many metres), and where their
// wavenumbers part: cascade c takes |k| from OceanCascadeKMin(c) up to OceanCascadeKMin(c + 1), so
// every wave is in exactly one (the big grid the swell, the middle the chop, the small the ripples).
OCEAN_INLINE float OceanCascadeSize(int cascade)
{
    return cascade == 0 ? 512.0f : (cascade == 1 ? 64.0f : 8.0f);
}

OCEAN_INLINE float OceanCascadeKMin(int cascade)
{
    // (6 cycles across the next grid down: below that, the bigger grid's spacing is fine enough.)
    return cascade <= 0 ? 0.0f : (cascade >= OCEAN_CASCADES ? 1.0e9f : 2.0f * OCEAN_PI * 6.0f / OceanCascadeSize(cascade));
}

// The wavenumber (radians per metre, along x and z) of grid cell (n, m) of a cascade `size` metres
// across: the grid is centred, cell N/2 the zero wave.
OCEAN_INLINE float2 OceanWaveNumber(int n, int m, float size)
{
    return float2(float(n - OCEAN_N / 2), float(m - OCEAN_N / 2)) * (2.0f * OCEAN_PI / size);
}

// How fast a wave of wavenumber `k` turns (radians a second): deep water (shoaling comes with R4).
OCEAN_INLINE float OceanFrequency(float k)
{
    return OceanSqrt(OCEAN_GRAVITY * k);
}

// The sea repeats every OCEAN_REPEAT seconds: each wave's frequency rounded down to a whole number of
// turns in that time (Tessendorf's trick), so the time can wrap round (OceanPass) and a wave's phase
// stays exact in a float however long the editor runs. Nobody sees a 1,000-second loop of thousands of
// waves.
#define OCEAN_REPEAT 1000.0f
OCEAN_INLINE float OceanTurnRate(float k)
{
    const float step = 2.0f * OCEAN_PI / OCEAN_REPEAT;
    const float omega = OceanFrequency(k);
    return float(int(omega / step)) * step;
}

// Where a wave of wavenumber `k` is in its turning at `cycle` (how far through the sea's repeat we
// are, 0 to 1: the time over OCEAN_REPEAT), radians from -pi to pi. Worked out in whole turns first
// and only then made an angle: the GPU's cos and sin are only promised to be accurate for angles
// near zero (within about 100 pi), and the small ripples turn thousands of times in a repeat, so
// their angle as seconds times speed would reach tens of thousands of radians, where the GPU's
// answer can be off by a lot and different frame to frame (the waves jittered: 2026-10-21).
OCEAN_INLINE float OceanPhase(float k, float cycle)
{
    const float turns = float(int(OceanFrequency(k) / (2.0f * OCEAN_PI / OCEAN_REPEAT)));   // (whole turns a repeat)
    return 2.0f * OCEAN_PI * (OceanFrac(turns * cycle + 0.5f) - 0.5f);
}

// JONSWAP: the energy at frequency `omega` (m^2 s) of a sea peaking at `peak` (radians a second),
// with `alpha` its strength and `gamma` how sharp its peak is (3.3 a wind sea, more for swell).
OCEAN_INLINE float OceanJonswap(float omega, float peak, float alpha, float gamma)
{
    if (!(omega > 0.0f) || !(peak > 0.0f))
        return 0.0f;
    const float sigma = omega <= peak ? 0.07f : 0.09f;
    const float d = (omega - peak) / (sigma * peak);
    const float r = OceanExp(-0.5f * d * d);
    const float ratio = peak / omega;
    return alpha * OCEAN_GRAVITY * OCEAN_GRAVITY * OceanPow(omega, -5.0f) * OceanExp(-1.25f * ratio * ratio * ratio * ratio) * OceanPow(gamma, r);
}

// A fully grown wind sea's peak frequency and strength for wind `speed` (m/s, ten metres up) blowing
// over `fetch` metres of open water (Hasselmann et al., the JONSWAP fit).
OCEAN_INLINE float OceanWindPeak(float speed, float fetch)
{
    const float u = speed > 0.1f ? speed : 0.1f;
    const float f = fetch > 1.0f ? fetch : 1.0f;
    return 22.0f * OceanPow(OCEAN_GRAVITY * OCEAN_GRAVITY / (u * f), 1.0f / 3.0f);
}

OCEAN_INLINE float OceanWindAlpha(float speed, float fetch)
{
    const float u = speed > 0.1f ? speed : 0.1f;
    const float f = fetch > 1.0f ? fetch : 1.0f;
    return 0.076f * OceanPow(u * u / (f * OCEAN_GRAVITY), 0.22f);
}

// How the energy spreads round the main direction: cos^(2s) of half the angle away (Longuet-Higgins),
// before normalising (the C++ side divides by its integral); bigger `s`, narrower (swell about 40,
// a wind sea about 8).
OCEAN_INLINE float OceanSpreadShape(float angleAway, float s)
{
    const float c = OceanCos(0.5f * angleAway);
    return OceanPow(c > 0.0f ? c : 0.0f, 2.0f * s);
}

// ---- The starting waves (made on the GPU: water/OceanStart.hlsl; the tests' copy: SceneOcean's
// OceanStartingWaves) -------------------------------------------------------------------------------
// The spectrum's shape: how sharp each sea's peak is (JONSWAP's gamma) and how widely it spreads
// round its direction (OceanSpreadShape's s).
#define OCEAN_SWELL_GAMMA 6.0f      // swell: a sharp peak (one length dominates)
#define OCEAN_WIND_GAMMA 3.3f       // a wind sea (JONSWAP's mean)
#define OCEAN_SWELL_SPREAD 40.0f    // swell: narrow (it comes from one far storm)
#define OCEAN_WIND_SPREAD 8.0f

// What the GPU needs to make one cascade's starting waves: the two seas' peaks (radians a second),
// strengths (JONSWAP's alpha; 0: none), directions (radians, 0 towards +Z) and spreading normalisers,
// worked out on the CPU from the Water's settings (SceneOcean's OceanSpectrumFrom: a few numbers,
// cheap enough to change every frame as the wind does).
struct OceanSpectrumParameters
{
    float swellPeak;
    float swellAlpha;
    float swellAngle;
    float swellNorm;
    float windPeak;
    float windAlpha;
    float windAngle;
    float windNorm;
    uint cascade;
    uint seed;      // a different sea for each
    // The slopes' covariance (x x, z z, x z) of the capillary ripples, shorter than the finest cascade's
    // waves (millimetres to a few centimetres, from the wind: SceneOcean's OceanCapillarySlopes): never
    // drawn at any level, so always in the glitter (the finest cascade's table, from its level 0).
    float capillaryXX;
    float capillaryZZ;
    float capillaryXZ;
    // The open sea's mean square slope Cox and Munk measured from the sun's glitter for this wind
    // (0.003 + 0.00512 x its speed, clean water: OceanMeasuredSlopes), plus the swell's own (they
    // measured wind seas: SceneOcean's OceanSwellSlopes): the glitter's slopes are scaled
    // down to it where the simulated sea is steeper (OceanUnseenSlopes; 2026-10-22, the
    // reference renderer's narrower path against the real-time one's wide, milky band).
    float measuredSlopes;
    // How much of the waves the shading draws far off (the Water's Wave Detail, 0 to 1:
    // surface/Ocean.hlsli's OceanDetailScale).
    float waveDetail;
    // 1: the sun's glitter as separate sparks near the camera (the Water's Glints, water R8e:
    // water/Glitter.h's GlintRatio); 0: the smooth average everywhere.
    float glints;
};

// Cox and Munk's mean square slope of the open sea in a wind of `speed` metres a second, ten metres
// up (both axes together; clean water: "Measurement of the roughness of the sea surface from
// photographs of the sun's glitter", 1954).
OCEAN_INLINE float OceanMeasuredSlopes(float speed)
{
    return 0.003f + 0.00512f * (speed > 0.0f ? speed : 0.0f);
}

// A well-mixed 32-bit hash (PCG's output step).
OCEAN_INLINE uint OceanHash(uint x)
{
    const uint state = x * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

// The random start of grid cell (n, m)'s wave: two independent normal draws (Box-Muller) from a hash
// of the cell, so each cell's is its own and the same every time (the sea keeps its pattern as the
// wind changes its waves' sizes).
OCEAN_INLINE float2 OceanCellGauss(int n, int m, uint cascade, uint seed)
{
    const uint a = OceanHash(uint(n) + uint(OCEAN_N) * (uint(m) + uint(OCEAN_N) * (cascade + 4u * seed)));
    const uint b = OceanHash(a ^ 0x9e3779b9u);
    const float u = (float(a >> 8u) + 0.5f) * (1.0f / 16777216.0f);
    const float v = (float(b >> 8u) + 0.5f) * (1.0f / 16777216.0f);
    const float radius = OceanSqrt(-2.0f * OceanLog(u));
    return float2(radius * OceanCos(2.0f * OCEAN_PI * v), radius * OceanSin(2.0f * OCEAN_PI * v));
}

// Angle `a` minus `b`, wrapped to -pi to pi.
OCEAN_INLINE float OceanAngleAway(float a, float b)
{
    const float d = a - b;
    return d - 2.0f * OCEAN_PI * float(int(OceanFloor(d / (2.0f * OCEAN_PI) + 0.5f)));
}

// Grid cell (n, m)'s wave's amplitude (metres; its expected power is the square): the spectrum's
// energy there over the cell's area of wavenumbers. 0 at the grid's edge (no opposite cell) and
// outside the cascade's share of wavenumbers (OceanCascadeKMin).
OCEAN_INLINE float OceanCellAmplitude(int n, int m, OceanSpectrumParameters p)
{
    if (n == 0 || m == 0)
        return 0.0f;
    const int cascade = int(p.cascade);
    const float size = OceanCascadeSize(cascade);
    const float2 k = OceanWaveNumber(n, m, size);
    const float kLength = OceanSqrt(k.x * k.x + k.y * k.y);
    if (!(kLength > 0.0f) || kLength < OceanCascadeKMin(cascade) || kLength >= OceanCascadeKMin(cascade + 1))
        return 0.0f;
    const float omega = OceanFrequency(kLength);
    const float angle = OceanAtan2(k.x, k.y);   // (0 towards +Z, as the Wind)
    float directional = 0.0f;
    if (p.swellAlpha > 0.0f)
        directional += OceanJonswap(omega, p.swellPeak, p.swellAlpha, OCEAN_SWELL_GAMMA) * p.swellNorm
            * OceanSpreadShape(OceanAngleAway(angle, p.swellAngle), OCEAN_SWELL_SPREAD);
    if (p.windAlpha > 0.0f)
        directional += OceanJonswap(omega, p.windPeak, p.windAlpha, OCEAN_WIND_GAMMA) * p.windNorm
            * OceanSpreadShape(OceanAngleAway(angle, p.windAngle), OCEAN_WIND_SPREAD);
    // Per unit of wavenumber area: times d(omega)/dk over k (polar to x, z).
    const float energy = directional * (OCEAN_GRAVITY / (2.0f * omega)) / kLength;
    const float dk = 2.0f * OCEAN_PI / size;
    return OceanSqrt((energy > 0.0f ? energy : 0.0f) * dk * dk * 0.5f);
}

// Grid cell (n, m)'s starting wave, as OceanEvolve takes it: its own (x, y) and the complex conjugate
// of the opposite cell's (z, w). 0 along the grid's edge.
OCEAN_INLINE float4 OceanStartingWave(int n, int m, OceanSpectrumParameters p)
{
    if (n == 0 || m == 0)
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    const float root2 = 1.41421356f;
    const float2 here = OceanCellGauss(n, m, p.cascade, p.seed) * (OceanCellAmplitude(n, m, p) / root2);
    const int on = OCEAN_N - n, om = OCEAN_N - m;
    const float2 opposite = OceanCellGauss(on, om, p.cascade, p.seed) * (OceanCellAmplitude(on, om, p) / root2);
    return float4(here.x, here.y, opposite.x, -opposite.y);
}

// ---- The sun's glitter: the slopes of waves too small to draw (water R7) ------------------------
// Far off, a pixel covers many small waves; the textures' smaller levels average them away (no
// shimmer), but the light they'd reflect doesn't go: their slopes spread the sun's reflection into
// the long glitter path. The engine keeps, per cascade and smaller level, the slopes' covariance of
// every wave that level has averaged away (water/OceanStart.hlsl's table); the Water shader tilts
// its normal at random by that much (surface/Ocean.hlsli's OceanGlitter).

// The smaller level of a cascade's textures from which cell (n, m)'s wave is averaged away (too
// short for that level's texels to hold: under two of them a wavelength); OCEAN_LOG2_N + 1 for the
// zero wave, which never is.
OCEAN_INLINE uint OceanLostLevel(int n, int m)
{
    const int dn = n - OCEAN_N / 2, dm = m - OCEAN_N / 2;
    const int across = (dn < 0 ? -dn : dn) > (dm < 0 ? -dm : dm) ? (dn < 0 ? -dn : dn) : (dm < 0 ? -dm : dm);
    for (uint level = 0u; level <= uint(OCEAN_LOG2_N); ++level)
        if (across > int(uint(OCEAN_N) >> (level + 1u)))
            return level;
    return uint(OCEAN_LOG2_N) + 1u;
}

// Cell (n, m)'s wave's share of the surface's slopes: their covariance (x x, z z, x z), from its
// expected power (both ways round: it and the opposite cell make a real wave).
OCEAN_INLINE float3 OceanCellSlopeCovariance(int n, int m, OceanSpectrumParameters p)
{
    const float a = OceanCellAmplitude(n, m, p);
    const float2 k = OceanWaveNumber(n, m, OceanCascadeSize(int(p.cascade)));
    const float power = 2.0f * a * a;
    return float3(k.x * k.x, k.y * k.y, k.x * k.y) * power;
}

// ---- The FFT's steps (the GPU's groupshared loop and the tests' CPU copy of it) ----------------
// An inverse transform of OCEAN_N values in place, radix 2: the values loaded in bit-reversed order,
// then OCEAN_LOG2_N stages of OCEAN_N / 2 butterflies each.
OCEAN_INLINE uint OceanBitReverse(uint i)
{
    uint r = 0u;
    for (uint b = 0u; b < uint(OCEAN_LOG2_N); ++b)
    {
        r = (r << 1u) | (i & 1u);
        i >>= 1u;
    }
    return r;
}

// Butterfly `p` (0 to OCEAN_N / 2 - 1) of the stage whose blocks are `length` long (2, 4, ... N): the
// two values it combines, and its twiddle factor (cos, sin) for the inverse transform.
OCEAN_INLINE void OceanButterfly(uint p, uint length, OCEAN_OUT(uint) first, OCEAN_OUT(uint) second, OCEAN_OUT(float2) twiddle)
{
    const uint half = length / 2u;
    const uint block = p / half;
    const uint k = p - block * half;
    first = block * length + k;
    second = first + half;
    const float angle = 2.0f * OCEAN_PI * float(k) / float(length);
    twiddle = float2(OceanCos(angle), OceanSin(angle));
}

OCEAN_INLINE float2 OceanComplexMul(float2 a, float2 b)
{
    return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

// The waves at time `t` in grid cell (n, m) of a cascade, from its starting waves h0 (the cell's,
// and the complex conjugate of the opposite cell's: `h0` holds both), packed for the transforms as
// four complex fields whose real and imaginary parts are each a real field after it:
//   [0] sideways x + i sideways z      [1] height + i d(sideways x)/dz
//   [2] d(height)/dx + i d(height)/dz  [3] d(sideways x)/dx + i d(sideways z)/dz
// `out0` holds [0] and [1], `out1` [2] and [3]. A cell's wave travels along its wavenumber (h0(k)
// turns as e^(-i omega t)); the sideways movement is towards the crests (i k / |k| times the height:
// the surface bunches up at a crest, its fold there below 1), so choppiness sharpens the crests.
// `cycle`: the time as a fraction of the repeat (OceanPhase).
OCEAN_INLINE void OceanEvolve(float4 h0, float2 k, float cycle, OCEAN_OUT(float4) out0, OCEAN_OUT(float4) out1)
{
    const float kLength = OceanSqrt(k.x * k.x + k.y * k.y);
    const float phase = OceanPhase(kLength, cycle);
    const float2 turn = float2(OceanCos(phase), OceanSin(phase));
    // h0(k) e^(-i omega t) + conj(h0(-k)) e^(i omega t)
    const float2 h = OceanComplexMul(float2(h0.x, h0.y), float2(turn.x, -turn.y)) + OceanComplexMul(float2(h0.z, h0.w), turn);
    const float2 i_h = float2(-h.y, h.x);   // i * h
    const float invK = kLength > 1e-6f ? 1.0f / kLength : 0.0f;
    const float2 dx = i_h * (k.x * invK);    // i (kx / k) h: towards the crests
    const float2 dz = i_h * (k.y * invK);
    const float2 f0 = dx + float2(-dz.y, dz.x);                                                   // dx + i dz
    const float2 dxdz = -h * (k.x * k.y * invK);                                                  // (i kz)(i kx / k) h
    const float2 f1 = h + float2(-dxdz.y, dxdz.x);                                                // h + i dDx/dz
    const float2 hx = i_h * k.x;
    const float2 hz = i_h * k.y;
    const float2 f2 = hx + float2(-hz.y, hz.x);                                                   // dh/dx + i dh/dz
    const float2 dxx = -h * (k.x * k.x * invK);
    const float2 dzz = -h * (k.y * k.y * invK);
    const float2 f3 = dxx + float2(-dzz.y, dzz.x);                                                // dDx/dx + i dDz/dz
    out0 = float4(f0.x, f0.y, f1.x, f1.y);
    out1 = float4(f2.x, f2.y, f3.x, f3.y);
}

// The sign the centred grid leaves on every value after the transforms: (-1)^(x + z).
OCEAN_INLINE float OceanGridSign(uint x, uint z)
{
    return ((x + z) & 1u) != 0u ? -1.0f : 1.0f;
}

#undef OCEAN_INLINE
#undef OCEAN_OUT

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_OCEAN_SPECTRUM_H
