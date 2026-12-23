// RayEngine - drawing the particles (particles P1, docs/plans/particles.md; render/ParticlePass): the
// engine's first rasterized pass. After the denoiser and the composite, before the post effects, each
// living particle is a quad facing the camera (six vertices, an instance a slot of the chunks drawn),
// drawn out along its movement on screen (Stretch), its light added to the image (linear light) and
// what's behind it hidden as much as it covers (premultiplied: glow and lit light added, the image
// times one less its cover). It is hidden behind what the camera sees (the scene's distances,
// NrdViewZ, at the render size) and fades out as it nears a surface behind it, so it never shows a
// hard line where it meets one. Lit particles (P2a) take the light arriving where they are from the
// fog's grid (its shadows included), as the fog itself does; beyond the grid, the sun and the sky's
// average without shadows, as the far fog does.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "particles/Particles.h"
#include "FogParameters.h"

cbuffer c_Draw : register(b0)
{
    ParticleDrawConstants g_Draw;
};
StructuredBuffer<Particle> t_Particles : register(t0);
ByteAddressBuffer t_Chunks : register(t1);   // as the simulation's (particles/Simulate.hlsl)
Texture2D<float> t_ViewZ : register(t2);
// The light arriving at each cell of the fog's grid (S0, S1: FogInScattered), and the sky's average.
Texture3D<float4> t_Arriving : register(t3);
Texture3D<float4> t_ArrivingDirection : register(t4);
Texture2D<float4> t_SkyAverage : register(t5);
Texture3D<float4> t_Integrated : register(t6);   // the fog's gathered light and transmittance (a) up to each slice (P3)
Texture3D<float4> t_Smoke : register(t7);        // the smoke's volume (r: extinction per metre), P3
// Where each pixel's surface really is (xyz; w its apparent depth, 0: none): seen in a mirror, t_ViewZ
// is the distance to what the mirror shows, behind it, so the mirror itself is found from the two.
Texture2D<float4> t_GBufferPosition : register(t8);
// Where a mirror shows the sky (no surface): how far along the pixel's ray the mirror is (w; negative
// through glass or water, 0 no mirror), the composite's u_SkyRay.
Texture2D<float4> t_SkyRay : register(t9);
SamplerState s_Linear : register(s0);
// Flipbooks (P5): the scene's textures, as the surface shaders have them (the bindless table).
VK_BINDING(1, 1) Texture2D t_BindlessTextures[] : register(t0, space2);

// A flipbook's colour and alpha at `uv` (0 to 1 over the frame) for frame `frame` of a `grid` sheet
// (columns in the low 16 bits, rows in the high), left to right, then top to bottom, round again past
// the last; between two whole frames the two blended.
float4 FlipbookSample(int texture, uint grid, float frame, float2 uv)
{
    const uint columns = max(grid & 0xFFFFu, 1u);
    const uint rows = max(grid >> 16, 1u);
    const uint count = columns * rows;
    const uint first = uint(floor(frame)) % count;
    const uint second = (first + 1u) % count;
    const float blend = frac(frame);
    const float2 cell = 1.0 / float2(columns, rows);
    const float2 inside = saturate(uv) * cell;
    Texture2D sheet = t_BindlessTextures[NonUniformResourceIndex(uint(texture))];
    const float4 a = sheet.Sample(s_Linear, float2(first % columns, first / columns) * cell + inside);
    if (blend <= 1e-3 || count == 1u)
        return a;
    const float4 b = sheet.Sample(s_Linear, float2(second % columns, second / columns) * cell + inside);
    return lerp(a, b, blend);
}

// The fog's grid coordinates (0 to 1) of a world position, as LitLight takes them; outside 0..1: not in it.
float3 GridUvw(float3 position)
{
    const float3 d = position - g_Draw.gridPosition;
    const float depth = dot(d, g_Draw.gridForward);
    if (depth <= 1e-3)
        return -1.0;
    return float3(dot(d, g_Draw.gridRight) / (depth * g_Draw.gridTanHalfFovY * g_Draw.gridAspect) * 0.5 + 0.5,
        0.5 - dot(d, g_Draw.gridUp) / (depth * g_Draw.gridTanHalfFovY) * 0.5, sqrt(depth / max(g_Draw.gridMaxDistance, 1e-3)));
}

