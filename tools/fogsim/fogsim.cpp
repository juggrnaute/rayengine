// RayEngine - fogsim: a CPU copy of the froxel fog (shaders/fog/*.hlsl, step F2), for seeing the
// fog on a machine without a GPU. Same shared math (shaders/FogParameters.h), same random numbers,
// same passes (light, soften and blend, integrate) and the composite's "fog light only" view; the
// scene is the fog test room (--create-fog-sample) as boxes, the panel's 12 triangles its lights.
// It found the fog's fireflies (2026-10-13): first-slice sample points landing on the camera; and
// measured the ghosting (METRIC=1, REF=, SAVEREF=: change between frames, error against a
// converged reference), which led to keeping the light camera-independent and to the Catmull-Rom
// history reads. dir=0 cubic=0 run the earlier way, for comparison.
// A copy, not the engine: when the fog shaders change, change this to match.
//
// Not part of the build. Linux, from the repository root:
//   g++ -O2 -std=c++20 -pthread -Ishaders -Iexternal/donut/include -Iexternal/donut/thirdparty/stb \
//       tools/fogsim/fogsim.cpp -o fogsim
//   ./fogsim <frames> <out.png> [samples= candidates= alpha= debug=1 north=1 maxd= att= aniso=
//                                camx= camy= camz= tx= ty= tz= movex= w= h= dir= cubic= cell= slices=
//                                trans= power= torches= lightx= lightmove= blur= bias= edge= guide=]
//   (cell= slices= samples= are Height Fog's Cell Size, Slice Count and Rays per Cell)
//   SAVEREF=ref.bin ./fogsim 200 ref.png ... samples=16 alpha=0.01   a converged reference
//   REF=ref.bin METRIC=1 ./fogsim 80 out.png ...                      measured against it
//   TRUTH=1024 SAVEREF=truth.bin ./fogsim 0 truth.png ...   the reference path tracer's fog (F3)
//   PLANE=<height> ./fogsim 0 <out.png> [north=1]   top-down map of the light reaching the fog
//   DUMP=1 ./fogsim 1 /dev/null debug=1              the brightest cells of one frame
// Copyright (c) 2026 RayEngine contributors.
#include "FogParameters.h"
#include "LightPick.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <functional>
using namespace ray::shader;

// Height Fog's Quality, as the engine's FogConstants carry it (Medium's by default; cell= slices=).
int g_cellSize = 8;
int g_slices = 64;

struct Box { float3 lo, hi; bool on = true; const char* name; };
std::vector<Box> g_boxes;
struct Tri { float3 base, e1, e2, radiance; };
std::vector<Tri> g_lights;

void Place(const char* name, float3 p, float3 s, bool on = true)
{
    g_boxes.push_back({ float3(p.x - s.x * 0.5f, p.y, p.z - s.z * 0.5f), float3(p.x + s.x * 0.5f, p.y + s.y, p.z + s.z * 0.5f), on, name });
}

// Any hit within [0, tmax]; a ray starting inside a box hits its far side (no culling, as the TLAS).
bool Blocked(float3 o, float3 d, float tmax)
{
    for (const Box& b : g_boxes)
    {
        if (!b.on) continue;
        float t0 = -1e30f, t1 = 1e30f;
        bool miss = false;
        for (int a = 0; a < 3; ++a)
        {
            const float oa = (&o.x)[a], da = (&d.x)[a], lo = (&b.lo.x)[a], hi = (&b.hi.x)[a];
            if (std::abs(da) < 1e-12f) { if (oa < lo || oa > hi) { miss = true; break; } continue; }
            float ta = (lo - oa) / da, tb = (hi - oa) / da;
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta); t1 = std::min(t1, tb);
        }
        if (miss || t0 > t1) continue;
        const float t = t0 >= 0.f ? t0 : t1;
        if (t >= 0.f && t <= tmax) return true;
    }
    return false;
}
float FirstHit(float3 o, float3 d)
{
    float best = 1e30f;
    for (const Box& b : g_boxes)
    {
        if (!b.on) continue;
        float t0 = -1e30f, t1 = 1e30f; bool miss = false;
        for (int a = 0; a < 3; ++a)
        {
            const float oa = (&o.x)[a], da = (&d.x)[a], lo = (&b.lo.x)[a], hi = (&b.hi.x)[a];
            if (std::abs(da) < 1e-12f) { if (oa < lo || oa > hi) { miss = true; break; } continue; }
            float ta = (lo - oa) / da, tb = (hi - oa) / da;
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta); t1 = std::min(t1, tb);
        }
        if (miss || t0 > t1 || t0 < 0.f) continue;
        best = std::min(best, t0);
    }
    return best;
}

struct Cam { float3 position; float tanHalfFovY; float3 right; float aspect; float3 up; float3 forward; };
Cam MakeCam(float3 pos, float3 target, float aspect)
{
    Cam c; c.forward = normalize(target - pos); c.right = normalize(cross(c.forward, float3(0, 1, 0))); c.up = cross(c.right, c.forward);
    c.position = pos; c.tanHalfFovY = std::tan(radians(50.f) * 0.5f); c.aspect = aspect; return c;
}

