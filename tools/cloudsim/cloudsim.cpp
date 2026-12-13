// RayEngine - cloudsim: the volumetric clouds on the CPU, for seeing the Clouds shader's shapes and
// light without a GPU (lights and sky K4b-4; 2026-10-24: each shape fix cost him a build and a
// five-minute start, so Claude looks first). Runs the library's Clouds shader itself (turned into C++
// by extract.py), the baked noise as sky/CloudNoise.hlsl makes it, and the cloud panorama's march
// and light (sky/CloudPanorama.hlsl, sky/Clouds.hlsli: CloudDensityAt, CloudSunDepth,
// CloudVolumeLight, CloudHighAlong), seen through a camera on the ground. The sky behind is a simple
// gradient, not the engine's atmosphere; exposure is set from the picture.
// A copy of the march and light, not the engine: when those change, change this to match (the shader
// itself is read fresh at each build).
//
// Not part of the build. Linux, from the repository root:
//   tools/cloudsim/build.sh                      (makes ./cloudsim)
//   ./cloudsim out.png [preset="Busy Cumulus"] [Name=value ...] [w= h= fov= pitch= yaw= sun= sunyaw=
//                      altitude= thickness= time= camy=]
//   Name=value: any of the shader's properties (CumulusCoverage=0.6); preset= one of its [Preset]s.
//   For the panorama's grain: updates=8 jitters the march as the panorama does and blends 8 of them
//   (blend= the new one's share, 0.5), aa=4 averages 4 x 4 directions a pixel (what a texel should
//   show), fp= scales the footprint (0.58: the panorama's overhead texels); at w=520 h=340 fov=60 a
//   pixel is an overhead texel. nearstep=, nearlong= (0: as before), longstep=, minsteps=, moststeps=
//   set the march's steps; strength=, dimming=, forward=, orders= the light's octaves. PROBECOVER=1
//   with cover=1 prints the cover map's cover against the shader's own.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/core/math/math.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <chrono>
#include <atomic>
#include <vector>

#include "assets/ShaderHeader.h"
#include "sky/CloudVolume.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