// How much of a particle's light gets to the camera through the fog and smoke in front of it (P3:
// sparks rising through smoke dim in it): the grid's transmittance up to just in front of it.
float FogThrough(float3 position)
{
    if (g_Draw.gridLit == 0u)
        return 1.0;
    float3 uvw = GridUvw(position);
    uvw.z -= 0.5 / max(g_Draw.gridSlices, 1.0);
    if (any(uvw < 0.0) || any(uvw >= 1.0))
        return 1.0;
    return saturate(t_Integrated.SampleLevel(s_Linear, uvw, 0).a);
}

// (The scene's Volumes dim what's behind them the same way.)
#define VOLUME_BOXES_REGISTER t10
#define VOLUME_SHAPE_REGISTER t11
#define VOLUME_SAMPLER s_Linear
#include "fog/VolumeBoxes.hlsli"

// How much gets through the smoke from the camera to `position` (P3: sparks rising through smoke fade in it).
float SmokeThrough(float3 position)
{
    if ((g_Draw.smokeOn | g_Draw.volumeCount) == 0u)
        return 1.0;
    const float3 toward = position - g_Draw.cameraPosition;
    const float distance = length(toward);
    const float volumes = g_Draw.volumeCount == 0u ? 1.0 : VolumesThrough(g_Draw.volumeCount, g_Draw.cameraPosition, toward / max(distance, 1e-4), distance, 12u, 0.5);
    if (g_Draw.smokeOn == 0u)
        return volumes;
    const float3 size = g_Draw.smokeCell * float(g_Draw.smokeCells);
    const uint steps = 16u;
    float depth = 0.0;
    for (uint i = 0; i < steps; ++i)
    {
        const float3 uvw = (g_Draw.cameraPosition + toward * ((float(i) + 0.5) / float(steps)) - g_Draw.smokeOrigin) / size;
        if (all(uvw > 0.0) && all(uvw < 1.0))
            depth += t_Smoke.SampleLevel(s_Linear, uvw, 0).r;
    }
    return exp(-depth * distance / float(steps)) * volumes;
}

// The light a lit particle at `position` sends towards the camera (`toCamera`, unit), per unit of its
// colour, scattering with `forward` (Henyey-Greenstein g).
float3 LitLight(float3 position, float3 toCamera, float forward)
{
    // Beyond the grid (or with it unlit): the sun and the sky, no shadows. (The sky all round, as the
    // grid takes it since 2026-11-13, fog/FogSky.hlsli: the two meet without a step.)
    const float3 skyAverage = max(t_SkyAverage.Load(int3(0, 0, 0)).rgb, 0.0);
    float3 far = skyAverage;
    if (any(g_Draw.sunIrradiance > 0.0))
        far += g_Draw.sunIrradiance * FogPhase(-dot(g_Draw.sunDirection, toCamera), forward);
    if (g_Draw.gridLit == 0u)
        return far;
    const float3 d = position - g_Draw.gridPosition;
    const float depth = dot(d, g_Draw.gridForward);
    if (depth <= 1e-3)
        return far;
    const float3 uvw = float3(dot(d, g_Draw.gridRight) / (depth * g_Draw.gridTanHalfFovY * g_Draw.gridAspect) * 0.5 + 0.5,
        0.5 - dot(d, g_Draw.gridUp) / (depth * g_Draw.gridTanHalfFovY) * 0.5, sqrt(depth / max(g_Draw.gridMaxDistance, 1e-3)));
    if (any(uvw < 0.0) || any(uvw >= 1.0))
        return far;
    const float3 s0 = t_Arriving.SampleLevel(s_Linear, uvw, 0).rgb;
    const float4 s1 = t_ArrivingDirection.SampleLevel(s_Linear, uvw, 0);
    // (w: the share of the sky the grid's cell sees; its light is the sky's, all round: FogSky.hlsli.)
    const float3 near = FogInScattered(max(s0, 0.0), s1.xyz, toCamera, forward) + skyAverage * saturate(s1.w);
    // (Over the grid's last tenth of its depth, towards the far light: no step at its end.)
    return lerp(far, near, saturate((1.0 - uvw.z) * 10.0));
}