uint32_t FogHash(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
float FogRandom(uint32_t& s) { s = FogHash(s); return float(s >> 8) * (1.f / 16777216.f); }
float Lum(float3 c) { return dot(c, float3(0.2126f, 0.7152f, 0.0722f)); }

// Lights picked by power (LightPick.h, step F4b) or, with power=0, uniformly (as before).
bool g_power = true;
extern bool g_skip;
bool g_blur = true;
float g_surfaceBias = float(FOG_SURFACE_BIAS);
bool g_sceneMoving = false;   // set when the panel moves (lightmove=), as the engine's sceneMoving
bool g_adapt = true;      // adapt=0: no FogHistoryAlpha (F4d), the fixed blend as before
float g_zscale = 1.f;     // zscale=: FogHistoryAlpha's thresholds raised by this factor
float g_clamp = 0.f;      // clamp=<k>: history clamped to the neighbourhood mean +- k sigma (tried for F4d, not used)
bool g_clampMean = false;   // clampmean=1: clamp to the mean's spread rather than the cells'
float g_edge = 0.f;   // edge=<scale>: the edge-aware softening that was tried and not used (F4c; 1: FOG_EDGE_STRENGTH)
bool g_guideHistory = true;   // guide=1: edges judged from last frame's result at the same cells (less noisy)   // edge=<k>: the softening holds back across big differences in light (F4c)   // bias=<slices>: the composite stops this many slices short of surfaces (F4c)   // blur=0: no 3 x 3 x 3 softening (to see what it costs and gives)
float g_uniformShare = getenv("SHARE") ? std::stof(getenv("SHARE")) : float(LIGHT_PICK_UNIFORM_SHARE);   // PickLightMixed's
uint32_t g_truthSeed = getenv("TRUTHSEED") ? uint32_t(std::stoul(getenv("TRUTHSEED"))) * 7919u : 0u;
std::vector<float> g_cdf;
LightPick PickLight(uint32_t& rng)
{
    const uint32_t n = uint32_t(g_lights.size());
    const float u = FogRandom(rng);
    if (g_power)
        return PickLightMixed(g_cdf.data(), n, u, g_uniformShare);
    LightPick pick;
    pick.index = std::min(uint32_t(u * float(n)), n - 1);
    pick.probability = 1.f / float(n);
    return pick;
}

bool g_cubic = true;
bool g_lightTransmittance = true;   // trans=0: light reaches cells undimmed by the fog (before F3)     // cubic=0: plain trilinear history reads
struct Grid
{
    int X, Y, Z;
    std::vector<float4> v;
    void Init(int x, int y, int z) { X = x; Y = y; Z = z; v.assign(size_t(x) * y * z, float4(0.f)); }
    float4& at(int x, int y, int z) { return v[(size_t(z) * Y + y) * X + x]; }
    float4 atc(int x, int y, int z) { x = std::clamp(x, 0, X - 1); y = std::clamp(y, 0, Y - 1); z = std::clamp(z, 0, Z - 1); return at(x, y, z); }
    float4 SampleCubic(float3 uvw)   // Catmull-Rom on each axis (64 taps), clamp; no negative lobes left over
    {
        const float fx = uvw.x * X - 0.5f, fy = uvw.y * Y - 0.5f, fz = uvw.z * Z - 0.5f;
        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy)), z0 = int(std::floor(fz));
        auto w4 = [](float t, float* w) {
            const float t2 = t * t, t3 = t2 * t;
            w[0] = -0.5f * t3 + t2 - 0.5f * t; w[1] = 1.5f * t3 - 2.5f * t2 + 1.f; w[2] = -1.5f * t3 + 2.f * t2 + 0.5f * t; w[3] = 0.5f * t3 - 0.5f * t2;
        };
        float wx[4], wy[4], wz[4];
        w4(fx - x0, wx); w4(fy - y0, wy); w4(fz - z0, wz);
        float4 r(0.f), lo(1e30f), hi(-1e30f);
        for (int k = 0; k < 4; ++k) for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i)
        {
            const float4 v = atc(x0 - 1 + i, y0 - 1 + j, z0 - 1 + k);
            r += v * (wx[i] * wy[j] * wz[k]);
            if (i >= 1 && i <= 2 && j >= 1 && j <= 2 && k >= 1 && k <= 2) { lo = min(lo, v); hi = max(hi, v); }
        }
        r = clamp(r, lo, hi);   // within the 8 nearest: no overshoot
        if (lo.w < 0.f) r.w = -1.f;   // one of them skipped (F4e): no history here
        return r;
    }
    float4 SampleHistory(float3 uvw) { return g_cubic ? SampleCubic(uvw) : Sample(uvw); }
    float4 Sample(float3 uvw)   // trilinear, clamp
    {
        const float fx = uvw.x * X - 0.5f, fy = uvw.y * Y - 0.5f, fz = uvw.z * Z - 0.5f;
        const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy)), z0 = int(std::floor(fz));
        const float tx = fx - x0, ty = fy - y0, tz = fz - z0;
        float4 r(0.f);
        for (int k = 0; k < 8; ++k)
        {
            const int dx = k & 1, dy = (k >> 1) & 1, dz = k >> 2;
            const float w = (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty) * (dz ? tz : 1 - tz);
            r += atc(x0 + dx, y0 + dy, z0 + dz) * w;
        }
        return r;
    }
};

struct Settings
{
    int samples = 4, candidates = 4;
    float alpha = 0.06f;
    bool history = true;
    int debug = 0;   // 1 this frame only
};

FogConstants g_fog;
float g_anisoArg = 0.6f;
Cam g_cam, g_prev;
int GX, GY;
uint32_t g_frame = 0;
Settings S;

float3 CameraDirection(const Cam& c, float2 uv)
{
    const float2 ndc(uv.x * 2.f - 1.f, 1.f - uv.y * 2.f);
    return normalize(c.forward + ndc.x * c.tanHalfFovY * c.aspect * c.right + ndc.y * c.tanHalfFovY * c.up);
}
float3 GridToWorld(float3 cell)
{
    const float3 dir = CameraDirection(g_cam, float2(cell.x / GX, cell.y / GY));
    const float depth = FogSliceDepth(cell.z, g_fog.maxDistance, float(g_slices));
    return g_cam.position + dir * (depth / std::max(dot(dir, g_cam.forward), 1e-3f));
}
float3 WorldToPrevGrid(float3 p)
{
    const Cam& c = g_prev;
    const float3 d = p - c.position;
    const float depth = dot(d, c.forward);
    if (depth <= 1e-3f) return float3(-1.f);
    const float x = dot(d, c.right) / (depth * c.tanHalfFovY * c.aspect), y = dot(d, c.up) / (depth * c.tanHalfFovY);
    return float3(x * 0.5f + 0.5f, 0.5f - y * 0.5f, FogDepthToSlice(depth, g_fog.maxDistance, float(g_slices)) / float(g_slices));
}

float3 SampleLight(float3 position, float3 toCameraIn, uint32_t& rng, float& through)
{
    const float3 toCamera = toCameraIn;   // back along the camera's ray (FogLight.hlsl: never a difference of positions)
    const uint32_t N = uint32_t(g_lights.size());
    float weightSum = 0.f, chosenTarget = 0.f;
    float3 chosenPoint(0.f), chosenRadiance(0.f);
    for (int i = 0; i < S.candidates; ++i)
    {
        const LightPick pick = PickLight(rng);
        const Tri& light = g_lights[pick.index];
        float2 b(FogRandom(rng), FogRandom(rng));
        if (b.x + b.y > 1.f) b = float2(1.f) - b;
        const float3 p = light.base + b.x * light.e1 + b.y * light.e2;
        const float3 n = cross(light.e1, light.e2);
        const float doubleArea = length(n);
        const float3 toLight = p - position;
        const float distance2 = std::max(dot(toLight, toLight), 1e-4f);
        const float3 wi = toLight / std::sqrt(distance2);
        const float cosLight = doubleArea > 0.f ? std::abs(dot(n, wi)) / doubleArea : 0.f;
        const float phase = FogPhase(-dot(wi, toCamera), g_fog.anisotropy);
        const float target = Lum(light.radiance) * phase * cosLight / distance2;
        const float weight = target * 0.5f * doubleArea / pick.probability;
        if (!(weight > 0.f)) continue;
        weightSum += weight;
        if (FogRandom(rng) * weightSum < weight) { chosenPoint = p; chosenRadiance = light.radiance; chosenTarget = target; }
    }
    if (!(chosenTarget > 0.f)) return float3(0.f);
    const float3 toLight = chosenPoint - position;
    const float distance = length(toLight);
    if (Blocked(position, toLight / distance, distance * 0.999f)) return float3(0.f);
    through += 1.f;
    return chosenRadiance / Lum(chosenRadiance) * (weightSum / float(S.candidates));
}

