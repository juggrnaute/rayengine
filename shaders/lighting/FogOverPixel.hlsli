// RayEngine - the height fog in front of what a pixel shows: the light it adds and how much of
// what's behind it still gets through. Shared by Composite.hlsl (with a denoiser that takes the
// light in parts: added after it) and DlssInputs.hlsl (with DLSS Ray Reconstruction: handed to it as its transparency
// layer, so it smooths the fog's edges with everything else; 2026-10-13: added after it,
// the jittered rays made the fog flicker along the doorway's edges).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_FOG_OVER_PIXEL_HLSLI
#define RAY_LIGHTING_FOG_OVER_PIXEL_HLSLI

#include "particles/ParticleShapes.hlsli"   // (sharp particles seen in a mirror: ParticlesAlong)

#include "particles/Particles.h"   // (FOG_SMOKE_*)
#include "fog/FogSky.hlsli"            // (the sky's light on the fog, as the grid takes it)

struct FogOverPixelResult
{
    float3 light;           // added towards the camera
    float  transmittance;   // what's behind is multiplied by this
    float4 grid;            // the froxel grid's lookup (the spikes debug view shows it as it is)
};

// The integrated grid up to slice boundary `b` (0 to `slices`, fractional): the light gathered and
// the transmittance. The grid stores each slice's far side: boundary b is texel b - 1; before the
// first boundary, blended from nothing (no light, full transmittance) to it.
float4 FogGridUpTo(float2 uv, float b, float slices)
{
    const float w = (max(b, 1.0) - 0.5) / slices;
    const float4 grid = t_FogIntegrated.SampleLevel(s_FogLinear, float3(uv, w), 0);
    return b < 1.0 ? lerp(float4(0.0, 0.0, 0.0, 1.0), grid, b) : grid;
}

// ---- Smoke (particles P3) ----------------------------------------------------------------------
// Soft particles' smoke is held in a volume of its own (fog/FogSmoke.hlsl), finer than the fog's grid,
// and drawn here, per pixel: the pixel's ray marched through it up to what it hits, each step's smoke
// lit by the light the fog's grid holds there (its shadows, and the smoke's own shadow on itself,
// included), scattered towards the camera.

// How much of the light coming from `dir` (unit) reaches `p` through the smoke's own volume: a few
// looks along the way out of its box. Where the fog's grid doesn't hold the light (outside the
// camera's view: smoke seen in a mirror, behind the camera), its self-shadow, so the side away from
// the sun is dark there too (2026-11-02: in a mirror it was half dark, half pale where it left
// the camera's view; "the darker one is what I think it should look like").
float SmokeThroughToward(float3 p, float3 dir)
{
    const float volumes = g_Const.volumeCount == 0u ? 1.0 : VolumesThrough(g_Const.volumeCount, p, dir, 1.0e4, 8u, 0.5);   // (and the Volumes)
    if (g_Const.smokeOn == 0u)
        return volumes;
    const float3 size = g_Const.smokeCell * float(g_Const.smokeCells);
    const float3 inv = 1.0 / select(abs(dir) > 1e-8, dir, 1e-8);
    const float3 tA = (g_Const.smokeOrigin - p) * inv;
    const float3 tB = (g_Const.smokeOrigin + size - p) * inv;
    const float leave = max(min(min(max(tA.x, tB.x), max(tA.y, tB.y)), max(tA.z, tB.z)), 0.0);
    if (!(leave > 0.0))
        return volumes;
    const uint steps = 8u;
    const float step = leave / float(steps);
    float depth = 0.0;
    for (uint i = 0; i < steps; ++i)
    {
        const float3 uvw = (p + dir * (step * (float(i) + 0.5)) - g_Const.smokeOrigin) / size;
        depth += t_SmokeVolume.SampleLevel(s_FogLinear, uvw, 0).x;
    }
    return exp(-depth * step) * volumes;
}

// The light arriving at `p` where the fog's grid doesn't hold it (outside its reach or view, or a cell
// it left unlit): the sun and the sky's average, without other shadows, as the far fog takes them
// (S0, S1), each through the smoke on its way (SmokeThroughToward: the sun's from the sun, the sky's
// from straight up).
void SmokeFarLight(float3 p, out float3 s0, out float3 s1)
{
    s0 = 0.0;
    s1 = 0.0;
    if (SunEnabled(g_Const.sun))
    {
        const float3 sun = g_Const.sun.irradiance * SmokeThroughToward(p, g_Const.sun.direction);
        s0 += sun;
        s1 += dot(sun, float3(0.2126, 0.7152, 0.0722)) * g_Const.sun.direction;
    }
    // (The sky all round, as the grid takes it, fog/FogSky.hlsli: 4 pi times its average, dimmed by what
    // the fog over it absorbs; its own smoke over it in the way.)
    const float3 sky = max(t_SkyAverage.Load(int3(0, 0, 0)).rgb, 0.0) * 12.5663706 * FogSkyKept(g_Const.fog, p)
        * SmokeThroughToward(p, float3(0.0, 1.0, 0.0));
    s0 += sky;
    s1 += dot(sky, float3(0.2126, 0.7152, 0.0722)) * float3(0.0, 0.25, 0.0);
    if (g_Const.volumeCount != 0u)
        s0 *= VolumesScatteredAgain(g_Const.volumeCount, p, float2(0.8, 0.1));   // (and scattering on inside a Volume, as the grid's)
}