struct VertexOut
{
    float4 position : SV_Position;
    // Where in the particle's shape: metres across its streak (x, along its movement) and its
    // width (y), from its middle.
    float2 local : TEXCOORD0;
    nointerpolation float3 glow : TEXCOORD1;    // its glow and lit light, spread over its streak
    nointerpolation float cover : TEXCOORD4;
    nointerpolation float4 shape : TEXCOORD2;   // half the streak's length, radius, softness, the soft-depth distance
    float viewDepth : TEXCOORD3;
    nointerpolation float reflected : TEXCOORD5;  // 1: also seen by mirror rays (P6): drawn here only up to the first bend
    // Its flipbook (P5): the texture (-1 none), its grid, the frame, and the sprite's turn (cos, sin).
    nointerpolation int texture : TEXCOORD6;
    nointerpolation uint grid : TEXCOORD7;
    nointerpolation float frame : TEXCOORD8;
    nointerpolation float2 turn : TEXCOORD9;
};

VertexOut Hidden()
{
    VertexOut o;
    o.position = float4(-2.0, -2.0, 0.0, 1.0);   // (every corner the same point: nothing drawn)
    o.local = 0.0;
    o.glow = 0.0;
    o.cover = 0.0;
    o.shape = 0.0;
    o.viewDepth = 0.0;
    o.reflected = 0.0;
    o.texture = -1;
    o.grid = 0x10001u;
    o.frame = 0.0;
    o.turn = float2(1.0, 0.0);
    return o;
}

VertexOut MainVS(uint vertex : SV_VertexID, uint instance : SV_InstanceID)
{
    const uint entry = t_Chunks.Load((instance / PARTICLE_CHUNK) * 4u);
    const Particle p = t_Particles[(entry & 0xFFFFu) * PARTICLE_CHUNK + instance % PARTICLE_CHUNK];
    if (p.kind == PARTICLE_KIND_SOFT || p.lifetime <= 0.0 || p.size <= 0.0 || (all(p.glow <= 0.0) && all(p.albedo <= 0.0) && p.cover <= 0.0))
        return Hidden();
    const float3 toParticle = p.position - g_Draw.cameraPosition;
    const float depth = dot(toParticle, g_Draw.cameraForward);
    if (depth < 0.05)
        return Hidden();
    const float radius = 0.5 * p.size;
    // Drawn out along its movement as the camera sees it (across the view only), trailing behind.
    const float3 view = normalize(toParticle);
    const float3 motion = p.velocity * p.stretch;
    const float3 across = motion - dot(motion, view) * view;
    const float streak = length(across);
    float3 axisA = g_Draw.cameraRight;
    float3 axisB = g_Draw.cameraUp;
    float3 centre = p.position;
    if (streak > 1e-4)
    {
        axisA = across / streak;
        axisB = normalize(cross(view, axisA));
        centre -= 0.5 * across;
    }
    const float halfStreak = 0.5 * streak;
    // (The same light spread over a longer streak: a fast spark isn't brighter than a slow one.)
    const float spread = p.size / (p.size + streak);

    static const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    const float2 corner = corners[vertex % 6u];
    // (A turned picture reaches past the round one's square: the quad grown to hold its corners.)
    const float grow = p.texture >= 0 && abs(sin(2.0 * p.rotation)) > 1e-3 ? 1.4143 : 1.0;
    const float2 local = corner * float2(halfStreak + radius * grow, radius * grow);
    const float3 world = centre + axisA * local.x + axisB * local.y;
    const float3 rel = world - g_Draw.cameraPosition;
    const float z = dot(rel, g_Draw.cameraForward);
    VertexOut o;
    o.position = float4(dot(rel, g_Draw.cameraRight) / (g_Draw.tanHalfFovY * g_Draw.aspect), dot(rel, g_Draw.cameraUp) / g_Draw.tanHalfFovY,
        0.5 * z, z);
    o.local = local;
    const float3 lit = any(p.albedo > 0.0) ? p.albedo * LitLight(p.position, -view, p.forward) : 0.0;
    const float through = FogThrough(p.position) * SmokeThrough(p.position);
    o.glow = (p.glow + lit) * (spread * through);
    o.cover = p.cover * (spread * through);
    o.shape = float4(halfStreak, radius, p.softness, max(radius, g_Draw.softDepth));
    o.viewDepth = z;
    o.reflected = p.reflected;
    o.texture = p.texture;
    o.grid = p.grid;
    o.frame = p.frame;
    o.turn = float2(cos(p.rotation), sin(p.rotation));
    return o;
}