// (Everything below in a namespace of its own: its scalar lerp, saturate and smoothstep hide the
// standard library's and donut's for floats; vectors' come from donut as they are.)
namespace sim
{
using donut::math::float2;
using donut::math::float3;
using donut::math::float4;
using donut::math::int2;
using donut::math::int3;
using donut::math::uint3;
using donut::math::dot;
using donut::math::cross;
using donut::math::length;
using donut::math::normalize;
using donut::math::radians;
using ray::shader::CloudSlabSpan;
using ray::shader::CloudOctaves;
using ray::shader::CloudSkyShare;
using ray::shader::CloudDistanceFade;
using ray::shader::CloudLayerDistance;
typedef unsigned int uint;

// ---- HLSL's helpers, for the shader's text ----
static float saturate(float x) { return std::min(std::max(x, 0.f), 1.f); }
static float lerp(float a, float b, float t) { return a + (b - a) * t; }
static float max(float a, float b) { return a > b ? a : b; }
static float min(float a, float b) { return a < b ? a : b; }
static float sqrt(float x) { return std::sqrt(x); }
static float abs(float x) { return std::fabs(x); }
static float cos(float x) { return std::cos(x); }
static float sin(float x) { return std::sin(x); }
static float smoothstep(float a, float b, float x)
{
    const float t = saturate((x - a) / (b - a));
    return t * t * (3.f - 2.f * t);
}

// ---- The shader's inputs and the engine's values ----
struct CloudInput
{
    float2 position;
    float time;
    float footprint;
    bool shadow;
    float height;
    float thickness;
};
struct CloudOutput
{
    float density;
    float3 color;
};

static float g_words[128];   // the clouds' block (word 0 the shader's number, 1 the noise's)
static float SurfaceFloat(int word) { return g_words[word]; }
static bool SurfaceBool(int word) { return g_words[word] != 0.f; }
static float3 SurfaceFloat3(int word) { return float3(g_words[word], g_words[word + 1], g_words[word + 2]); }

// ---- surface/Noise.hlsli (the plane's value noise) ----
static uint NoiseHashU(int2 cell)
{
    uint h = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xd8163841u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
static float NoiseHash21(int2 cell) { return float(NoiseHashU(cell) >> 8) * (1.f / 16777216.f); }
static std::atomic<long long> g_valueNoise{0}, g_volumeReads{0}, g_coverReads{0};
static float ValueNoise(float2 p)
{
    ++g_valueNoise;
    const float2 i(std::floor(p.x), std::floor(p.y));
    const float2 f = p - i;
    const float2 u = f * f * (float2(3.f) - 2.f * f);
    const int2 c(int(i.x), int(i.y));
    const float a = NoiseHash21(c), b = NoiseHash21(c + int2(1, 0)), d = NoiseHash21(c + int2(0, 1)), e = NoiseHash21(c + int2(1, 1));
    return lerp(lerp(a, b, u.x), lerp(d, e, u.x), u.y);
}
static float NoiseOctaveWeight(float frequency, float footprint)
{
    return footprint > 0.f ? saturate(1.f / std::max(frequency * footprint, 1e-6f) * 0.5f - 1.f) : 1.f;
}
static float FractalNoise(float2 p, int octaves, float footprint)
{
    float sum = 0.f, total = 0.f, amplitude = 0.5f, frequency = 1.f;
    for (int o = 0; o < std::min(octaves, 8); ++o)
    {
        const float keep = NoiseOctaveWeight(frequency, footprint);
        if (keep <= 0.f)
            break;
        sum += amplitude * lerp(0.5f, ValueNoise(p * frequency + float2(17.3f, 5.1f) * float(o)), keep);
        total += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.03f;
    }
    return total > 0.f ? sum / total : 0.5f;
}

// ---- sky/CloudNoise.hlsl (the baked noise), made on the CPU once ----
static uint NoiseHash3(uint3 c)
{
    uint h = c.x * 0x8da6b343u ^ c.y * 0xd8163841u ^ c.z * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
static float3 NoiseHash33(uint3 c)
{
    return float3(float(NoiseHash3(c) & 0xFFFFu), float(NoiseHash3(c + uint3(71u, 113u, 197u)) & 0xFFFFu),
               float(NoiseHash3(c + uint3(19u, 241u, 53u)) & 0xFFFFu)) * (1.f / 65535.f);
}
static uint3 Wrap(int3 cell, int period)
{
    return uint3(uint((cell.x % period + period) % period), uint((cell.y % period + period) % period), uint((cell.z % period + period) % period));
}
static float CellsTiled(float3 p, int period)
{
    const int3 i(int(std::floor(p.x)), int(std::floor(p.y)), int(std::floor(p.z)));
    const float3 f = p - float3(float(i.x), float(i.y), float(i.z));
    float nearest = 8.f;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                const int3 o(x, y, z);
                const float3 toPoint = float3(float(x), float(y), float(z)) + NoiseHash33(Wrap(i + o, period)) - f;
                nearest = std::min(nearest, dot(toPoint, toPoint));
            }
    return saturate(1.f - std::sqrt(nearest));
}
static float GradientTiled(float3 p, int period)
{
    const int3 i(int(std::floor(p.x)), int(std::floor(p.y)), int(std::floor(p.z)));
    const float3 f = p - float3(float(i.x), float(i.y), float(i.z));
    const float3 u = f * f * f * (f * (f * 6.f - float3(15.f)) + float3(10.f));
    float corners[8];
    for (int k = 0; k < 8; ++k)
    {
        const int3 o(k & 1, (k >> 1) & 1, (k >> 2) & 1);
        const float3 g = normalize(NoiseHash33(Wrap(i + o, period)) * 2.f - float3(1.f) + float3(1e-4f));
        corners[k] = dot(g, f - float3(float(o.x), float(o.y), float(o.z)));
    }
    const float x00 = lerp(corners[0], corners[1], u.x), x10 = lerp(corners[2], corners[3], u.x);
    const float x01 = lerp(corners[4], corners[5], u.x), x11 = lerp(corners[6], corners[7], u.x);
    return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z) * 1.6f;
}
static float CellsOctaves(float3 uvw, int cells)
{
    return CellsTiled(uvw * float(cells), cells) * 0.625f + CellsTiled(uvw * float(cells * 2), cells * 2) * 0.25f
        + CellsTiled(uvw * float(cells * 4), cells * 4) * 0.125f;
}
struct Volume
{
    int size = 0;
    std::vector<float4> texels;
    float4 At(int x, int y, int z) const
    {
        x = (x % size + size) % size;
        y = (y % size + size) % size;
        z = (z % size + size) % size;
        return texels[(size_t(z) * size + y) * size + x];
    }
    // Trilinear, repeating (as the GPU's sampler).
    float4 Sample(float3 p) const
    {
        ++g_volumeReads;
        const float3 t = p * float(size) - float3(0.5f);
        const int3 i(int(std::floor(t.x)), int(std::floor(t.y)), int(std::floor(t.z)));
        const float3 f = t - float3(float(i.x), float(i.y), float(i.z));
        float4 r(0.f);
        for (int k = 0; k < 8; ++k)
        {
            const int dx = k & 1, dy = (k >> 1) & 1, dz = (k >> 2) & 1;
            const float w = (dx ? f.x : 1.f - f.x) * (dy ? f.y : 1.f - f.y) * (dz ? f.z : 1.f - f.z);
            r += At(i.x + dx, i.y + dy, i.z + dz) * w;
        }
        return r;
    }
};
static Volume g_shape, g_detail;
static void MakeVolume(Volume& v, int size, int kind)
{
    v.size = size;
    v.texels.resize(size_t(size) * size * size);
    auto work = [&](int z0) {
        for (int z = z0; z < size; z += 2)
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const float3 uvw = (float3(float(x), float(y), float(z)) + float3(0.5f)) / float(size);
                    float4 r;
                    if (kind == 0)
                    {
                        float smooth = 0.f, amplitude = 1.f, total = 0.f;
                        for (int o = 0; o < 3; ++o)
                        {
                            const int cells = 4 << o;
                            smooth += GradientTiled(uvw * float(cells), cells) * amplitude;
                            total += amplitude;
                            amplitude *= 0.5f;
                        }
                        smooth = saturate(smooth / total * 0.5f + 0.5f);
                        const float cells4 = CellsOctaves(uvw, 4);
                        const float billows = saturate((smooth - (cells4 - 1.f)) / (2.f - cells4));
                        r = float4(billows, CellsOctaves(uvw, 8), CellsOctaves(uvw, 16), CellsOctaves(uvw, 32));
                    }
                    else
                        r = float4(CellsOctaves(uvw, 2), CellsOctaves(uvw, 4), CellsOctaves(uvw, 8), 1.f);
                    v.texels[(size_t(z) * size + y) * size + x] = r;
                }
    };
    std::thread a(work, 0), b(work, 1);
    a.join();
    b.join();
}
// surface/CloudNoise.hlsli: CloudNoiseRead.
static bool g_texelFade = false;   // (texelfade=1: the detail faded by the texel, as before 2026-10-25)
static float4 CloudNoiseRead(const Volume& v, float4 features, float3 p, float footprint)
{
    if (g_texelFade)
        return lerp(v.Sample(p), float4(0.5f), saturate((footprint * float(v.size) - 1.f) / 3.f));
    const float4 value = v.Sample(p);
    return float4(lerp(value.x, 0.5f, saturate(footprint * features.x - 0.5f)), lerp(value.y, 0.5f, saturate(footprint * features.y - 0.5f)),
        lerp(value.z, 0.5f, saturate(footprint * features.z - 0.5f)), lerp(value.w, 0.5f, saturate(footprint * features.w - 0.5f)));
}
static float4 CloudShapeNoise(float3 p, float footprint) { return CloudNoiseRead(g_shape, float4(8.f, 16.f, 32.f, 64.f), p, footprint); }
static float4 CloudDetailNoise(float3 p, float footprint) { return CloudNoiseRead(g_detail, float4(4.f, 8.f, 16.f, 16.f), p, footprint); }