void ParallelZ(int Z, const std::function<void(int)>& f)
{
    const int T = std::max(2u, std::thread::hardware_concurrency());
    std::vector<std::thread> ts;
    for (int t = 0; t < T; ++t) ts.emplace_back([&, t]() { for (int z = t; z < Z; z += T) f(z); });
    for (auto& t : ts) t.join();
}

Grid g_raw, g_soft, g_scatter[2], g_integrated;
int g_cur = 0;
bool g_historyValid = false;

void LightPass()
{
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            const uint32_t cellIndex = x + GX * (y + GY * z);
            uint32_t rng = FogHash(cellIndex) ^ FogHash(g_frame * 0x9e3779b9u + 1u);
            uint32_t cellRng = FogHash(cellIndex ^ 0x68bc21ebu);
            const float3 cellOffset(FogRandom(cellRng), FogRandom(cellRng), FogRandom(cellRng));
            const float3 centre = GridToWorld(float3(x + 0.5f, y + 0.5f, z + 0.5f));
            const float sigmaT = FogDensityAt(g_fog, centre.y);
            float3 scattered(0.f); float through = 0.f;
            if (sigmaT > 0.f)
            {
                float3 incoming(0.f);
                for (int s = 0; s < S.samples; ++s)
                {
                    const float3 at = float3(float(x), float(y), float(z)) + FogJitter(g_frame * S.samples + s, cellOffset);
                    incoming += SampleLight(GridToWorld(at), -CameraDirection(g_cam, float2(at.x / GX, at.y / GY)), rng, through);
                }
                scattered = incoming / float(S.samples) * sigmaT * g_fog.albedo;
            }
            g_raw.at(x, y, z) = float4(min(scattered, float3(30000.f)), through);
        }
    });
}

void SoftenPass()
{
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            if (S.debug) { g_soft.at(x, y, z) = g_raw.at(x, y, z); continue; }   // this frame only
            float3 taps[27]; float lum[27]; bool in[27]; float total = 0.f, hits = 0.f, count = 0.f;
            for (int i = 0; i < 27; ++i)
            {
                const int ox = i % 3 - 1, oy = (i / 3) % 3 - 1, oz = i / 9 - 1;
                const int ax = x + ox, ay = y + oy, az = z + oz;
                in[i] = ax >= 0 && ay >= 0 && az >= 0 && ax < GX && ay < GY && az < g_slices;
                const float4 r = in[i] ? g_raw.at(ax, ay, az) : float4(0.f);
                taps[i] = r.xyz(); hits += r.w; lum[i] = Lum(taps[i]); total += lum[i]; count += in[i] ? 1.f : 0.f;
            }
            float3 sc(0.f); float ws = 0.f;
            for (int j = 0; j < 27; ++j)
            {
                if (!in[j]) continue;
                const int ox = j % 3 - 1, oy = (j / 3) % 3 - 1, oz = j / 9 - 1;
                                const float w = FogBlurWeight(ox, oy, oz);
                sc += w * taps[j]; ws += w;
            }
            g_soft.at(x, y, z) = float4(sc / ws, hits);
        }
    });
}

void AccumulatePass()
{
    Grid& out = g_scatter[g_cur];
    Grid& hist = g_scatter[1 - g_cur];
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            const float3 centre = GridToWorld(float3(x + 0.5f, y + 0.5f, z + 0.5f));
            const float sigmaT = FogDensityAt(g_fog, centre.y);
            const float4 soft = g_soft.at(x, y, z);
            float3 sc = soft.xyz();
            float3 light = sc;
            if (!S.debug && S.history && g_historyValid)
            {
                const float3 prev = WorldToPrevGrid(centre);
                if (all(prev >= float3(0.f)) && all(prev <= float3(1.f)))
                    light = lerp(hist.SampleHistory(prev).xyz(), sc, S.alpha);
            }
            out.at(x, y, z) = float4(light, sigmaT);
        }
    });
}

void IntegratePass()
{
    Grid& in = g_scatter[g_cur];
    for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
    {
        const float3 dir = CameraDirection(g_cam, float2((x + 0.5f) / GX, (y + 0.5f) / GY));
        const float lpd = 1.f / std::max(dot(dir, g_cam.forward), 1e-3f);
        float3 g(0.f); float T = 1.f;
        for (int z = 0; z < g_slices; ++z)
        {
            const float th = (FogSliceDepth(z + 1.f, g_fog.maxDistance, float(g_slices)) - FogSliceDepth(float(z), g_fog.maxDistance, float(g_slices))) * lpd;
            const float4 c = in.at(x, y, z);
            const float through = std::exp(-c.w * th);
            g += T * (c.w > 1e-6f ? c.xyz() * (1.f - through) / c.w : c.xyz() * th);
            T *= through;
            g_integrated.at(x, y, z) = float4(g, T);
        }
    }
}

std::vector<float> g_display;

// ---- The engine's way since "fog quality" (2026-10-13): per cell, the light arriving (S0, rgb) and
// its luminance-weighted direction (S1), the phase function applied with this frame's view
// (FogInScattered), the history read with Catmull-Rom.
bool g_dirMode = true;   // dir=0: the old way (light stored as scattered towards the camera)
Grid g_raw1, g_soft1, g_hist1[2];

// One sample: a light point chosen by its unshadowed light (no phase: the view isn't known yet).
float3 SampleLightDir(float3 position, uint32_t& rng, float3& dirOut, float& through)
{
    const uint32_t N = uint32_t(g_lights.size());
    float weightSum = 0.f, chosenTarget = 0.f;
    float3 chosenPoint(0.f), chosenRadiance(0.f);
    for (int i = 0; i < S.candidates; ++i)
    {
        const LightPick pick = PickLight(rng);
        const Tri& light = g_lights[pick.index];
        float2 b(FogRandom(rng), FogRandom(rng));
        if (b.x + b.y > 1.f) b = float2(1.f) - b;
        const float3 p = light.base + b.x * light.e1 + b.y * light.e2;
        const float3 n = cross(light.e1, light.e2);
        const float doubleArea = length(n);
        const float3 toLight = p - position;
        const float distance2 = std::max(dot(toLight, toLight), 1e-4f);
        const float3 wi = toLight / std::sqrt(distance2);
        const float cosLight = doubleArea > 0.f ? std::abs(dot(n, wi)) / doubleArea : 0.f;
        const float target = Lum(light.radiance) * cosLight / distance2;
        const float weight = target * 0.5f * doubleArea / pick.probability;
        if (!(weight > 0.f)) continue;
        weightSum += weight;
        if (FogRandom(rng) * weightSum < weight) { chosenPoint = p; chosenRadiance = light.radiance; chosenTarget = target; }
    }
    dirOut = float3(0.f);
    if (!(chosenTarget > 0.f)) return float3(0.f);
    const float3 toLight = chosenPoint - position;
    const float distance = length(toLight);
    if (Blocked(position, toLight / distance, distance * 0.999f)) return float3(0.f);
    through += 1.f;
    dirOut = toLight / distance;
    // The fog between the light and the cell dims it (found with TRUTH=, 2026-10-13: without it the
    // grid was about half again too bright). trans=0: the earlier way, for comparison.
    const float dim = g_lightTransmittance ? FogTransmittance(g_fog, position, dirOut, distance) : 1.f;
    return chosenRadiance / Lum(chosenRadiance) * (weightSum / float(S.candidates)) * dim;
}