// The light arriving where `p` is, as the fog's grid holds it this frame (S0, S1), smoothly between
// cells; next to a cell the grid left unlit, that cell's own; where the grid has none, SmokeFarLight.
// (False: the grid has none there.)
bool SmokeGridLight(float3 p, out float3 s0, out float3 s1)
{
    s0 = s1 = 0.0;
    const CameraConstants cam = g_Const.camera;
    const float3 d = p - cam.position;
    const float depth = dot(d, cam.forward);
    if (depth <= 1e-3)
        return false;
    const float3 uvw = float3(dot(d, cam.right) / (depth * cam.tanHalfFovY * cam.aspect) * 0.5 + 0.5,
        0.5 - dot(d, cam.up) / (depth * cam.tanHalfFovY) * 0.5, sqrt(depth / max(g_Const.fog.maxDistance, 1e-3)));
    if (any(uvw < 0.0) || any(uvw >= 1.0))
        return false;
    float4 a = g_Const.smokeLight == 0u ? t_FogArriving0.SampleLevel(s_FogLinear, uvw, 0) : t_FogArriving1.SampleLevel(s_FogLinear, uvw, 0);
    float4 b = g_Const.smokeLight == 0u ? t_FogArrivingDirection0.SampleLevel(s_FogLinear, uvw, 0) : t_FogArrivingDirection1.SampleLevel(s_FogLinear, uvw, 0);
    if (a.a < 0.0)
    {
        // (A skipped cell among the eight blended (behind a surface, as next to the floor): the eight
        // blended by hand, the skipped ones left out, so the light stays smooth there, not blocky.)
        uint3 size;
        t_FogArriving0.GetDimensions(size.x, size.y, size.z);
        const float3 at = uvw * float3(size) - 0.5;
        const int3 base = int3(floor(at));
        const float3 f = at - float3(base);
        float4 sumA = 0.0, sumB = 0.0;
        float weight = 0.0;
        for (uint corner = 0; corner < 8u; ++corner)
        {
            const int3 offset = int3(corner & 1u, (corner >> 1) & 1u, (corner >> 2) & 1u);
            const int3 cell = clamp(base + offset, 0, int3(size) - 1);
            const float4 ca = g_Const.smokeLight == 0u ? t_FogArriving0.Load(int4(cell, 0)) : t_FogArriving1.Load(int4(cell, 0));
            if (ca.a < 0.0)
                continue;
            const float3 w3 = select(offset != 0, f, 1.0 - f);
            const float w = w3.x * w3.y * w3.z + 1e-4;
            sumA += ca * w;
            sumB += (g_Const.smokeLight == 0u ? t_FogArrivingDirection0.Load(int4(cell, 0)) : t_FogArrivingDirection1.Load(int4(cell, 0))) * w;
            weight += w;
        }
        if (!(weight > 0.0))
            return false;
        a = sumA / weight;
        b = sumB / weight;
    }
    s0 = max(a.rgb, 0.0);
    s1 = b.xyz;
    // The sky's light, which the grid holds only as the share of the sky each cell sees (b.w; FogSky.hlsli).
    if (g_Const.fogSkyShare != 0u)
        s0 += max(t_SkyAverage.Load(int3(0, 0, 0)).rgb, 0.0) * 12.5663706 * max(b.w, 0.0) * FogSkyKept(g_Const.fog, p);
    return true;
}

void SmokeArriving(float3 p, out float3 s0, out float3 s1)
{
    if (!SmokeGridLight(p, s0, s1))
        SmokeFarLight(p, s0, s1);
}

// The smoke along `dir` from `origin` over [0, `distance`]: the light it sends back along the ray (rgb),
// how much gets through it (a), and how far along it its smoke mostly is (the point the ray's
// transmittance falls halfway through it: the fog's light is split there, in front and behind).
struct SmokeOverRay
{
    float3 light;
    float through;
    float middle;
};

SmokeOverRay ParticleSmokeAlongRay(float3 origin, float3 dir, float distance, float jitter)
{
    SmokeOverRay r;
    r.light = 0.0;
    r.through = 1.0;
    r.middle = 0.0;
    if (g_Const.smokeOn == 0u)
        return r;
    // Where the ray is inside the volume.
    const float3 size = g_Const.smokeCell * float(g_Const.smokeCells);
    const float3 inv = 1.0 / select(abs(dir) > 1e-8, dir, 1e-8);
    const float3 tA = (g_Const.smokeOrigin - origin) * inv;
    const float3 tB = (g_Const.smokeOrigin + size - origin) * inv;
    const float3 tNear = min(tA, tB), tFar = max(tA, tB);
    const float t0 = max(max(max(tNear.x, tNear.y), tNear.z), 0.0);
    const float t1 = min(min(min(tFar.x, tFar.y), tFar.z), distance);
    if (!(t1 > t0))
        return r;
    // Steps of about a cell along the ray (the cells are boxes: a cell's length in its direction), at
    // most FOG_SMOKE_MARCH_STEPS, each pixel's starting at its own place within the first (`jitter`,
    // 0 to 1, changing from frame to frame): no bands where the steps fall, a fine grain the denoiser
    // and DLSS smooth instead.
    const float cellAlong = 1.0 / max(length(dir / g_Const.smokeCell), 1e-6);
    const uint steps = clamp(uint(ceil((t1 - t0) / cellAlong)), 1u, FOG_SMOKE_MARCH_STEPS);
    const float step = (t1 - t0) / float(steps);
    const float halfThrough = 0.5;
    bool middleFound = false;
    for (uint i = 0; i < steps; ++i)
    {
        const float t = t0 + step * (float(i) + jitter);
        const float3 p = origin + dir * t;
        const float3 uvw = (p - g_Const.smokeOrigin) / size;
        const float4 v = t_SmokeVolume.SampleLevel(s_FogLinear, uvw, 0);
        const float sigma = v.x;
        if (!(sigma > 1e-5))
            continue;
        const float3 colour = saturate(v.yzw / sigma);
        float3 s0, s1;
        SmokeArriving(p, s0, s1);
        const float3 scattered = FogInScattered(s0, s1, -dir, FOG_SMOKE_ANISOTROPY) * colour * sigma;
        const float through = exp(-sigma * step);
        // (Over the step, dimmed by the smoke along it: the energy-conserving form, as the fog's.)
        r.light += r.through * scattered * (1.0 - through) / sigma;
        r.through *= through;
        if (!middleFound && r.through < halfThrough)
        {
            r.middle = t;
            middleFound = true;
        }
    }
    if (!middleFound)
        r.middle = r.through < 1.0 ? 0.5 * (t0 + t1) : 0.0;
    return r;
}