// ---- surface/CloudNoise.hlsli: the cover map (cover=1: made below, as sky/CloudCover.hlsl makes it) ----
static std::vector<float4> g_cover;
static bool g_coverOn = false;
static float2 g_coverCentre(0.f, 0.f);
static float g_coverTime = 0.f;
static bool CloudCoverReady() { return g_coverOn; }
static float CloudCoverTime() { return g_coverTime; }
static float4 CloudCoverRead(float2 position)
{
    ++g_coverReads;
    if (!g_coverOn)
        return float4(0.f);
    const float2 uv = ray::shader::CloudCoverUv(position, g_coverCentre);
    if (uv.x < 0.f || uv.y < 0.f || uv.x > 1.f || uv.y > 1.f)
        return float4(0.f);
    const float2 t = uv * float(CLOUD_COVER_SIZE) - float2(0.5f);
    const int x0 = std::clamp(int(std::floor(t.x)), 0, CLOUD_COVER_SIZE - 1), y0 = std::clamp(int(std::floor(t.y)), 0, CLOUD_COVER_SIZE - 1);
    const int x1 = std::min(x0 + 1, CLOUD_COVER_SIZE - 1), y1 = std::min(y0 + 1, CLOUD_COVER_SIZE - 1);
    const float fx = std::clamp(t.x - float(x0), 0.f, 1.f), fy = std::clamp(t.y - float(y0), 0.f, 1.f);
    auto at = [&](int x, int y) {
        float4 c = g_cover[size_t(y) * CLOUD_COVER_SIZE + x];
        // (As the GPU's RGBA8 keeps it.)
        return float4(std::round(c.x * 255.f) / 255.f, std::round(c.y * 255.f) / 255.f, std::round(c.z * 255.f) / 255.f, std::round(c.w * 255.f) / 255.f);
    };
    return lerp(lerp(at(x0, y0), at(x1, y0), fx), lerp(at(x0, y1), at(x1, y1), fx), fy);
}

static bool g_flatMode = false;   // (flat=1: the same clouds drawn as a flat layer, as Clouds Simple draws them)
// ---- The Clouds shader itself ----
#include "cloud_props.h"
#include "clouds_cpu.h"
#include "cloud_props_end.h"

// ---- sky/Clouds.hlsli (the volumetric clouds' light), sky/CloudPanorama.hlsl (the march) ----
struct Layer
{
    float altitude = 2000.f, thickness = 2500.f, time = 0.f;
};
static Layer g_layer;
static float g_exposure = 0.15f;   // (exposure=: the clear sky 30 degrees up comes out at this, before the curve)