// F4e: per column, the farthest surface (own, and with its neighbours), as slice coordinates.
bool g_skip = true;   // skip=0: light every cell (before F4e)
std::vector<float> g_ownFarthest, g_nearFarthest;
size_t g_skippedCells = 0, g_totalCells = 0;
void TileDepths(int W, int H)
{
    g_ownFarthest.assign(size_t(GX) * GY, 0.f);
    g_nearFarthest.assign(size_t(GX) * GY, 0.f);
    ParallelZ(GY, [&](int gy) {
        for (int gx = 0; gx < GX; ++gx)
        {
            float farthest = 0.f;
            const int x0 = gx * W / GX, x1 = std::max((gx + 1) * W / GX, x0 + 1), y0 = gy * H / GY, y1 = std::max((gy + 1) * H / GY, y0 + 1);
            for (int py = y0; py < y1; ++py) for (int px = x0; px < x1; ++px)
            {
                const float3 dir = CameraDirection(g_cam, float2((px + 0.5f) / W, (py + 0.5f) / H));
                const float t = FirstHit(g_cam.position, dir);
                farthest = std::max(farthest, t < 1e29f ? t * dot(dir, g_cam.forward) : 1e7f);   // sky: far
            }
            g_ownFarthest[size_t(gy) * GX + gx] = FogDepthToSlice(farthest, g_fog.maxDistance, float(g_slices));
        }
    });
    for (int gy = 0; gy < GY; ++gy) for (int gx = 0; gx < GX; ++gx)
    {
        float m = 0.f;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
        {
            const int ax = std::clamp(gx + dx, 0, GX - 1), ay = std::clamp(gy + dy, 0, GY - 1);
            m = std::max(m, g_ownFarthest[size_t(ay) * GX + ax]);
        }
        g_nearFarthest[size_t(gy) * GX + gx] = m;
    }
}

bool CellEmpty(int x, int y, int z)
{
    float most = 0.f;
    for (int c = 0; c < 8; ++c)
        most = std::max(most, FogDensityAt(g_fog, GridToWorld(float3(float(x + (c & 1)), float(y + ((c >> 1) & 1)), float(z + (c >> 2)))).y));
    return most < g_fog.density * float(FOG_EMPTY_FRACTION);
}

void LightPassDir()
{
    std::vector<size_t> skippedPerSlice(g_slices, 0);
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            if (g_skip && (FogCellHidden(float(z), g_nearFarthest[size_t(y) * GX + x]) || CellEmpty(x, y, z)))
            {
                g_raw.at(x, y, z) = float4(0.f, 0.f, 0.f, float(FOG_SKIPPED));
                g_raw1.at(x, y, z) = float4(0.f);
                ++skippedPerSlice[z];
                continue;
            }
            const uint32_t cellIndex = x + GX * (y + GY * z);
            uint32_t rng = FogHash(cellIndex) ^ FogHash(g_frame * 0x9e3779b9u + 1u);
            uint32_t cellRng = FogHash(cellIndex ^ 0x68bc21ebu);
            const float3 cellOffset(FogRandom(cellRng), FogRandom(cellRng), FogRandom(cellRng));
            float3 s0(0.f), s1(0.f); float through = 0.f;
            for (int s = 0; s < S.samples; ++s)
            {
                const float3 j = FogJitter(g_frame * S.samples + s, cellOffset);
                float3 at = float3(float(x), float(y), float(z)) + j;
                if (g_skip)
                    at.z = FogSampleSlice(float(z), j.z, g_ownFarthest[size_t(y) * GX + x]);
                float3 d;
                const float3 e = SampleLightDir(GridToWorld(at), rng, d, through);
                s0 += e; s1 += Lum(e) * d;
            }
            g_raw.at(x, y, z) = float4(s0 / float(S.samples), through);
            g_raw1.at(x, y, z) = float4(s1 / float(S.samples), 0.f);
        }
    });
    g_skippedCells = 0;
    for (size_t n : skippedPerSlice) g_skippedCells += n;
    g_totalCells = size_t(GX) * GY * g_slices;
}

void SoftenDir(Grid& in, Grid& out, Grid& guide)   // guide: the light (S0) the edge weights come from
{
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            if (g_raw.at(x, y, z).w < 0.f)
            {
                out.at(x, y, z) = in.at(x, y, z);   // skipped (F4e): stays marked
                continue;
            }
            float4 sc(0.f); float ws = 0.f;
            for (int i = 0; i < 27; ++i)
            {
                const int ox = i % 3 - 1, oy = (i / 3) % 3 - 1, oz = i / 9 - 1;
                const int ax = x + ox, ay = y + oy, az = z + oz;
                if (ax < 0 || ay < 0 || az < 0 || ax >= GX || ay >= GY || az >= g_slices) continue;
                if (g_raw.at(ax, ay, az).w < 0.f) continue;   // skipped (F4e): left out, as past the grid
                float w = g_blur ? FogBlurWeight(ox, oy, oz) : (i == 13 ? 1.f : 0.f);
                if (g_edge > 0.f && i != 13)
                {
                    // Less from a neighbour whose light differs much from this cell's (a wall or a
                    // shadow's edge between them), by the relative difference.
                    w *= FogEdgeWeight(Lum(guide.at(x, y, z).xyz()), Lum(guide.at(ax, ay, az).xyz()), g_edge * float(FOG_EDGE_STRENGTH));   // the engine's (F4c); edge= scales it
                }
                sc += w * in.at(ax, ay, az); ws += w;
            }
            out.at(x, y, z) = sc / ws;
        }
    });
}