// One Volume along the ray over [`t0`, `t1`] of it, the same way, its glow added.
SmokeOverRay VolumeAlongRay(VolumeBox box, float3 origin, float3 dir, float t0, float t1, float3 start, float3 way, float jitter)
{
    SmokeOverRay r;
    r.light = 0.0;
    r.through = 1.0;
    r.middle = 0.5 * (t0 + t1);
    const uint steps = clamp(uint(ceil((t1 - t0) * length(way * box.cells))), 1u, FOG_SMOKE_MARCH_STEPS);
    const float step = (t1 - t0) / float(steps);
    bool middleFound = false;
    for (uint i = 0; i < steps && r.through > 0.003; ++i)
    {
        const float t = t0 + step * (float(i) + jitter);
        const float3 at = VolumeAtlas(box, start + way * t);
        const float4 v = t_VolumeShape.SampleLevel(VOLUME_SAMPLER, at, 0) * box.strength;
        const float3 glow = t_VolumeGlow.SampleLevel(VOLUME_SAMPLER, at, 0).rgb * box.strength;
        const float sigma = v.x;
        if (!(sigma > 1e-5))
        {
            r.light += r.through * glow * step;
            continue;
        }
        float3 s0, s1;
        SmokeArriving(origin + dir * t, s0, s1);
        const float3 sent = FogInScattered(s0, s1, -dir, FOG_SMOKE_ANISOTROPY) * v.yzw + glow;   // (v.yzw: its colour times its thickness)
        const float through = exp(-sigma * step);
        r.light += r.through * sent * (1.0 - through) / sigma;
        r.through *= through;
        if (!middleFound && r.through < 0.5)
        {
            r.middle = t;
            middleFound = true;
        }
    }
    return r;
}

// The smoke and the Volumes along the ray, nearest first. (Where two overlap, each is taken whole, one behind the other.)
SmokeOverRay SmokeAlongRay(float3 origin, float3 dir, float distance, float jitter)
{
    SmokeOverRay all = ParticleSmokeAlongRay(origin, dir, distance, jitter);
    if (g_Const.volumeCount == 0u)
        return all;
    const SmokeOverRay smoke = all;
    bool smokeLeft = smoke.through < 1.0;
    all.light = 0.0;
    all.through = 1.0;
    all.middle = 0.0;
    float nearest = -1.0;       // (how far those taken so far began, and which was last: ties go by number)
    uint last = VOLUMES_MOST;
    bool middleFound = false;
    for (uint n = 0; n <= g_Const.volumeCount && n <= VOLUMES_MOST; ++n)
    {
        // The next box the ray enters.
        uint next = VOLUMES_MOST;
        float n0 = 1.0e30, n1 = 0.0;
        float3 start = 0.0, way = 0.0;
        for (uint i = 0; i < g_Const.volumeCount; ++i)
        {
            float t0, t1;
            float3 s, w;
            if (!VolumeSpan(t_VolumeBoxes[i], origin, dir, distance, t0, t1, s, w))
                continue;
            if ((t0 > nearest || (t0 == nearest && last != VOLUMES_MOST && i > last)) && t0 < n0)
            {
                next = i;
                n0 = t0;
                n1 = t1;
                start = s;
                way = w;
            }
        }
        // (The particles' smoke goes in where most of it is.)
        const bool takeSmoke = smokeLeft && smoke.middle <= n0;
        if (!takeSmoke && next == VOLUMES_MOST)
            break;
        SmokeOverRay one = smoke;
        if (takeSmoke)
            smokeLeft = false;
        else
        {
            one = VolumeAlongRay(t_VolumeBoxes[next], origin, dir, n0, n1, start, way, jitter);
            nearest = n0;
            last = next;
        }
        all.light += all.through * one.light;
        all.through *= one.through;
        if (!middleFound && (one.through < 1.0 || any(one.light > 0.0)))
            all.middle = one.middle;
        middleFound = middleFound || all.through < 0.5;
    }
    return all;
}

static const uint c_FogAlongRaySteps = 6;
static const uint c_FogLocalLightSteps = 8;
static const uint c_FogLocalLightsMax = 32;

// The sun's light the fog at `p` scatters back along -`dir`, per unit of scattering, with a shadow
// ray.
float3 FogSunLightAt(float3 p, float3 dir)
{
    if (!SunEnabled(g_Const.sun))
        return 0.0;
    const float3 sunDir = g_Const.sun.direction;
    const float fogToSun = FogTransmittance(g_Const.fog, p, sunDir, 1.0e4);
    if (!(fogToSun > 0.0))
        return 0.0;
    // (Light shafts in fog: leaf edges settled from the micromaps, unless the test switch asks for exact.)
    const bool fromMicromaps = (g_Const.testFlags & LIGHTING_TEST_EXACT_CUTOUT_BOUNCES) == 0;
    return g_Const.sun.irradiance * TraceTransmittance(p, sunDir, 1.0e4, fromMicromaps) * fogToSun * CloudSunTransmittance(p, sunDir)
        * FogPhase(dot(sunDir, dir), g_Const.fog.anisotropy);
}