static float RunClouds(float2 position, float footprint, bool shadow, float height, float thickness)
{
    CloudInput input{ position, g_layer.time, footprint, shadow, height, thickness };
    CloudOutput o{ 0.f, float3(1.f) };
    Clouds(input, o);
    return std::max(o.density, 0.f);
}
static float CloudHeightInSlab(float3 position, float2 centre)
{
    const float2 away = float2(position.x, position.z) - centre;
    return position.y + dot(away, away) * (0.5f / CLOUD_PLANET_RADIUS) - g_layer.altitude;
}
static std::atomic<long long> g_densityCalls{0}, g_densityShaderCalls{0}, g_marchCalls{0}, g_lightCalls{0}, g_rays{0};
static float CloudDensityAt(float3 position, float2 centre, float footprint, bool shadow)
{
    ++g_densityCalls;
    const float height = CloudHeightInSlab(position, centre);
    if (!(height >= 0.f) || !(height <= g_layer.thickness))
        return 0.f;
    const float fade = CloudDistanceFade(length(float2(position.x, position.z) - centre));
    if (!(fade > 0.f))
        return 0.f;
    ++g_densityShaderCalls;
    return std::min(RunClouds(float2(position.x, position.z), footprint, shadow, height, g_layer.thickness), CLOUD_DENSITY_MOST) * fade;
}
static int g_lightEvery = 2;          // (lightevery=: as sky/CloudPanorama.hlsl, every other lit step)
static float g_lightKeepBelow = CLOUD_LIGHT_KEEP;   // (lightkeep=: kept once less sky than this shows through)
static int g_farSamples = CLOUD_SUN_FAR_SAMPLES;
static float g_farCap = CLOUD_SUN_FAR_DEPTH;
static int g_sunSteps = 4;           // (sunsteps=: CloudSunDepth's marched steps)
static float g_sunFirst = 50.f;      // (sunfirst=: its first step, metres)
static float g_sunGrowth = 3.f;      // (sungrowth=: each step this many times the last)
static float CloudSunDepth(float3 position, float2 centre, float3 sunDir)
{
    float depth = 0.f, t = 0.f, stepLength = g_sunFirst;
    for (int i = 0; i < g_sunSteps; ++i)
    {
        const float3 p = position + sunDir * (t + 0.5f * stepLength);
        if (CloudHeightInSlab(p, centre) > g_layer.thickness)
            break;
        depth += CloudDensityAt(p, centre, stepLength, i > 0) * CLOUD_EXTINCTION * stepLength;
        t += stepLength;
        stepLength *= g_sunGrowth;
    }
    const float3 end = position + sunDir * t;
    const float rest = g_layer.thickness - CloudHeightInSlab(end, centre);
    if (rest > 0.f && sunDir.y > 0.f)
    {
        // (As sky/Clouds.hlsli: CLOUD_SUN_FAR_SAMPLES along it, at most CLOUD_SUN_FAR_DEPTH counted; farsamples=1
        // farcap=0: as before, one sample, uncapped.)
        const float len = std::min(rest / std::max(sunDir.y, 0.05f), 20000.f);
        const float part = len / float(g_farSamples);
        float far = 0.f;
        for (int i = 0; i < g_farSamples; ++i)
            far += CloudDensityAt(end + sunDir * ((float(i) + 0.5f) * part), centre, part * 0.5f, true) * CLOUD_EXTINCTION * part;
        depth += g_farCap > 0.f ? std::min(far, g_farCap) : far;
    }
    return depth;
}
// (For trying other numbers: strength=, dimming=, forward=, orders= set CloudVolume.h's octaves.)
static float g_orderStrength = CLOUD_ORDER_STRENGTH, g_orderDimming = CLOUD_ORDER_DIMMING, g_orderForward = CLOUD_ORDER_FORWARD;
static int g_orders = CLOUD_ORDERS;
static float g_depthSat = 0.f;
static float g_crevice = CLOUD_THIN_DARKENING, g_creviceScale = CLOUD_THIN_FULL;   // (depthsat=D: the sun's depth saturating towards D, an experiment)
static float g_groundLight = 1.f;   // (ground=: the ground's light on the bases times this; 0: without it, as before)
static float g_thinStep = CLOUD_THIN_STEP_DEPTH, g_thinMax = CLOUD_THIN_STEP_MOST;   // (thinstep=0: as before 2026-10-26)
static float g_nearStep = CLOUD_NEAR_STEP;
static int g_aa = 1;
static int g_updates = 0;
static float g_longStep = 200.f;   // (longstep=: metres between the long steps, as c_PanoramaStepLength)
static int g_mostSteps = 96;
static float g_nearLong = CLOUD_NEAR_LONG;
static float g_blend = 0.5f;
static float g_footprintScale = 1.f;   // (fp=: the march's footprint times this; the panorama's fixed 0.0018 rad is 0.58 of an overhead texel)   // (nearstep=k: inside cloud, steps k x the distance, at most a quarter step; 1: as before)
static float SimOctaves(float depth, float cosTheta)
{
    const float mie = std::min(ray::shader::CloudPhaseMie(cosTheta), CLOUD_PHASE_MOST_SEEN);
    float orders = 0.f, strength = 1.f, dimming = 1.f, forward = 1.f;
    for (int k = 0; k < g_orders; ++k)
    {
        orders += strength * std::exp(-depth * dimming) * ((1.f - forward) / (4.f * 3.14159265f) + forward * mie);
        strength *= g_orderStrength;
        dimming *= g_orderDimming;
        forward *= g_orderForward;
    }
    return orders;
}
static float3 CloudVolumeLight(float3 position, float2 centre, float3 dir, float3 sunDir, float3 sunIrradiance, float3 skyLight)
{
    const float rest = std::max(g_layer.thickness - CloudHeightInSlab(position, centre), 0.f);
    const float depthUp = rest > 0.f ? CloudDensityAt(position + float3(0.f, 0.5f * rest, 0.f), centre, 0.25f * rest, true) * CLOUD_EXTINCTION * rest : 0.f;
    float3 light = skyLight * CloudSkyShare(depthUp);
    sunIrradiance = sunIrradiance * saturate((sunDir.y + 0.05f) / 0.07f);
    const float below = std::max(CloudHeightInSlab(position, centre), 0.f);
    const float depthDown = below > 0.f && g_groundLight > 0.f
        ? CloudDensityAt(position - float3(0.f, 0.5f * below, 0.f), centre, 0.25f * below, true) * CLOUD_EXTINCTION * below : 0.f;
    light += ray::shader::CloudGroundLight(sunIrradiance, sunDir, skyLight) * (CloudSkyShare(depthDown) * g_groundLight);
    if (sunDir.y > -0.05f)
    {
        float depth = CloudSunDepth(position, centre, sunDir);
        if (g_depthSat > 0.f)
            depth = depth / (1.f + depth / g_depthSat);
        light += sunIrradiance * SimOctaves(depth, dot(dir, sunDir));
    }
    return light;
}
static float CloudPhaseHg(float g, float c)
{
    const float g2 = g * g, d = std::max(1.f + g2 - 2.f * g * c, 1e-4f);
    return (1.f - g2) / (4.f * 3.14159265f * d * std::sqrt(d));
}

// The sky behind (a simple gradient: deep blue overhead, pale at the horizon, a glow round the sun).
static float3 SkyColour(float3 dir, float3 sunDir)
{
    const float up = std::max(dir.y, 0.f);
    float3 sky = lerp(float3(0.62f, 0.72f, 0.86f), float3(0.20f, 0.38f, 0.78f), std::pow(up, 0.5f));
    sky += float3(1.f, 0.9f, 0.75f) * 0.25f * std::pow(std::max(dot(dir, sunDir), 0.f), 32.f);
    if (dir.y < 0.f)
        sky = float3(0.18f, 0.24f, 0.28f);
    return sky * 0.3f;   // (clear blue sky about a twentieth of the sun's light per steradian, as outdoors)
}

} // namespace sim