void AccumulateDir()
{
    Grid& out0 = g_scatter[g_cur]; Grid& hist0 = g_scatter[1 - g_cur];
    Grid& out1 = g_hist1[g_cur]; Grid& hist1 = g_hist1[1 - g_cur];
    ParallelZ(g_slices, [&](int z) {
        for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
        {
            const float3 centre = GridToWorld(float3(x + 0.5f, y + 0.5f, z + 0.5f));
            float4 a = g_soft.at(x, y, z), b = g_soft1.at(x, y, z);
            if (g_historyValid && a.w >= 0.f)
            {
                const float3 prev = WorldToPrevGrid(centre);
                float4 h0 = all(prev >= float3(0.f)) && all(prev <= float3(1.f)) ? hist0.SampleHistory(prev) : float4(0.f, 0.f, 0.f, -1.f);
                if (h0.w >= 0.f)   // (in the grid, and not read from skipped cells, F4e)
                {
                    float4 h1 = hist1.SampleHistory(prev);
                    if (g_clamp > 0.f)
                    {
                        // F4d: last frame's light kept within what this frame's neighbourhood
                        // allows (its mean +- g_clamp standard deviations, from the raw cells).
                        float4 m0(0.f), q0(0.f), m1(0.f), q1(0.f); float n = 0.f;
                        for (int i = 0; i < 27; ++i)
                        {
                            const int ax = x + i % 3 - 1, ay = y + (i / 3) % 3 - 1, az = z + i / 9 - 1;
                            if (ax < 0 || ay < 0 || az < 0 || ax >= GX || ay >= GY || az >= g_slices) continue;
                            const float4 r0 = g_raw.at(ax, ay, az), r1 = g_raw1.at(ax, ay, az);
                            m0 += r0; q0 += r0 * r0; m1 += r1; q1 += r1 * r1; n += 1.f;
                        }
                        m0 /= n; m1 /= n;
                        auto root = [](float4 v) { return float4(std::sqrt(std::max(v.x, 0.f)), std::sqrt(std::max(v.y, 0.f)), std::sqrt(std::max(v.z, 0.f)), std::sqrt(std::max(v.w, 0.f))); };
                        const float4 s0 = root(q0 / n - m0 * m0), s1 = root(q1 / n - m1 * m1);
                        const float spread = g_clamp / (g_clampMean ? std::sqrt(n) : 1.f);   // clampmean=1: the mean's own spread
                        h0 = clamp(h0, m0 - s0 * spread, m0 + s0 * spread);
                        h1 = clamp(h1, m1 - s1 * spread, m1 + s1 * spread);
                    }
                    float alpha = S.alpha;
                    if (g_adapt && g_sceneMoving)   // (the engine: only while something moved lately)
                    {
                        // F4d, as FogAccumulate.hlsl: the further last frame's light is from this
                        // frame's softened light, in units of that light's own spread, the more of
                        // this frame is taken.
                        float sum = 0.f, sumSquares = 0.f, n = 0.f;
                        for (int i = 0; i < 27; ++i)
                        {
                            const int ax = x + i % 3 - 1, ay = y + (i / 3) % 3 - 1, az = z + i / 9 - 1;
                            if (ax < 0 || ay < 0 || az < 0 || ax >= GX || ay >= GY || az >= g_slices) continue;
                            const float l = Lum(g_raw.at(ax, ay, az).xyz());
                            sum += l; sumSquares += l * l; n += 1.f;
                        }
                        const float mean = sum / n;
                        const float spread = FogSoftenedSpread(mean, sumSquares / n);
                        const float zscore = std::abs(Lum(h0.xyz()) - Lum(a.xyz())) / std::max(spread, 1e-6f * std::max(mean, 1e-6f));
                        alpha = FogHistoryAlpha(S.alpha, zscore / g_zscale);   // zscale=: raises both thresholds
                    }
                    a = lerp(h0, a, alpha);
                    b = lerp(h1, b, alpha);
                }
            }
            out0.at(x, y, z) = a; out1.at(x, y, z) = b;
        }
    });
}

// The light scattered towards the camera from S0 and S1: an even part plus one light from the
// mean direction (exact for a single small light, even for light from everywhere).
float3 ScatterTowards(float3 s0, float3 s1, float3 toCamera)
{
    return FogInScattered(s0, s1, toCamera, g_fog.anisotropy);   // the engine's (FogParameters.h)
}

void IntegrateDir()
{
    Grid& in0 = g_scatter[g_cur]; Grid& in1 = g_hist1[g_cur];
    ParallelZ(GY, [&](int y) {
        for (int x = 0; x < GX; ++x)
        {
            const float3 dir = CameraDirection(g_cam, float2((x + 0.5f) / GX, (y + 0.5f) / GY));
            const float lpd = 1.f / std::max(dot(dir, g_cam.forward), 1e-3f);
            float3 g(0.f); float T = 1.f;
            for (int z = 0; z < g_slices; ++z)
            {
                const float th = (FogSliceDepth(z + 1.f, g_fog.maxDistance, float(g_slices)) - FogSliceDepth(float(z), g_fog.maxDistance, float(g_slices))) * lpd;
                const float3 centre = GridToWorld(float3(x + 0.5f, y + 0.5f, z + 0.5f));
                const float sigmaT = FogDensityAt(g_fog, centre.y);
                const float3 sc = ScatterTowards(in0.at(x, y, z).xyz(), in1.at(x, y, z).xyz(), -dir) * sigmaT * g_fog.albedo;
                const float through = std::exp(-sigmaT * th);
                g += T * (sigmaT > 1e-6f ? sc * (1.f - through) / sigmaT : sc * th);
                T *= through;
                g_integrated.at(x, y, z) = float4(g, T);
            }
        }
    });
}

// TRUTH=<paths per pixel>: the fog's light as the reference path tracer computes it (PathTrace.hlsl,
// step F3), single scattering only, as the grid has it: a scattering distance drawn through the fog
// (FogScatterDistance) up to the surface, the lights sampled there (4 candidates, phase function in
// the target), a shadow ray, the transmittance to the light. No grid, no blur, no blend, nothing cut
// off at Max Distance: what the grid is trying to be. With SAVEREF= it becomes the reference the
// grid's runs are measured against (REF=).
float3 TruthSample(float3 dir, uint32_t& rng)
{
    const float hit = FirstHit(g_cam.position, dir);
    const float reach = hit < 1e29f ? hit : 1e4f;
    const float tau = -std::log(1.f - FogRandom(rng));
    const float t = FogScatterDistance(g_fog, g_cam.position, dir, reach, tau);
    if (t < 0.f)
        return float3(0.f);
    const float3 position = g_cam.position + dir * t;
    const int n = int(g_lights.size());
    float weightSum = 0.f, chosenTarget = 0.f;
    float3 chosenPoint(0.f), chosenLight(0.f);
    for (int i = 0; i < 4; ++i)
    {
        const LightPick pick = PickLight(rng);
        const Tri& light = g_lights[pick.index];
        float2 b(FogRandom(rng), FogRandom(rng));
        if (b.x + b.y > 1.f) b = float2(1.f) - b;
        const float3 p = light.base + light.e1 * b.x + light.e2 * b.y;
        const float3 nrm = cross(light.e1, light.e2);
        const float doubleArea = length(nrm);
        const float3 toLight = p - position;
        const float d2 = std::max(dot(toLight, toLight), 1e-8f);
        const float3 wi = toLight / std::sqrt(d2);
        const float cosLight = doubleArea > 0.f ? std::abs(dot(nrm, wi)) / doubleArea : 0.f;
        const float3 f = light.radiance * (FogPhase(dot(wi, dir), g_fog.anisotropy) * cosLight / d2);
        const float target = Lum(f);
        const float weight = target * 0.5f * doubleArea / pick.probability;
        if (!(weight > 0.f)) continue;
        weightSum += weight;
        if (FogRandom(rng) * weightSum < weight) { chosenPoint = p; chosenLight = f; chosenTarget = target; }
    }
    if (!(chosenTarget > 0.f))
        return float3(0.f);
    const float3 toLight = chosenPoint - position;
    const float distance = length(toLight);
    const float3 wi = toLight / distance;
    if (Blocked(position, wi, distance * 0.999f))
        return float3(0.f);
    return g_fog.albedo * chosenLight / chosenTarget * (weightSum / 4.f) * FogTransmittance(g_fog, position, wi, distance);
}