float4 MainPS(VertexOut input) : SV_Target0
{
    // Distance from the streak's middle line, over its radius: 0 on it, 1 at its edge.
    const float halfStreak = input.shape.x;
    const float radius = max(input.shape.y, 1e-5);
    const float2 fromLine = float2(max(abs(input.local.x) - halfStreak, 0.0), input.local.y);
    const float q = length(fromLine) / radius;
    // Softness 0: a disc with a pixel-soft edge; 1: fading out from the middle.
    const float edge = max(input.shape.z, 0.04);
    float shape = smoothstep(0.0, 1.0, saturate((1.0 - q) / edge));
    // A flipbook (P5): its picture's alpha the shape (over the whole quad, turned; along a streak,
    // stretched with it), its colour times the particle's.
    float3 tint = 1.0;
    if (input.texture >= 0)
    {
        const float2 span = float2(halfStreak + radius, radius);
        float2 xy = input.local / span;                 // (-1 to 1 over the quad)
        xy = float2(xy.x * input.turn.x - xy.y * input.turn.y, xy.x * input.turn.y + xy.y * input.turn.x);
        const float4 picture = FlipbookSample(input.texture, input.grid, input.frame, float2(xy.x, -xy.y) * 0.5 + 0.5);
        // (The faintest alpha taken as none: a sheet's empty space, after texture compression and its
        // smaller copies, keeps a trace of alpha that a bright particle's Brightness (20 or more) made
        // a visible square round each picture; 2026-11-02.)
        shape = saturate((picture.a - 0.02) / 0.98) * (all(abs(xy) <= 1.0) ? 1.0 : 0.0);
        tint = picture.rgb;
    }
    if (shape <= 0.0)
        discard;
    // Behind a surface: hidden; just in front of one: fading out towards it.
    const uint2 pixel = min(uint2(input.position.xy * g_Draw.viewZSize / g_Draw.outputSize), uint2(g_Draw.viewZSize) - 1u);
    float sceneDepth = t_ViewZ.Load(int3(pixel, 0));
    // Seen in a mirror: hidden by the mirror, not by what it shows behind it (a particle behind the
    // mirror stays behind it; what mirrors show of particles waits for P6).
    const float4 surface = t_GBufferPosition.Load(int3(pixel, 0));
    const float2 ndc = float2(input.position.x / g_Draw.outputSize.x * 2.0 - 1.0, 1.0 - input.position.y / g_Draw.outputSize.y * 2.0);
    const float3 dir = normalize(g_Draw.cameraForward + ndc.x * g_Draw.tanHalfFovY * g_Draw.aspect * g_Draw.cameraRight
        + ndc.y * g_Draw.tanHalfFovY * g_Draw.cameraUp);
    const float along = max(dot(dir, g_Draw.cameraForward), 1e-3);
    if (surface.w > 0.0)
    {
        // (A surface in the mirror: the mirror from where it really is and where it seems to be.)
        const float travelled = surface.w / along;
        const float mirror = FogMirrorDistance(surface.xyz - g_Draw.cameraPosition, dir, travelled);
        if (mirror < travelled * 0.999)
            sceneDepth = min(sceneDepth, mirror * along);
    }
    else
    {
        // (The sky in the mirror: no surface, so the mirror's own distance, as the G-buffer kept it.)
        const float mirror = t_SkyRay.Load(int3(pixel, 0)).w;
        if (mirror > 0.0)
            sceneDepth = min(sceneDepth, mirror * along);
    }
    // Reflected ones (P6) beyond the first mirror, glass or water are the rays' to show (bent, as it
    // shows them): drawn here only up to it. (t_SkyRay's w: that distance, negative with glass on the way.)
    if (input.reflected > 0.5)
    {
        const float bend = abs(t_SkyRay.Load(int3(pixel, 0)).w);
        if (bend > 0.0)
            sceneDepth = min(sceneDepth, bend * along);
    }
    const float nearSurface = saturate((sceneDepth - input.viewDepth) / input.shape.w);
    if (nearSurface <= 0.0)
        discard;
    const float shown = shape * nearSurface;
    return float4(input.glow * tint * shown, saturate(input.cover * shown));
}