// Where along a ray, between `t0` and `t1`, the transmittance from the origin falls to `target`
// (between the two ends'): the point a step's scattering is spread about. A step's middle could be
// high above the fog (a step can be a kilometre long, the fog a few tens of metres deep). Halving
// on the optical depth: it only grows along the ray.
float FogScatterPoint(FogConstants fog, float3 origin, float3 dir, float t0, float t1, float target)
{
    const float tau = -log(max(target, 1e-30));
    float lo = t0;
    float hi = t1;
    for (uint i = 0; i < 10; ++i)
    {
        const float mid = 0.5 * (lo + hi);
        if (FogOpticalDepth(fog, origin, dir, mid) < tau)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// One Point or Spot light's light that the fog along a ray (from `origin` out to `length`)
// scatters back towards the origin, dimmed by the fog both ways. Its light peaks where the ray
// passes closest to it, so the ray is taken in even steps of the angle under which the light sees
// it (equiangular, Kulla and Fajardo 2012), which spreads its points where the light changes and
// leaves little to chance; each step taken at `jitter` (0 to 1) of its way. No shadows.
float3 FogLocalLightAlongRay(TriangleLight light, float3 origin, float3 dir, float length, float jitter)
{
    const FogConstants fog = g_Const.fog;
    const float radius = asfloat(light.pad1);
    const float tClosest = dot(light.base - origin, dir);
    const float3 closest = origin + dir * tClosest;
    const float h = max(distance(light.base, closest), max(radius, 1e-3));   // (inside its sphere, its light stops growing)
    if (!(length > 0.0))
        return 0.0;
    float3 sum = 0.0;
    for (uint k = 0; k < c_FogLocalLightSteps; ++k)
    {
        const float2 step = FogEquiangular(tClosest, h, length, (float(k) + jitter) / float(c_FogLocalLightSteps));
        const float t = step.x;
        const float3 p = origin + dir * t;
        const float density = FogDensityAt(fog, p.y);
        if (!(density > 0.0))
            continue;
        const float3 toLight = light.base - p;
        const float d = max(sqrt(dot(toLight, toLight)), 1e-6);
        const float3 wi = toLight / d;
        const float3 arriving = SphereLightFogIrradiance(light, p) * FogTransmittance(fog, p, wi, d);
        // (The light travels along -wi and leaves along -dir: their cosine is dot(wi, dir).)
        sum += arriving * FogPhase(dot(wi, dir), fog.anisotropy) * density * FogTransmittance(fog, origin, dir, t) * step.y;
    }
    return sum / float(c_FogLocalLightSteps);
}

// The light the fog along a ray scatters back towards its origin, from the origin out to `length`
// (fog in reflections, 2026-10-15), times the Albedo, dimmed by the fog between, as seen from the
// origin:
//   the sun's: in steps spaced closer near the origin, each lit where `jitter` (0 to 1) of its
//     scattering is done (FogScatterPoint), with a shadow ray, times how much the fog there scatters
//     (exactly, from the transmittance);
//   each Point and Spot light's (the first c_FogLocalLightsMax of them): FogLocalLightAlongRay.
// The same everywhere along the ray. (The camera's fog grid was used where the camera sees the
// point: it has every light and its shadows, but where a ray left what the camera sees, the light
// changed at once to the sun's alone, and a Point light near a mirror showed as a hard-edged patch
// in it; 2026-10-15.) Lights given by emissive surfaces don't light it, nor do Point and
// Spot lights cast shadows in it.
float3 FogAlongRay(float3 origin, float3 dir, float length, float jitter)
{
    const FogConstants fog = g_Const.fog;
    float3 light = 0.0;
    if (SunEnabled(g_Const.sun) && fog.density > 0.0)   // (no thickness, the spray's fog: nothing scatters)
    {
        float previousT = 0.0;
        float previousThrough = 1.0;
        for (uint i = 1; i <= c_FogAlongRaySteps; ++i)
        {
            const float f = float(i) / float(c_FogAlongRaySteps);
            const float tEnd = length * f * f;
            const float through = FogTransmittance(fog, origin, dir, tEnd);
            const float scattered = previousThrough - through;   // (extinction x transmittance over the step, exactly)
            if (scattered > 0.0)
                light += FogSunLightAt(origin + dir * FogScatterPoint(fog, origin, dir, previousT, tEnd, lerp(previousThrough, through, jitter)), dir) * scattered;
            previousT = tEnd;
            previousThrough = through;
        }
    }
    const uint lightCount = g_Const.own.localLightCount;
    const uint localCount = min(g_Const.localLightCount, lightCount);
    for (uint l = 0; l < min(localCount, c_FogLocalLightsMax); ++l)
        light += FogLocalLightAlongRay(t_Lights[lightCount - localCount + l], origin, dir, length, jitter);
    return light * fog.albedo;
}

// The fog beyond Max Distance (fog follow-ups, 2026-10-14: the sun should glow through the
// fog at the horizon, and the far fog only darkened the sky around it): from `tStart` to `tEnd`
// along `dir`, the light it scatters towards the camera:
//   the sun's: its irradiance x the phase function towards the camera x the fog's Albedo x what
//     reaches each point through the fog from the sun and gets back (FogDistantSunWeight);
//   the sky's: the sky's light x the Albedo x how much the fog there scatters at all (1 - its
//     transmittance, dimmed by the fog in front). Even scattering would take the sky's average from
//     every direction; forward scattering mostly the sky behind the fog, along the view (looking
//     down, the sky just above the horizon): blended by Anisotropy (an approximation; the
//     reference integrates it).
// No shadows: at that distance the scene's would hardly show.
// Its two parts, each usable alone. The sun's, from its weight (FogDistantSunWeight's, or the
// sky's read between FogFarWeights' points): what's sharp across the screen is here, per pixel.
float3 FogDistantSunFrom(float3 origin, float3 dir, float weight)
{
    const FogConstants fog = g_Const.fog;
    // A fog of no thickness (the Water's Spray keeps one going for its grid) scatters nothing out
    // there: 0, without the sums (they came to 0 after 24 steps a pixel; 2026-11-13).
    if (!(fog.density > 0.0) || (g_Const.testFlags2 & LIGHTING_TEST2_NO_FAR_FOG) != 0 || !SunEnabled(g_Const.sun))
        return 0.0;
    return g_Const.sun.irradiance * FogPhase(dot(g_Const.sun.direction, dir), fog.anisotropy) * weight
        * CloudSunTransmittance(origin, g_Const.sun.direction) * fog.albedo;   // (under the clouds over the viewer: K4a)
}

// With its weight summed here: 24 steps of the fog's sums.
float3 FogDistantSun(float3 origin, float3 dir, float tStart, float tEnd)
{
    if (!(g_Const.fog.density > 0.0) || (g_Const.testFlags2 & LIGHTING_TEST2_NO_FAR_FOG) != 0 || !SunEnabled(g_Const.sun))
        return 0.0;
    return FogDistantSunFrom(origin, dir, FogDistantSunWeight(g_Const.fog, origin, dir, tStart, tEnd, g_Const.sun.direction));
}

// The sky's, in closed form (no steps): the sky's light as the grid takes it (fog/FogSky.hlsli: the
// sky's average leaning towards the sky behind, never below the horizon; dimmed by what the fog over
// it absorbs, taken where the stretch starts, so it meets the grid's without a step; 2026-11-13).
float3 FogDistantSky(float3 origin, float3 dir, float tStart, float tEnd)
{
    const FogConstants fog = g_Const.fog;
    if (!(fog.density > 0.0) || (g_Const.testFlags2 & LIGHTING_TEST2_NO_FAR_FOG) != 0)
        return 0.0;
    const float3 sky = FogSkyRadiance(t_SkyAverage, dir, fog.anisotropy)
        * FogSkyKept(fog, origin + dir * tStart);
    const float scattered = FogTransmittance(fog, origin, dir, tStart) - FogTransmittance(fog, origin, dir, tEnd);
    return sky * max(scattered, 0.0) * fog.albedo;
}

float3 FogDistantLight(float3 origin, float3 dir, float tStart, float tEnd)
{
    return FogDistantSun(origin, dir, tStart, tEnd) + FogDistantSky(origin, dir, tStart, tEnd);
}

// The sky's part of FogDistantLight alone (the sun's left out), from `tStart` to `tEnd` along `dir`:
// for a stretch the camera's grid doesn't hold whose sun FogAlongRay already gives (with its shadows):
// past glass or a mirror to a surface, or out to the sky. Without it, the fog in front of trees seen
// through a window or in a mirror had the sun's light and none of the sky's: dimmed but not hazed,
// clear beside the hazy trees seen directly (2026-11-11: "the fog does show on the horizon in
// front of sky and you can see its reflection in the water through glass, but not on the trees").
// (FogDistantSky itself since 2026-11-13: before, the whole light less its sun, the sun's 24 steps
// taken twice to cancel.)
float3 FogSkyAlongRay(float3 origin, float3 dir, float tStart, float tEnd)
{
    return FogDistantSky(origin, dir, tStart, tEnd);
}

// Sun Glow (2026-10-15): the tight bright lobe round the sun, for the sun alone, over the
// whole of a ray that leaves the scene. The grid can't hold it (it mixes every light into one), so
// it is added per pixel, without shadows: only where the pixel sees the sky, where it matters
// (looking near the sun, the fog along the ray sees the sun the same way the ray does, past
// whatever is beside it; a surface towards the sun shadows the fog in front of it).
float3 FogSunGlowFrom(float3 origin, float3 dir, float weight)
{
    const FogConstants fog = g_Const.fog;
    if (!SunEnabled(g_Const.sun) || !(fog.glow > 0.0) || !(fog.density > 0.0) || (g_Const.testFlags2 & LIGHTING_TEST2_NO_FAR_FOG) != 0)
        return 0.0;
    return g_Const.sun.irradiance * fog.albedo * (fog.glow * FogPhase(dot(g_Const.sun.direction, dir), FOG_GLOW_ANISOTROPY)) * weight
        * CloudSunTransmittance(origin, g_Const.sun.direction);   // (dimmed when clouds cover the sun: K4a)
}

float3 FogSunGlow(float3 origin, float3 dir, float distance)
{
    const FogConstants fog = g_Const.fog;
    if (!SunEnabled(g_Const.sun) || !(fog.glow > 0.0) || !(fog.density > 0.0) || (g_Const.testFlags2 & LIGHTING_TEST2_NO_FAR_FOG) != 0)
        return 0.0;
    return FogSunGlowFrom(origin, dir, FogDistantSunWeight(fog, origin, dir, 0.0, distance, g_Const.sun.direction));
}

// The far fog's sun weights for the plain sky at `at` (pixels), read between the points
// lighting/FogFarWeights.hlsl worked them out at: x from the grid's end, y from the camera.
float2 FogFarWeightsAt(float2 at)
{
    uint2 size;
    u_FogFarWeights.GetDimensions(size.x, size.y);
    const float2 p = max(at / float(FOG_FAR_WEIGHT_STEP), 0.0);
    const float2 whole = floor(p);
    const float2 f = p - whole;
    const int2 last = int2(size) - 1;
    const int2 a = min(int2(whole), last);
    const int2 b = min(a + 1, last);
    return lerp(lerp(u_FogFarWeights[a], u_FogFarWeights[int2(b.x, a.y)], f.x),
                lerp(u_FogFarWeights[int2(a.x, b.y)], u_FogFarWeights[b], f.x), f.y);
}

// `at`: the point of the screen the pixel's primary ray went through (pixels from the top left);
// `surface`: what it hit (or invalid: the sky).
FogOverPixelResult FogOverPixel(float2 at, PathSurface surface)
{
    FogOverPixelResult result;
    result.light = 0.0;
    result.transmittance = 1.0;
    result.grid = float4(0.0, 0.0, 0.0, 1.0);
    if (g_Const.fog.enabled == 0)
        return result;

    const CameraConstants cam = g_Const.camera;
    const float2 uv = at / g_Const.viewportSize;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 pixelDir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
    float3 dir;
    float distance;
    float depth;   // along the camera's axis, as the grid's slices
    // Seen in a mirror (primary surface replacement): the fog to the mirror along the pixel's ray,
    // then from the mirror to the surface along the reflection (`reflected`, `reflectedLength`).
    // Measured to the surface's real position, the fog came out nearly nothing, the surface
    // being off to the side or behind the camera (2026-10-14: a fully metallic mirror's
    // reflection lost its fog).
    float3 reflectedFrom = 0.0;
    float3 reflected = pixelDir;
    float reflectedLength = 0.0;
    // The way the pixel's ray left its first mirror or glass (u_SkyRay, from the G-buffer pass): w how
    // far along the pixel's ray (negative through glass), xyz the way out (the sky's, scaled by its
    // share; a surface seen through glass alone, unit; else 0).
    const float4 bendRay = u_SkyRay[int2(at)];
    // A surface seen through glass (no mirror): the fog, smoke and particles behind it along the way
    // the ray left the glass, from where it met it, as where the sky shows through it (the author,
    // 2026-11-03: smoke over the floor behind glass thinner, and offset, than over the sky beside it).
    const bool surfaceThroughGlass = PathIsSurfaceValid(surface) && bendRay.w < 0.0 && dot(bendRay.xyz, bendRay.xyz) > 0.5;
    // Out of a flat pane the way it went in (a window, thin or solid): the fog behind it lies along
    // the camera's own view, in the camera's grid as beside the glass, so it's read there, out to the
    // surface, exactly as without glass (2026-11-11). Worked out along the way out instead, it had
    // the sun's light and not the sky's: the trees through a window clear beside hazy ones (the author,
    // 2026-11-11); with the far fog's sky added, hazier than them (the grid's sky light is shadowed,
    // over the upper sky, the far fog's open all round). Smoke and particles behind the glass are
    // still found along the way out. LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY: as before.
    const bool straightThroughGlass = surfaceThroughGlass && dot(normalize(bendRay.xyz), pixelDir) > 0.9999
        && (g_Const.testFlags & LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY) == 0;
    bool throughSea = false;   // (the bend is the simulated sea's surface: what's past it is under water)
    if (surfaceThroughGlass)
    {
        const float travelled = surface.viewDepth / max(dot(pixelDir, cam.forward), 1e-3);
        // (Where the way bends: the first glass, or the water behind a window taking its reflection
        // over (#365, u_GlassMirror): the fog read straight to it, as without the window, then along
        // the way it bent: the shore's water through a window as beside it, no seam where it met the
        // terrain read the straight way; 2026-11-11.)
        const GlassMirrorInfo bentAt = ReadGlassMirror(int2(at));
        const float bend = bentAt.found && bentAt.distance > -bendRay.w && (g_Const.testFlags & LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY) == 0
            ? min(bentAt.distance, travelled) : -bendRay.w;
        throughSea = bentAt.found && bentAt.simulated;
        dir = pixelDir;
        distance = straightThroughGlass ? travelled : bend;
        reflectedFrom = cam.position + pixelDir * bend;
        reflected = normalize(bendRay.xyz);
        reflectedLength = max(travelled - bend, 1e-3);
        depth = max(dot(dir * distance, cam.forward), 0.0);
    }
    else if (PathIsSurfaceValid(surface))
    {
        const float3 toSurface = surface.worldPos - cam.position;
        const float travelled = surface.viewDepth / max(dot(pixelDir, cam.forward), 1e-3);
        const float mirror = FogMirrorDistance(toSurface, pixelDir, travelled);
        if (mirror < travelled * 0.999)
        {
            dir = pixelDir;
            distance = mirror;
            reflectedFrom = cam.position + pixelDir * mirror;
            const float3 onward = surface.worldPos - reflectedFrom;
            reflectedLength = length(onward);
            reflected = reflectedLength > 0.0 ? onward / reflectedLength : pixelDir;
        }
        else
        {
            distance = length(toSurface);
            dir = distance > 0.0 ? toSurface / distance : cam.forward;
        }
        depth = max(dot(dir * distance, cam.forward), 0.0);
    }
    else
    {
        // Nothing hit: as far as the fog could matter.
        dir = pixelDir;
        distance = 1.0e4;
        depth = distance * dot(dir, cam.forward);
    }
    // The sky seen in a mirror or through glass (u_SkyRay, from the G-buffer pass): the fog up to
    // the mirror along the pixel's ray, then the fog along the way the ray left, out to the sky
    // (2026-10-15: a mirror showed the sunset without the fog's glow).
    const float4 skyRay = PathIsSurfaceValid(surface) ? 0.0 : bendRay;
    const bool skyInMirror = skyRay.w != 0.0;   // (negative: through glass)
    // Through glass or water to nothing (an Ocean too deep to see the floor of): for the fog in front,
    // the pixel ends on that surface as one that sees the floor does, so both stop short of the cells
    // it cuts through (below). Else the water past where the floor is too deep to see took the light
    // those cells hold from behind it, a brighter, hazier sea beyond a curved line (2026-10-22,
    // "a line here that feels off"; gone with the fog off).
    const bool endsOnGlass = skyRay.w < 0.0;
    // (Its xyz: the way the light leaves, as long as the share of the pixel it carries: the
    // reflectance of water seen into, what glass lets through. The fog along it counts that much.)
    const float awayShare = saturate(length(skyRay.xyz));
    if (skyInMirror)
    {
        distance = abs(skyRay.w);
        depth = distance * dot(dir, cam.forward);
        reflectedFrom = cam.position + dir * distance;
        reflected = awayShare > 1e-4 ? skyRay.xyz / length(skyRay.xyz) : dir;
        reflectedLength = awayShare > 1e-4 ? 1.0e4 : 0.0;
    }
    // Dimming over the reflected part (when there is one), and the light its fog scatters back
    // towards the mirror (fog in reflections, 2026-10-15: before, the light of the cells in front of
    // the mirror carried on). At each step's middle: the composite isn't denoised, so nothing random.
    float reflectedThrough = straightThroughGlass ? 1.0   // (the grid's, out to the surface)
        : skyInMirror
        ? lerp(1.0, exp(-FogOpticalDepth(g_Const.fog, reflectedFrom, reflected, reflectedLength)), awayShare)
        : exp(-FogOpticalDepth(g_Const.fog, reflectedFrom, reflected, reflectedLength));
    float3 reflectedLight = 0.0;
    // Where along each of its six steps the reflected fog is lit. For DLSS-RR's layer (FOG_OVER_PIXEL_
    // OVER_FRAMES, DlssInputs.hlsl), shifted a little each frame and from pixel to pixel: it smooths the
    // layer over frames, so six points a frame add up to many and the sun's shafts between trees show
    // as shafts in a mirror. At the same six points every frame they were blotches (2026-11-01:
    // "god rays do look a little funky in a pure mirror"; "if you have any cheap tricks ... I'm all
    // ears", 2026-11-13). The same six shadow rays, so no cost. The composite (light in parts) isn't smoothed over
    // frames: each step's middle there, as before. LIGHTING_TEST2_MIRROR_FOG_FIXED: the middle always.
    float alongStep = 0.5;
#ifdef FOG_OVER_PIXEL_OVER_FRAMES
    if ((g_Const.testFlags2 & LIGHTING_TEST2_MIRROR_FOG_FIXED) == 0)
    {
        const float2 stepNoiseAt = floor(at) + 5.588238 * float(g_Const.frameIndex % 64u);
        alongStep = frac(52.9829189 * frac(dot(stepNoiseAt, float2(0.06711056, 0.00583715))));
    }
#endif
    if (g_Const.fogGrid != 0 && skyInMirror && awayShare > 1e-4)   // (none: water's mirror, its fog the reflection layer's)
    {
        const float reach = g_Const.fog.maxDistance;
        // (The sky's light over the whole way out, the first stretch too: FogAlongRay gives that
        // stretch only the sun's, so in a thick fog under a low sun, where little of the sun gets in,
        // the sky in a mirror kept clear down to the horizon beside the hazy sky seen directly (the author,
        // 2026-11-13: "fog in mirrors seems to be missing against the sky").)
        reflectedLight = awayShare * (FogAlongRay(reflectedFrom, reflected, reach, alongStep) + FogDistantSun(reflectedFrom, reflected, reach, reflectedLength)
            + FogDistantSky(reflectedFrom, reflected, 0.0, reflectedLength) + FogSunGlow(reflectedFrom, reflected, reflectedLength));
    }
    else if (g_Const.fogGrid != 0 && reflectedLength > 0.0 && !straightThroughGlass)
        reflectedLight = FogAlongRay(reflectedFrom, reflected, reflectedLength, alongStep)
            // (The sky's light too, in a mirror, and past glass that bends the view (a glass block's
            // corner or top, a ball: a flat pane reads the grid, above). Not past the sea's surface,
            // where the way runs on under water, and the shallow sea seen directly kept its look. Past
            // glass it was left out with the sea until 2026-11-13: in a thick fog under a low sun, which
            // lets little of the sun in, far trees through a glass block stood dark and clear against
            // the hazy ones beside it ("same issue with fog through glass").)
            + (!throughSea && (g_Const.testFlags & LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY) == 0 ? FogSkyAlongRay(reflectedFrom, reflected, 0.0, reflectedLength) : 0.0);
    // Smoke seen in a mirror (2026-11-02: "smoke in mirrors, that one is important"): the smoke
    // along the reflection, from the mirror out to what it shows, in front of the reflected fog (near the
    // mirror, as smoke beside one is): its light, then the fog beyond and what the mirror shows dimmed
    // by it. (Added after the reflected fog at first, it was dimmed by all of it, 10 km out to the sky,
    // and the fog's glow behind it showed through it: gone or washed pale with a Fog.) The first glass
    // or water's mirror: the reflection layer's (ReflectionLayer.hlsl).
    if (g_Const.fogGrid != 0 && ((PathIsSurfaceValid(surface) && reflectedLength > 0.0 && !straightThroughGlass) || (skyInMirror && awayShare > 1e-4))
        && (g_Const.testFlags & LIGHTING_TEST_NO_SMOKE_IN_MIRRORS) == 0)
    {
        const float share = PathIsSurfaceValid(surface) ? 1.0 : awayShare;
        const float2 noiseAt = floor(at) + 5.588238 * float(g_Const.frameIndex % 64u);
        const float jitter = frac(52.9829189 * frac(dot(noiseAt, float2(0.06711056, 0.00583715))) + 0.5);
        const SmokeOverRay mirrored = SmokeAlongRay(reflectedFrom, reflected, reflectedLength > 0.0 ? reflectedLength : 1.0e4, jitter);
        if (mirrored.through < 1.0 || any(mirrored.light > 0.0))
        {
            const float kept = lerp(1.0, mirrored.through, share);
            reflectedLight = share * mirrored.light + kept * reflectedLight;
            reflectedThrough *= kept;
        }
    }
    // Sharp particles seen in the mirror (P6), the same way: in front of the reflected fog. (The
    // G-buffer pass leaves them to this off the first mirror, and out of glass seen through, while the
    // fog's grid is lit; not past water or a surface found behind glass and a mirror: its own there.)
    const bool particlesHere = PathIsSurfaceValid(surface) ? reflectedLength > 0.0 && (bendRay.w >= 0.0 || surfaceThroughGlass)
                                                           : skyInMirror && awayShare > 1e-4;
    if (g_Const.fogGrid != 0 && particlesHere)
    {
        const float share = PathIsSurfaceValid(surface) ? 1.0 : awayShare;
        const ParticlesOnRay particles = ParticlesAlong(reflectedFrom, reflected, reflectedLength > 0.0 ? reflectedLength : 1.0e30);
        const float kept = lerp(1.0, particles.through, share);
        reflectedLight = share * particles.light + kept * reflectedLight;
        reflectedThrough *= kept;
    }

    if (g_Const.fogGrid != 0)
    {
        const float maxDistance = g_Const.fog.maxDistance;
        const float slices = float(max(g_Const.fog.sliceCount, 1u));
        const float boundary = FogDepthToSlice(min(depth, maxDistance), maxDistance, slices);
        float4 grid = FogGridUpTo(uv, boundary, slices);
        result.grid = grid;
        // A surface: stop short of the cells it cuts through (they also hold light from behind it,
        // F4c) and cover the rest of the way at the light of the last cells in front.
        if ((PathIsSurfaceValid(surface) || endsOnGlass) && depth < maxDistance && boundary > FOG_SURFACE_BIAS + 1.0)
        {
            const float b = boundary - FOG_SURFACE_BIAS;
            const float4 front = FogGridUpTo(uv, b, slices);
            const float4 before = FogGridUpTo(uv, b - 1.0, slices);
            const float cosAxis = max(dot(dir, cam.forward), 1e-3);
            const float lastLength = (FogSliceDepth(b, maxDistance, slices) - FogSliceDepth(b - 1.0, maxDistance, slices)) / cosAxis;
            const float3 perMetre = (front.rgb - before.rgb) / max(before.a * lastLength, 1e-6);   // light added per metre there
            const float start = FogSliceDepth(b, maxDistance, slices) / cosAxis;
            const float rest = max(distance - start, 0.0);
            // The rest's dimming: the height fog's, exactly; or, where the last cells in front dim more
            // than it (spray over the surf, R5, which only the grid holds), at their rate.
            const float lastRate = -log(max(front.a, 1e-6) / max(before.a, 1e-6)) / max(lastLength, 1e-6);
            // (A Shader of the Fog's own, which can be thinner too: at their rate.)
            const float restOnly = exp(-(g_Const.fog.shaded != 0u ? lastRate * rest
                : max(FogOpticalDepth(g_Const.fog, cam.position + dir * start, dir, rest), lastRate * rest)));
            // (Up to the surface, or the mirror, at the light of the cells in front; past a mirror,
            // the reflected fog's own light.)
            grid = float4(front.rgb + front.a * (max(perMetre, 0.0) * rest + restOnly * reflectedLight), front.a * restOnly * reflectedThrough);
        }
        else
        {
            // (A mirror past the grid: its reflected fog dimmed by the fog from the grid's end to it.)
            const float gridEnd = maxDistance / max(dot(dir, cam.forward), 1e-3);
            const float toMirror = depth > maxDistance && reflectedLength > 0.0
                ? exp(-(FogOpticalDepth(g_Const.fog, cam.position, dir, distance) - FogOpticalDepth(g_Const.fog, cam.position, dir, gridEnd))) : 1.0;
            grid.rgb += grid.a * toMirror * reflectedLight;
            grid.a *= reflectedThrough;
        }
        // Past the grid: the rest of the way, dimmed exactly, and lit by the sun and the sky without
        // shadows (FogDistantLight): far away, as the reference's fog is everywhere.
        float beyond = 1.0;
        float3 farLight = 0.0;
        // (The plain sky: the sun's sums read between the few points FogFarWeights.hlsl worked them out
        // at, 2026-11-13; LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL: summed here, as before.)
        const bool plainSky = !PathIsSurfaceValid(surface) && !skyInMirror;
        const bool sumsRead = plainSky && (g_Const.testFlags2 & LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL) == 0;
        const float2 farWeights = sumsRead ? FogFarWeightsAt(at) : 0.0;
        if (depth > maxDistance)
        {
            const float gridEnd = maxDistance / max(dot(dir, cam.forward), 1e-3);
            beyond = exp(-(FogOpticalDepth(g_Const.fog, cam.position, dir, distance) - FogOpticalDepth(g_Const.fog, cam.position, dir, gridEnd)));
            farLight = sumsRead ? FogDistantSunFrom(cam.position, dir, farWeights.x) + FogDistantSky(cam.position, dir, gridEnd, distance)
                                : FogDistantLight(cam.position, dir, gridEnd, distance);
        }
        result.light = grid.rgb + farLight + (!plainSky ? 0.0 : sumsRead ? FogSunGlowFrom(cam.position, dir, farWeights.y)
                                                                         : FogSunGlow(cam.position, dir, distance));
        result.transmittance = grid.a * beyond;
        // Smoke (P3) along the pixel's ray, up to what it shows (or the mirror): the fog in front of the
        // smoke's middle dims it; the fog behind is dimmed by it.
        const float smokeEnd = PathIsSurfaceValid(surface) || skyInMirror ? distance : min(distance, 1.0e4);
        // (Interleaved gradient noise, moved each frame: the march's start within its first step.)
        const float2 noiseAt = floor(at) + 5.588238 * float(g_Const.frameIndex % 64u);
        const float jitter = frac(52.9829189 * frac(dot(noiseAt, float2(0.06711056, 0.00583715))));
        const SmokeOverRay smoke = SmokeAlongRay(cam.position, dir, smokeEnd, jitter);
        if (smoke.through < 1.0 || any(smoke.light > 0.0))
        {
            const float3 axisDir = dir;
            const float middleDepth = smoke.middle * max(dot(axisDir, cam.forward), 1e-3);
            const float4 front = FogGridUpTo(uv, FogDepthToSlice(min(middleDepth, maxDistance), maxDistance, slices), slices);
            const float frontThrough = max(front.a, 1e-4);
            // (What's behind the smoke's middle: the rest of the fog.)
            const float3 behindLight = max(result.light - front.rgb, 0.0) / frontThrough;
            const float behindThrough = saturate(result.transmittance / frontThrough);
            result.light = front.rgb + front.a * (smoke.light + smoke.through * behindLight);
            result.transmittance = front.a * smoke.through * behindThrough;
        }
    }
    else
    {
        // No grid (no lights, or its shaders missing): the fog only dims (F1's way).
        result.transmittance = FogTransmittance(g_Const.fog, cam.position, dir, distance) * reflectedThrough;
    }
    return result;
}

#endif // RAY_LIGHTING_FOG_OVER_PIXEL_HLSLI