void Truth(int W, int H, int paths, const char* path)
{
    std::vector<unsigned char> img(size_t(W) * H * 3);
    g_display.assign(size_t(W) * H * 3, 0.f);
    ParallelZ(H, [&](int py) {
        for (int px = 0; px < W; ++px)
        {
            const float2 uv((px + 0.5f) / W, (py + 0.5f) / H);
            const float3 dir = CameraDirection(g_cam, uv);
            uint32_t rng = FogHash(uint32_t(py * W + px) * 0x9e3779b9u + 17u + g_truthSeed);   // TRUTHSEED=: another set of paths, to measure the truth's own noise
            float3 c(0.f);
            for (int i = 0; i < paths; ++i)
                c += TruthSample(dir, rng);
            c = c / float(paths);
            c = c / (float3(1.f) + c);
            for (int k = 0; k < 3; ++k)
            {
                float v = std::clamp((&c.x)[k], 0.f, 1.f);
                v = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f;
                img[(size_t(py) * W + px) * 3 + k] = (unsigned char)std::clamp(int(v * 255.f + 0.5f), 0, 255);
                g_display[(size_t(py) * W + px) * 3 + k] = v;
            }
        }
    });
    if (path) stbi_write_png(path, W, H, 3, img.data(), W * 3);
}

void Composite(int W, int H, const char* path)
{
    std::vector<unsigned char> img(size_t(W) * H * 3);
    g_display.assign(size_t(W) * H * 3, 0.f);
    for (int py = 0; py < H; ++py) for (int px = 0; px < W; ++px)
    {
        const float2 uv((px + 0.5f) / W, (py + 0.5f) / H);
        const float3 dir = CameraDirection(g_cam, uv);
        const float t = FirstHit(g_cam.position, dir);
        const float depth = t < 1e29f ? t * dot(dir, g_cam.forward) : 1e4f * dot(dir, g_cam.forward);
        const float boundary = FogDepthToSlice(std::min(depth, g_fog.maxDistance), g_fog.maxDistance, float(g_slices));
        auto lookup = [&](float b) {
            const float w = (std::max(b, 1.f) - 0.5f) / float(g_slices);
            float4 r = g_integrated.Sample(float3(uv.x, uv.y, w));
            if (b < 1.f) r = lerp(float4(0, 0, 0, 1), r, b);
            return r;
        };
        float4 grid;
        if (g_surfaceBias > 0.f && t < 1e29f && depth < g_fog.maxDistance && boundary > g_surfaceBias + 1.f)
        {
            // Stop short of the surface by g_surfaceBias slices (the cells it straddles also hold
            // light from behind it), then the rest of the way at the light of the last cell in front.
            const float b = boundary - g_surfaceBias;
            const float4 front = lookup(b);
            const float4 before = lookup(b - 1.f);
            const float cosAxis = std::max(dot(dir, g_cam.forward), 1e-3f);
            const float lastLen = (FogSliceDepth(b, g_fog.maxDistance, float(g_slices)) - FogSliceDepth(b - 1.f, g_fog.maxDistance, float(g_slices))) / cosAxis;
            const float3 perMetre = max((front.xyz() - before.xyz()) / std::max(before.w * lastLen, 1e-6f), float3(0.f));   // light added per metre, as if unattenuated
            const float startT = FogSliceDepth(b, g_fog.maxDistance, float(g_slices)) / cosAxis;
            const float rest = std::max(t - startT, 0.f);
            const float restT = std::exp(-FogOpticalDepth(g_fog, g_cam.position + dir * startT, dir, rest));
            grid = float4(front.xyz() + front.w * perMetre * rest, front.w * restT);
        }
        else
            grid = lookup(boundary);
        float3 c = grid.xyz();
        c = c / (float3(1.f) + c);
        for (int k = 0; k < 3; ++k)
        {
            float v = std::clamp((&c.x)[k], 0.f, 1.f);
            v = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f;
            img[(size_t(py) * W + px) * 3 + k] = (unsigned char)std::clamp(int(v * 255.f + 0.5f), 0, 255);
            g_display[(size_t(py) * W + px) * 3 + k] = v;
        }
    }
    if (path) stbi_write_png(path, W, H, 3, img.data(), W * 3);
}