int main(int argc, char** argv)
{
    using namespace sim;
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: cloudsim out.png [preset=\"Name\"] [Name=value ...] [w= h= fov= pitch= yaw= sun= sunyaw= altitude= thickness= time= camy=]\n");
        return 1;
    }
    // The shader's header: its properties' defaults, and its presets.
    std::ifstream file("shaders/library/Clouds.surface.hlsl");
    std::stringstream text;
    text << file.rdbuf();
    ray::ShaderHeader header;
    std::vector<std::string> errors;
    if (!ray::ParseShaderHeader(text.str(), header, errors))
    {
        for (const std::string& e : errors)
            std::fprintf(stderr, "%s\n", e.c_str());
        return 1;
    }
    // The words each property takes: from the generated bindings (cloud_props.h), by name.
    std::map<std::string, int> wordOf;
    {
        std::ifstream props("shaders/surface/SurfaceShaders.generated.hlsli");
        std::string line, section;
        bool inClouds = false;
        while (std::getline(props, line))
        {
            if (line.find("// ---- Shader") == 0)
                inClouds = line.find("(library/Clouds.surface.hlsl)") != std::string::npos;
            char name[128];
            int word;
            if (inClouds && (std::sscanf(line.c_str(), "#define %127s SurfaceFloat(%d)", name, &word) == 2
                                || std::sscanf(line.c_str(), "#define %127s SurfaceFloat3(%d)", name, &word) == 2
                                || std::sscanf(line.c_str(), "#define %127s SurfaceBool(%d)", name, &word) == 2))
                wordOf[name] = word;
        }
    }
    auto set = [&](const std::string& name, float3 value) {
        const auto it = wordOf.find(name);
        if (it == wordOf.end())
        {
            std::fprintf(stderr, "no property %s\n", name.c_str());
            return;
        }
        const ray::ShaderProperty* p = header.Find(name);
        g_words[it->second] = value.x;
        if (p && p->type == ray::ShaderPropertyType::Color)
        {
            g_words[it->second + 1] = value.y;
            g_words[it->second + 2] = value.z;
        }
    };
    for (const ray::ShaderProperty& p : header.properties)
        set(p.name, p.defaults);
    int w = 480, h = 270;
    bool mapView = false;
    std::string dumpPath;
    bool useCover = false;
    int minSteps = 12;   // (as sky/CloudPanorama.hlsl since 2026-10-24; 40 before)
    float fov = 70.f, pitch = 14.f, yaw = 0.f, sunElevation = 45.f, sunYaw = -40.f, camY = 20.f;
    for (int i = 2; i < argc; ++i)
    {
        std::string arg = argv[i];
        const size_t eq = arg.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = arg.substr(0, eq), value = arg.substr(eq + 1);
        const float v = float(std::atof(value.c_str()));
        if (key == "preset")
        {
            bool found = false;
            for (const ray::ShaderPreset& preset : header.presets)
                if (preset.label == value)
                {
                    found = true;
                    for (const auto& [name, val] : preset.values)
                        set(name, val);
                }
            if (!found)
                std::fprintf(stderr, "no preset %s\n", value.c_str());
        }
        else if (key == "w") w = int(v);
        else if (key == "h") h = int(v);
        else if (key == "fov") fov = v;
        else if (key == "pitch") pitch = v;
        else if (key == "yaw") yaw = v;
        else if (key == "sun") sunElevation = v;
        else if (key == "sunyaw") sunYaw = v;
        else if (key == "altitude") g_layer.altitude = v;
        else if (key == "thickness") g_layer.thickness = v;
        else if (key == "time") g_layer.time = v;
        else if (key == "camy") camY = v;
        else if (key == "map") mapView = v != 0.f;
        else if (key == "cover") useCover = v != 0.f;
        else if (key == "minsteps") minSteps = int(v);
        else if (key == "sunsteps") g_sunSteps = int(v);
        else if (key == "farsamples") g_farSamples = std::max(int(v), 1);
        else if (key == "farcap") g_farCap = v;
        else if (key == "lightevery") g_lightEvery = std::max(int(v), 1);
        else if (key == "lightkeep") g_lightKeepBelow = v;
        else if (key == "sunfirst") g_sunFirst = v;
        else if (key == "sungrowth") g_sunGrowth = v;
        else if (key == "exposure") g_exposure = v;
        else if (key == "strength") g_orderStrength = v;
        else if (key == "dimming") g_orderDimming = v;
        else if (key == "orders") g_orders = int(v);
        else if (key == "forward") g_orderForward = v;
        else if (key == "ground") g_groundLight = v;
        else if (key == "depthsat") g_depthSat = v;
        else if (key == "crevice") g_crevice = v;
        else if (key == "crevicescale") g_creviceScale = v;
        else if (key == "nearstep") g_nearStep = v;
        else if (key == "flat") g_flatMode = v != 0.f;
        else if (key == "thinstep") g_thinStep = v;
        else if (key == "thinmax") g_thinMax = v;
        else if (key == "aa") g_aa = std::max(int(v), 1);
        else if (key == "texelfade") g_texelFade = v != 0.f;
        else if (key == "fp") g_footprintScale = v;
        else if (key == "updates") g_updates = int(v);
        else if (key == "dump") dumpPath = argv[i] + 5;
        else if (key == "blend") g_blend = v;
        else if (key == "longstep") g_longStep = v;
        else if (key == "moststeps") g_mostSteps = int(v);
        else if (key == "nearlong") g_nearLong = v;
        else
            set(key, float3(v, v, v));
    }
    MakeVolume(g_shape, 128, 0);
    MakeVolume(g_detail, 64, 1);
    if (useCover)
    {
        // The cover map, as sky/CloudCover.hlsl makes it: the shader asked with height -4 at each texel.
        const auto start = std::chrono::steady_clock::now();
        g_cover.assign(size_t(CLOUD_COVER_SIZE) * CLOUD_COVER_SIZE, float4(0.f));
        g_coverCentre = float2(0.f, 0.f);
        g_coverTime = g_layer.time;
        auto bake = [&](int row0) {
            for (int y = row0; y < CLOUD_COVER_SIZE; y += 2)
                for (int x = 0; x < CLOUD_COVER_SIZE; ++x)
                {
                    CloudInput input{ ray::shader::CloudCoverPosition(float2(float(x), float(y)), g_coverCentre), g_coverTime,
                        CLOUD_COVER_SPAN / float(CLOUD_COVER_SIZE), false, -4.f, g_layer.thickness };
                    CloudOutput o{ 0.f, float3(0.f) };
                    Clouds(input, o);
                    g_cover[size_t(y) * CLOUD_COVER_SIZE + x] = float4(saturate(o.density), saturate(o.color.x), saturate(o.color.y), saturate(o.color.z));
                }
        };
        std::thread c0(bake, 0), c1(bake, 1);
        c0.join();
        c1.join();
        g_coverOn = true;
        if (std::getenv("PROBECOVER"))
        {
            // (The map's cover against the shader's own, and the density at mid-height both ways.)
            for (int i = 0; i < 400; i += 1)
            {
                const float2 at(float(i % 20) * 173.f - 1700.f, float(i / 20) * 173.f - 1700.f);
                const float viaMap = CloudCoverRead(at).x;
                g_coverOn = false;
                const float direct = RunClouds(at, 0.f, false, -4.f, g_layer.thickness);
                const float dDirect = RunClouds(at, 5.f, false, 500.f, g_layer.thickness);
                g_coverOn = true;
                const float dMap = RunClouds(at, 5.f, false, 500.f, g_layer.thickness);
                if (direct > 0.05f || viaMap > 0.05f)
                    std::printf("cover direct %.3f map %.3f | density at 500 m direct %.3f map %.3f\n", direct, viaMap, dDirect, dMap);
            }
        }
        std::printf("cover map made in %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }

    // map=1: straight down on 20 km of cloud: each column's opacity (white cloud, black sky), and the
    // share of the sky the clouds cover, so Coverage can be checked against what it says.
    if (mapView)
    {
        const int n = w;
        const float span = 20000.f;
        std::vector<unsigned char> pixels(size_t(n) * n);
        std::vector<float> depths(size_t(n) * n);
        auto work = [&](int row0) {
            for (int y = row0; y < n; y += 4)
                for (int x = 0; x < n; ++x)
                {
                    const float3 at((float(x) / n - 0.5f) * span, 0.f, (float(y) / n - 0.5f) * span);
                    float depth = 0.f;
                    const int steps = 64;
                    const float dz = g_layer.thickness / steps;
                    for (int i = 0; i < steps; ++i)
                        depth += CloudDensityAt(float3(at.x, g_layer.altitude + (i + 0.5f) * dz, at.z), float2(at.x, at.z), span / n, false)
                            * CLOUD_EXTINCTION * dz;
                    const float alpha = 1.f - std::exp(-depth);
                    depths[size_t(y) * n + x] = depth;
                    pixels[size_t(y) * n + x] = (unsigned char)(alpha * 255.f + 0.5f);
                }
        };
        std::thread t0(work, 0), t1(work, 1), t2(work, 2), t3(work, 3);
        t0.join(); t1.join(); t2.join(); t3.join();
        if (std::getenv("PROBE"))
        {
            // The densest column: the sun's depth from points up it, as the light estimates it and exactly.
            size_t best = size_t(std::max_element(depths.begin(), depths.end()) - depths.begin());
            const float3 at((float(best % n) / n - 0.5f) * span, 0.f, (float(best / n) / n - 0.5f) * span);
            const float3 sunUp = normalize(float3(0.3f, 1.f, 0.f));
            for (int i = 0; i < 16; ++i)
            {
                const float3 p(at.x, g_layer.altitude + (i + 0.5f) * g_layer.thickness / 16.f, at.z);
                const float d = CloudDensityAt(p, float2(at.x, at.z), 10.f, false);
                float exact = 0.f;
                for (float t = 2.5f; t < 4000.f; t += 5.f)
                    exact += CloudDensityAt(p + sunUp * t, float2(at.x, at.z), 5.f, true) * CLOUD_EXTINCTION * 5.f;
                std::printf("h %5.0f density %.2f sun depth: estimate %6.2f exact %6.2f  octaves %.3f\n", (i + 0.5f) * g_layer.thickness / 16.f, d,
                    CloudSunDepth(p, float2(at.x, at.z), sunUp), exact, CloudOctaves(CloudSunDepth(p, float2(at.x, at.z), sunUp), 0.f));
            }
        }
        int covered = 0;
        for (unsigned char c : pixels)
            covered += c > 127;
        std::printf("columns more than half opaque: %.1f%%\n", 100.f * covered / float(n * n));
        std::sort(depths.begin(), depths.end());
        std::printf("optical depth straight up: median %.2f p75 %.2f p90 %.2f p99 %.2f\n", depths[depths.size() / 2], depths[depths.size() * 3 / 4],
            depths[depths.size() * 9 / 10], depths[depths.size() * 99 / 100]);
        stbi_write_png(argv[1], n, n, 1, pixels.data(), n);
        return 0;
    }
    const float rad = 3.14159265f / 180.f;
    const float3 sunDir = normalize(float3(std::cos(sunElevation * rad) * std::sin(sunYaw * rad), std::sin(sunElevation * rad),
        std::cos(sunElevation * rad) * std::cos(sunYaw * rad)));
    const float3 sunIrradiance = float3(1.f, 0.96f, 0.9f) * 3.f;
    const float3 forward = normalize(float3(std::cos(pitch * rad) * std::sin(yaw * rad), std::sin(pitch * rad), std::cos(pitch * rad) * std::cos(yaw * rad)));
    const float3 right = normalize(cross(float3(0.f, 1.f, 0.f), forward)), up = cross(forward, right);
    const float tanHalf = std::tan(fov * 0.5f * rad), aspect = float(w) / float(h);
    const float3 camera(0.f, camY, 0.f);
    const float2 centre(0.f, 0.f);
    const float pixelAngle = 2.f * tanHalf / float(h);
    std::vector<float3> image(size_t(w) * h);
    std::vector<float> clearOf(size_t(w) * h, -1.f);   // (above the horizon: how much sky shows through)
    std::vector<float3> lightOf(size_t(w) * h), behindOf(size_t(w) * h);   // (dump=: the clouds' layer apart from the sky)

    auto render = [&](int row0) {
        for (int y = row0; y < h; y += 2)
            for (int x = 0; x < w; ++x)
            for (int sub = 0; sub < (g_updates > 0 ? g_updates : g_aa * g_aa); ++sub)
            {
                // (aa=N: N x N directions across the pixel, averaged: what a texel should show.)
                const float ox = g_updates > 0 ? 0.5f : (float(sub % g_aa) + 0.5f) / float(g_aa), oy = g_updates > 0 ? 0.5f : (float(sub / g_aa) + 0.5f) / float(g_aa);
                const float sx = ((float(x) + ox) / float(w) * 2.f - 1.f) * tanHalf * aspect;
                const float sy = (1.f - (float(y) + oy) / float(h) * 2.f) * tanHalf;
                const float3 dir = normalize(forward + right * sx + up * sy);
                const float3 behind = SkyColour(dir, sunDir);
                float3 light(0.f);
                float clear = 1.f;
                const float2 level = length(float2(dir.x, dir.z)) > 1e-4f ? normalize(float2(dir.x, dir.z)) : float2(1.f, 0.f);
                const float3 skyLight = (SkyColour(float3(0.f, 1.f, 0.f), sunDir) + SkyColour(normalize(float3(level.x, 0.02f, level.y)), sunDir)) * 0.5f;
                float enter, leave;
                if (g_flatMode)
                {
                    // (As sky/Clouds.hlsli draws a flat layer: CloudsAlong, CloudLight.)
                    const float dist = ray::shader::CloudLayerDistance(g_layer.altitude, camera, dir);
                    if (dir.y > 0.f && dist > 0.f)
                    {
                        float fade = saturate(1.f - dist / 120000.f);
                        fade *= fade;
                        const float3 at = camera + dir * dist;
                        auto flatAt = [&](float2 pos, float fp, bool shadow) { return RunClouds(pos, fp, shadow, 0.f, 0.f); };
                        const float2 pos(at.x, at.z);
                        const float d = flatAt(pos, dist * pixelAngle / std::max(std::fabs(dir.y), 0.03f), false);
                        const float alpha = (1.f - std::exp(-d * 3.f)) * fade;
                        if (alpha > 0.f)
                        {
                            float3 l = skyLight * (1.f + (0.5f - 1.f) * saturate(d * 0.5f));
                            const float slant = 300.f / std::max(sunDir.y, 0.08f);
                            float through = 0.f;
                            for (int i = 0; i < 4; ++i)
                                through += flatAt(pos + float2(sunDir.x, sunDir.z) * slant * ((float(i) + 0.5f) / 4.f), slant * 0.25f, true);
                            const float depth = 2.f * (0.5f * d + through * 0.25f) * slant / 300.f;
                            const float c = dot(dir, sunDir);
                            float orders = 0.f, strength = 1.f, dimming = 1.f, forward = 0.6f;
                            for (int k = 0; k < 4; ++k)
                            {
                                orders += strength * std::exp(-depth * dimming) * sim::lerp(CloudPhaseHg(forward, c), CloudPhaseHg(-0.2f, c), 0.25f);
                                strength *= 0.5f; dimming *= 0.35f; forward *= 0.5f;
                            }
                            l += sunIrradiance * 4.f * orders;
                            light = l * alpha;
                            clear = 1.f - alpha;
                        }
                    }
                }
                else if (dir.y > 0.f && CloudSlabSpan(camera, dir, g_layer.altitude, g_layer.altitude + g_layer.thickness, enter, leave))
                {
                    // The panorama's march: long steps through clear sky, finer inside cloud (finer still near by).
                    ++g_rays;
                    const int steps = std::clamp(int(std::ceil((leave - enter) / g_longStep)), minSteps, g_mostSteps);
                    const float dt = (leave - enter) / float(steps);
                    // (updates=N: as the panorama, the march's start jittered each time and N of them blended,
                    // each new one half and half with what was there.)
                    float jitter = 0.5f;
                    if (g_updates > 0)
                    {
                        uint32_t hsh = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(sub + 1) * 83492791u;
                        hsh ^= hsh >> 13; hsh *= 0x5bd1e995u; hsh ^= hsh >> 15;
                        jitter = float(hsh & 0xFFFFFFu) / 16777216.f;
                    }
                    // (nearlong=k: the long steps at most k times the distance, near by; 0: as before.)
                    auto longAt = [&](float at) { return g_nearLong > 0.f ? std::min(dt, std::max(g_nearLong * at, 40.f)) : dt; };
                    float t = enter + jitter * longAt(enter);
                    float fineLeft = 0.f;   // (metres of clear sky left to cross in fine steps)
                    int litSteps = 0;
                    float3 lastLight(0.f);
                    for (int i = 0; i < 512 && t < leave; ++i)
                    {
                        const bool fine = fineLeft > 0.f;
                        const float fineStep = std::min(0.25f * dt, std::max(g_nearStep * t, 4.f));
                        const float coarse = longAt(t);
                        const float stepLength = fine ? fineStep : coarse;
                        const float3 p = camera + dir * t;
                        ++g_marchCalls;
                        const float density = CloudDensityAt(p, centre, t * pixelAngle * g_footprintScale, false);
                        if (!(density > 0.f))
                        {
                            if (fine)
                                fineLeft -= stepLength;
                            t += stepLength;
                            continue;
                        }
                        if (!fine)
                        {
                            fineLeft = std::min(3.f * dt, 24.f * std::max(g_nearStep * t, 4.f));
                            t = std::max(t - coarse, enter);
                            continue;
                        }
                        fineLeft = std::min(3.f * dt, 24.f * std::max(g_nearStep * t, 4.f));
                        // (As sky/CloudPanorama.hlsl: in thin cloud the step lengthened until it dims the light by
                        // about thinstep, at most thinmax times as long.)
                        const float taken = g_thinStep > 0.f
                            ? stepLength * std::clamp(g_thinStep / std::max(density * CLOUD_EXTINCTION * stepLength, 1e-6f), 1.f, g_thinMax) : stepLength;
                        t += taken;
                        const float through = std::exp(-density * CLOUD_EXTINCTION * taken);
                        // (lightevery=N: the light worked out afresh every Nth lit step, kept between;
                        // lightkeep=c: and kept once less than c of the sky shows through.)
                        if (litSteps % g_lightEvery == 0 && clear >= g_lightKeepBelow)
                        {
                            ++g_lightCalls;
                            lastLight = CloudVolumeLight(p, centre, dir, sunDir, sunIrradiance, skyLight);
                        }
                        ++litSteps;
                        // (As sky/CloudPanorama.hlsl: the light where the cloud is thin cut towards its
                        // density, CLOUD_THIN_DARKENING; crevice=0: without it.)
                        const float thin = 1.f - g_crevice * (1.f - std::min(density * g_creviceScale, 1.f));
                        light += lastLight * (clear * CLOUD_ALBEDO * thin * (1.f - through));
                        clear *= through;
                        if (clear < 0.003f)
                        {
                            clear = 0.f;
                            break;
                        }
                    }
                }
                // The high flat layer (Cirrus), behind: Clouds.hlsli's CloudHighAlong.
                if (dir.y > 0.f && clear > 0.f)
                {
                    const float altitude = RunClouds(float2(0.f), 0.f, false, -3.f, g_layer.thickness);
                    if (altitude > 0.f)
                    {
                        const float high = std::max(altitude, g_layer.altitude + g_layer.thickness + 500.f);
                        const float t = CloudLayerDistance(high, camera, dir);
                        const float fade = t > 0.f ? CloudDistanceFade(t * 0.5f) : 0.f;
                        if (fade > 0.f)
                        {
                            const float3 at = camera + dir * t;
                            const float d = RunClouds(float2(at.x, at.z), t * pixelAngle / std::max(std::fabs(dir.y), 0.03f), false, -2.f, g_layer.thickness);
                            const float alpha = (1.f - std::exp(-d * 3.f)) * fade;
                            float3 l = skyLight * 0.8f
                                + sunIrradiance * sim::lerp(CloudPhaseHg(0.75f, dot(dir, sunDir)), 1.f / (4.f * 3.14159265f), 0.5f) * 2.f;
                            light += l * (alpha * clear);
                            clear *= 1.f - alpha;
                        }
                    }
                }
                if (sub == 0)
                {
                    lightOf[size_t(y) * w + x] = light;
                    behindOf[size_t(y) * w + x] = behind;
                }
                const float share = g_updates > 0 ? (sub == 0 ? 1.f : g_blend) : 1.f / float(g_aa * g_aa);
                if (g_updates > 0 && sub > 0)
                {
                    image[size_t(y) * w + x] = image[size_t(y) * w + x] * (1.f - share);
                    clearOf[size_t(y) * w + x] = clearOf[size_t(y) * w + x] * (1.f - share);
                }
                image[size_t(y) * w + x] = (sub == 0 ? float3(0.f) : image[size_t(y) * w + x]) + (behind * clear + light) * share;
                if (dir.y > 0.f)
                    clearOf[size_t(y) * w + x] = (sub == 0 ? 0.f : clearOf[size_t(y) * w + x]) + clear * share;
            }
    };
    g_valueNoise = 0;
    g_volumeReads = 0;
    g_coverReads = 0;
    const auto renderStart = std::chrono::steady_clock::now();
    std::thread a(render, 0), b(render, 1);
    a.join();
    b.join();
    if (std::getenv("STATS"))
        std::printf("render: %.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - renderStart).count());
    std::vector<float> lum;
    for (const float3& c : image)
        lum.push_back(0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z);
    // (Fixed by the clear sky 30 degrees up, away from the sun: a picture full of cloud isn't brightened
    // to grey, so how bright the clouds are against the sky shows as it is.)
    const float3 away = normalize(float3(-sunDir.x, 0.f, -sunDir.z) + float3(1e-4f, 0.f, 0.f));
    const float3 skyRef = SkyColour(normalize(away * 0.866f + float3(0.f, 0.5f, 0.f)), sunDir);
    const float exposure = float(g_exposure) / std::max(0.2126f * skyRef.x + 0.7152f * skyRef.y + 0.0722f * skyRef.z, 1e-4f);
    if (std::getenv("STATS"))
    {
        std::vector<float> all;
        for (const float3& c : image)
            all.push_back(0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z);
        std::sort(all.begin(), all.end());
        int sky = 0, covered = 0;
        for (float c : clearOf)
            if (c >= 0.f)
            {
                ++sky;
                covered += c < 0.5f;
            }
        std::printf("cloud cover (above the horizon, less than half the sky through): %.1f%%\n", 100.f * covered / std::max(sky, 1));
        std::printf("per ray: %.1f value noises, %.1f 3D texture reads, %.1f cover map reads\n", double(g_valueNoise) / std::max<long long>(g_rays, 1), double(g_volumeReads) / std::max<long long>(g_rays, 1), double(g_coverReads) / std::max<long long>(g_rays, 1));
        std::printf("work per ray through the slab: %.1f march look-ups, %.1f lit steps; density calls %.1f (%.1f ran the shader)\n", double(g_marchCalls) / std::max<long long>(g_rays, 1), double(g_lightCalls) / std::max<long long>(g_rays, 1), double(g_densityCalls) / std::max<long long>(g_rays, 1), double(g_densityShaderCalls) / std::max<long long>(g_rays, 1));
        std::printf("luminance: median %.4f p90 %.4f p99 %.4f max %.4f (exposure %.2f)\n", all[all.size() / 2], all[all.size() * 9 / 10],
            all[all.size() * 99 / 100], all.back(), exposure);
    }
    // (dump=file: w, h, exposure, then a texel's light RGB, how much sky shows (1 below the horizon) and
    // the sky behind RGB, 7 floats: for trying out how the panorama is redrawn, tools/cloudsim/redraw.py.)
    if (!dumpPath.empty())
    {
        std::ofstream out(dumpPath, std::ios::binary);
        const int32_t size[2] = { w, h };
        out.write(reinterpret_cast<const char*>(size), sizeof(size));
        out.write(reinterpret_cast<const char*>(&exposure), sizeof(exposure));
        for (size_t i = 0; i < image.size(); ++i)
        {
            const float texel[7] = { lightOf[i].x, lightOf[i].y, lightOf[i].z, clearOf[i] < 0.f ? 1.f : clearOf[i], behindOf[i].x, behindOf[i].y, behindOf[i].z };
            out.write(reinterpret_cast<const char*>(texel), sizeof(texel));
        }
    }
    std::vector<unsigned char> pixels(size_t(w) * h * 3);
    for (size_t i = 0; i < image.size(); ++i)
        for (int c = 0; c < 3; ++c)
        {
            // (A filmic curve, as the engine's post: highlights roll off instead of clipping.)
            float v = (&image[i].x)[c] * exposure;
            v = (v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f);
            v = std::pow(saturate(v), 1.f / 2.2f);
            pixels[i * 3 + c] = (unsigned char)(v * 255.f + 0.5f);
        }
    stbi_write_png(argv[1], w, h, 3, pixels.data(), w * 3);
    std::printf("wrote %s (%dx%d)\n", argv[1], w, h);
    return 0;
}