int main(int argc, char** argv)
{
    // args: frames out.png [key=value ...]
    int frames = std::atoi(argv[1]);
    const char* out = argv[2];
    int W = 960, H = 540;
    float3 camPos(1.f, 2.5f, 20.f), camTarget(0.f, 1.5f, -5.f);
    float3 move(0.f);   // camera moves this much per frame
    bool north = false;
    bool torches = false;
    float lightStart = 0.f, lightMove = 0.f;   // torches=1: the FogTorches scene (30 small lights along the walls)
    float maxDistance = 32.f, attenuation = 32.f;
    for (int i = 3; i < argc; ++i)
    {
        std::string a = argv[i];
        auto val = [&](const char* k) { return a.rfind(k, 0) == 0 ? a.substr(strlen(k)) : std::string(); };
        if (!val("samples=").empty()) S.samples = std::stoi(val("samples="));
        if (!val("candidates=").empty()) S.candidates = std::stoi(val("candidates="));
        if (!val("alpha=").empty()) S.alpha = std::stof(val("alpha="));
        if (!val("debug=").empty()) S.debug = std::stoi(val("debug="));
        if (!val("north=").empty()) north = std::stoi(val("north="));
        if (!val("maxd=").empty()) maxDistance = std::stof(val("maxd="));
        if (!val("aniso=").empty()) g_anisoArg = std::stof(val("aniso="));
        if (!val("att=").empty()) attenuation = std::stof(val("att="));
        if (!val("movex=").empty()) move.x = std::stof(val("movex="));
        if (!val("camz=").empty()) camPos.z = std::stof(val("camz="));
        if (!val("camy=").empty()) camPos.y = std::stof(val("camy="));
        if (!val("camx=").empty()) camPos.x = std::stof(val("camx="));
        if (!val("w=").empty()) W = std::stoi(val("w="));
        if (!val("dir=").empty()) g_dirMode = std::stoi(val("dir="));
        if (!val("cubic=").empty()) g_cubic = std::stoi(val("cubic="));
        if (!val("tx=").empty()) camTarget.x = std::stof(val("tx="));
        if (!val("ty=").empty()) camTarget.y = std::stof(val("ty="));
        if (!val("tz=").empty()) camTarget.z = std::stof(val("tz="));
        if (!val("h=").empty()) H = std::stoi(val("h="));
        if (!val("guide=").empty()) g_guideHistory = std::stoi(val("guide="));
        if (!val("edge=").empty()) g_edge = std::stof(val("edge="));
        if (!val("bias=").empty()) g_surfaceBias = std::stof(val("bias="));
        if (!val("blur=").empty()) g_blur = std::stoi(val("blur="));
        if (!val("zscale=").empty()) g_zscale = std::stof(val("zscale="));
        if (!val("adapt=").empty()) g_adapt = std::stoi(val("adapt="));
        if (!val("skip=").empty()) g_skip = std::stoi(val("skip="));
        if (!val("clampmean=").empty()) g_clampMean = std::stoi(val("clampmean="));
        if (!val("clamp=").empty()) g_clamp = std::stof(val("clamp="));
        if (!val("lightx=").empty()) lightStart = std::stof(val("lightx="));
        if (!val("lightmove=").empty()) lightMove = std::stof(val("lightmove="));
        if (!val("power=").empty()) g_power = std::stoi(val("power="));
        if (!val("torches=").empty()) torches = std::stoi(val("torches="));
        if (!val("trans=").empty()) g_lightTransmittance = std::stoi(val("trans="));
        if (!val("cell=").empty()) g_cellSize = std::stoi(val("cell="));
        if (!val("slices=").empty()) g_slices = std::stoi(val("slices="));
    }
    Place("Floor", float3(0, -0.2f, 0), float3(10.4f, 0.2f, 10.4f));
    Place("Ceiling", float3(0, 4, 0), float3(10.4f, 0.2f, 10.4f));
    Place("Wall North", float3(0, 0, 5.1f), float3(10.4f, 4, 0.2f), north);
    Place("Wall West", float3(-5.1f, 0, 0), float3(0.2f, 4, 10));
    Place("Wall East", float3(5.1f, 0, 0), float3(0.2f, 4, 10));
    Place("Wall South Left", float3(-3, 0, -5.1f), float3(4.4f, 4, 0.2f));
    Place("Wall South Right", float3(3, 0, -5.1f), float3(4.4f, 4, 0.2f));
    Place("Above the Door", float3(0, 2.6f, -5.1f), float3(1.6f, 1.4f, 0.2f));
    Place("Pillar", float3(-1.5f, 0, 1.5f), float3(0.4f, 4, 0.4f));
    Place("Light Panel", float3(0, 0.3f, -8), float3(3, 3, 0.1f));
    // A box's 12 triangles as lights (the panel; the torches).
    auto boxLights = [&](const Box& b, float3 rad) {
        const float3 lo = b.lo, hi = b.hi;
        auto quad = [&](float3 a, float3 e1, float3 e2) { g_lights.push_back({ a, e1, e2, rad }); g_lights.push_back({ a + e1 + e2, -e1, -e2, rad }); };
        const float3 s = hi - lo;
        quad(lo, float3(s.x, 0, 0), float3(0, s.y, 0));                       // back (z lo)
        quad(float3(lo.x, lo.y, hi.z), float3(s.x, 0, 0), float3(0, s.y, 0)); // front (z hi)
        quad(lo, float3(0, s.y, 0), float3(0, 0, s.z));                       // x lo
        quad(float3(hi.x, lo.y, lo.z), float3(0, s.y, 0), float3(0, 0, s.z)); // x hi
        quad(lo, float3(s.x, 0, 0), float3(0, 0, s.z));                       // y lo
        quad(float3(lo.x, hi.y, lo.z), float3(s.x, 0, 0), float3(0, 0, s.z)); // y hi
    };
    const size_t panelBox = g_boxes.size() - 1;
    boxLights(g_boxes.back(), float3(1.f, 0.92f, 0.8f) * 25.f);
    // lightx=: the panel starts this far along x; lightmove=: it moves this far each frame (F4d).
    auto movePanel = [&](float dx) {
        g_boxes[panelBox].lo.x += dx;
        g_boxes[panelBox].hi.x += dx;
        for (int i = 0; i < 12; ++i)
            g_lights[i].base.x += dx;
    };
    movePanel(lightStart);
    if (torches)
    {
        // As --create-fog-sample's FogTorches scene: ten along each of the west, east and north walls.
        for (int i = 0; i < 10; ++i)
        {
            const float along = -4.05f + 0.9f * float(i);
            for (const float3 at : { float3(-4.9f, 2.2f, along), float3(4.9f, 2.2f, along), float3(along, 2.2f, 4.9f) })
            {
                Place("Torch", at, float3(0.12f));
                boxLights(g_boxes.back(), float3(1.f, 0.55f, 0.2f) * 60.f);
            }
        }
    }
    {
        float total = 0.f;
        for (const Tri& t : g_lights)
            g_cdf.push_back(total += LightPower(t.radiance, length(cross(t.e1, t.e2))));
    }

    g_fog = {};
    g_fog.enabled = 1; g_fog.density = 1.f / attenuation; g_fog.baseHeight = 4.f; g_fog.falloff = 4.f / 6.f;
    g_fog.albedo = float3(1.f); g_fog.anisotropy = g_anisoArg; g_fog.maxDistance = maxDistance;
    GX = (W + g_cellSize - 1) / g_cellSize; GY = (H + g_cellSize - 1) / g_cellSize;
    g_raw.Init(GX, GY, g_slices); g_soft.Init(GX, GY, g_slices);
    g_raw1.Init(GX, GY, g_slices); g_soft1.Init(GX, GY, g_slices); g_hist1[0].Init(GX, GY, g_slices); g_hist1[1].Init(GX, GY, g_slices);
    g_scatter[0].Init(GX, GY, g_slices); g_scatter[1].Init(GX, GY, g_slices); g_integrated.Init(GX, GY, g_slices);
    g_cam = MakeCam(camPos, camTarget, float(W) / H);
    g_prev = g_cam;
    if (getenv("TRUTH"))
    {
        Truth(W, H, std::stoi(getenv("TRUTH")), out);
        if (const char* ref = getenv("SAVEREF"))
        {
            FILE* f = fopen(ref, "wb"); fwrite(g_display.data(), 4, g_display.size(), f); fclose(f);
        }
        return 0;
    }
    if (getenv("PLANE"))
    {
        // Top-down map at height PLANE: light reaching each point (isotropic view: toCamera up),
        // x -8..8, z -10..8 (the room is x, z in -5..5; the panel at z -8).
        const float h = std::stof(getenv("PLANE"));
        const int PW = 320, PH = 360;
        std::vector<float> v(PW * PH);
        float mx = 0.f;
        ParallelZ(PH, [&](int py) {
            for (int px = 0; px < PW; ++px)
            {
                const float3 p(-8.f + 16.f * (px + 0.5f) / PW, h, -10.f + 18.f * (py + 0.5f) / PH);
                uint32_t rng = FogHash(px + 1000 * py);
                float t = 0.f; float3 sum(0.f);
                for (int s = 0; s < 256; ++s) sum += SampleLight(p, float3(0.f, 1.f, 0.f), rng, t);
                v[py * PW + px] = Lum(sum) / 256.f;
            }
        });
        for (float f : v) mx = std::max(mx, f);
        std::vector<unsigned char> img(PW * PH * 3);
        for (int i = 0; i < PW * PH; ++i)
        {
            const float g = std::pow(std::min(v[i] / (mx * 0.25f), 1.f), 1.f / 2.2f);
            img[i * 3] = img[i * 3 + 1] = img[i * 3 + 2] = (unsigned char)(g * 255.f);
        }
        // Walls in red.
        for (int py = 0; py < PH; ++py) for (int px = 0; px < PW; ++px)
        {
            const float3 p(-8.f + 16.f * (px + 0.5f) / PW, h, -10.f + 18.f * (py + 0.5f) / PH);
            for (const Box& b : g_boxes)
                if (b.on && p.x >= b.lo.x && p.x <= b.hi.x && p.z >= b.lo.z && p.z <= b.hi.z && p.y >= b.lo.y && p.y <= b.hi.y)
                    { img[(py * PW + px) * 3] = 200; img[(py * PW + px) * 3 + 1] = 40; img[(py * PW + px) * 3 + 2] = 40; }
        }
        stbi_write_png(out, PW, PH, 3, img.data(), PW * 3);
        return 0;
    }
    for (int f = 0; f < frames; ++f)
    {
        g_prev = g_cam;
        g_cam = MakeCam(camPos + move * float(f), camTarget + move * float(f), float(W) / H);
        if (f > 0 && lightMove != 0.f)
            movePanel(lightMove);
        g_sceneMoving = lightMove != 0.f;   // (the final frame's panel: lightx + (frames - 1) x lightmove)
        g_frame = 1000 + f + (getenv("SEED") ? uint32_t(std::stoul(getenv("SEED"))) * 100000u : 0u);   // SEED=: another run's random numbers
        if (g_dirMode)
        {
            if (g_skip) TileDepths(W, H);
            LightPassDir(); { Grid& guide = g_guideHistory && g_historyValid ? g_scatter[1 - g_cur] : g_raw; const float edgeWas = g_edge; if (g_guideHistory && !g_historyValid) g_edge = 0.f; SoftenDir(g_raw, g_soft, guide); SoftenDir(g_raw1, g_soft1, guide); g_edge = edgeWas; } AccumulateDir(); IntegrateDir();
        }
        else
        {
        LightPass();
        if (getenv("DUMP"))
        {
            // The cells whose light, times their thickness along the view, stands out most.
            struct C { float v; int x, y, z; float4 r; };
            std::vector<C> cs;
            for (int z = 0; z < g_slices; ++z) for (int y = 0; y < GY; ++y) for (int x = 0; x < GX; ++x)
            {
                const float th = FogSliceDepth(z + 1.f, g_fog.maxDistance, float(g_slices)) - FogSliceDepth(float(z), g_fog.maxDistance, float(g_slices));
                const float4 r = g_raw.at(x, y, z);
                cs.push_back({ Lum(r.xyz()) * th, x, y, z, r });
            }
            std::sort(cs.begin(), cs.end(), [](const C& a, const C& b) { return a.v > b.v; });
            for (int i = 0; i < 12; ++i)
            {
                const C& c = cs[i];
                const float3 p = GridToWorld(float3(c.x + 0.5f, c.y + 0.5f, c.z + 0.5f));
                printf("v %.4g lum %.4g through %.0f cell (%d,%d,%d) at (%.2f, %.2f, %.2f)\n", c.v, Lum(c.r.xyz()), c.r.w, c.x, c.y, c.z, p.x, p.y, p.z);
            }
            // Typical value near the doorway for comparison: median of top 1000
            printf("rank 1000: %.4g, rank 10000: %.4g\n", cs[1000].v, cs[10000].v);
        }
        SoftenPass(); AccumulatePass(); IntegratePass();
        }
        if (getenv("METRIC") && f >= frames - 1 - (getenv("METRICFRAMES") ? std::stoi(getenv("METRICFRAMES")) : 20))
        {
            Composite(W, H, nullptr);
            static std::vector<float> last;
            static double change = 0.0; static int n = 0;
            static std::vector<double> perPixel;   // each pixel's own average change: shimmer is local
            if (!last.empty())
            {
                double d = 0.0;
                perPixel.resize(last.size() / 3, 0.0);
                for (size_t i = 0; i < last.size(); ++i)
                {
                    const double c = std::abs(double(g_display[i]) - last[i]);
                    d += c;
                    perPixel[i / 3] += c / 3.0;
                }
                change += d / last.size(); ++n;
            }
            last = g_display;
            if (f == frames - 1)
            {
                printf("frame-to-frame change: %.3f (of 255)\n", 255.0 * change / n);
                std::vector<double> sorted = perPixel;
                std::sort(sorted.begin(), sorted.end());
                printf("  per pixel: 99th percentile %.3f, 99.9th %.3f, worst %.3f\n", 255.0 * sorted[sorted.size() * 99 / 100] / n,
                    255.0 * sorted[sorted.size() * 999 / 1000] / n, 255.0 * sorted.back() / n);
            }
        }
        g_cur = 1 - g_cur; g_historyValid = true;
    }
    if (g_skip && g_totalCells)
        printf("cells lit: %.1f%% (%zu of %zu skipped: hidden or no fog)\n", 100.0 * double(g_totalCells - g_skippedCells) / double(g_totalCells), g_skippedCells, g_totalCells);
    g_cur = 1 - g_cur;   // the last written
    // Integrated is already from the last frame.
    Composite(W, H, out);
    if (const char* ref = getenv("SAVEREF"))
    {
        FILE* f = fopen(ref, "wb"); fwrite(g_display.data(), 4, g_display.size(), f); fclose(f);
    }
    if (const char* ref = getenv("REF"))
    {
        std::vector<float> r(g_display.size());
        FILE* f = fopen(ref, "rb");
        if (!f || fread(r.data(), 4, r.size(), f) != r.size()) { printf("couldn't read %s\n", ref); return 1; }
        fclose(f);
        double d = 0.0;
        for (size_t i = 0; i < r.size(); ++i) d += std::abs(double(g_display[i]) - r[i]);
        printf("error against the reference: %.3f (of 255)\n", 255.0 * d / r.size());
    }
    return 0;
}
