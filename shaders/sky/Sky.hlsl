// RayEngine - the procedural sky (lights and sky K2): Earth's atmosphere lit by the sun, drawn into
// the environment map, after Hillaire 2020 (Atmosphere.h). Three passes, run only when the sun or
// the sky's settings change:
//   Transmittance:   how much sunlight gets through the air to each height, at each angle (a table);
//   MultiScattering: the light scattered more than once, all orders, per height and sun angle
//                    (Hillaire's isotropic approximation: second order, then a geometric series);
//   Environment:     each direction of the sky, by marching through the air: the sun's light
//                    scattered once towards the viewer (Rayleigh and Mie, each with its own phase
//                    function, in the planet's shadow or not), plus the multiple scattering, plus
//                    the ground far below the horizon lit by the sun. Into the sky without clouds;
//   CloudsOver:      the environment map: that sky with the clouds in front (lights and sky K4a).
// Everything is computed for a sun of irradiance 1 above the air, then scaled by the sun's.
// The sun's disc isn't drawn here: it is the Directional Light (no light counted twice).
// Then the table of where the sky is bright (SkyParameters.h), for the direct light pass's environment light:
//   PdfBase:         each cell: the map's brightness there times the solid angle the cell covers;
//   PdfDown:         each halving, the average of four cells (once per level).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] sky clouds

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "SkyParameters.h"

// The scene's surface shaders, for Sky shaders (lights and sky K3): they live beside them, read
// their material's properties the same way (the sky pass's own property buffer, t17: the engine's
// block, then the sky material's) and textures the same way (bindless). Nothing else of the scene
// is used: its BVH and geometry are declared out of the way, never bound.
#define CLOUDS_FULL_SHADER   // (it draws the clouds from their shader: sky/Clouds.hlsli)
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
#include "SceneAccess.hlsli"

// Each pass reads what earlier ones wrote (t0, t1) and writes one table (u0).
ConstantBuffer<SkyPassConstants> g_Sky       : register(b0);
Texture2D<float4> t_Read0                    : register(t0);
Texture2D<float4> t_Read1                    : register(t1);
RWTexture2D<float4> u_Output                 : register(u0);
RWTexture2D<float> u_OutputTable             : register(u0);   // (the brightness table's one channel)
#define t_Transmittance t_Read0              // (the multiple scattering and environment passes)
#define t_MultiScattering t_Read1
SamplerState s_LinearClamp                   : register(s0);

static const float c_Pi = 3.14159265;

float3 SampleTransmittance(AtmosphereConstants a, float r, float mu)
{
    return t_Transmittance.SampleLevel(s_LinearClamp, AtmosphereTransmittanceUv(a, r, mu), 0).rgb;
}

// Sunlight arriving at radius `r` with the sun at cosine `muSun` from the vertical: none where the
// planet is in the way.
float3 SunArriving(AtmosphereConstants a, float r, float muSun)
{
    if (AtmosphereDistanceToGround(a, r, muSun) >= 0.0)
        return 0.0;
    return SampleTransmittance(a, r, muSun);
}

float3 SampleMultiScattering(AtmosphereConstants a, float r, float muSun)
{
    const float2 uv = float2(muSun * 0.5 + 0.5, saturate((r - a.bottomRadius) / (a.topRadius - a.bottomRadius)));
    return t_MultiScattering.SampleLevel(s_LinearClamp, uv, 0).rgb;
}

float RayleighPhase(float cosTheta)
{
    return 3.0 / (16.0 * c_Pi) * (1.0 + cosTheta * cosTheta);
}

// Cornette-Shanks: Henyey-Greenstein made closer to real haze (a little light scattered back).
float MiePhase(float g, float cosTheta)
{
    const float g2 = g * g;
    const float denominator = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return 3.0 / (8.0 * c_Pi) * (1.0 - g2) * (1.0 + cosTheta * cosTheta) / ((2.0 + g2) * denominator * sqrt(denominator));
}

// ---- Transmittance ----------------------------------------------------------------------------
[numthreads(ATMOSPHERE_GROUP_SIZE, ATMOSPHERE_GROUP_SIZE, 1)]
void Transmittance(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(ATMOSPHERE_TRANSMITTANCE_WIDTH, ATMOSPHERE_TRANSMITTANCE_HEIGHT)))
        return;
    const AtmosphereConstants a = g_Sky.atmosphere;
    const float2 uv = (float2(pixel) + 0.5) / float2(ATMOSPHERE_TRANSMITTANCE_WIDTH, ATMOSPHERE_TRANSMITTANCE_HEIGHT);
    float r, mu;
    AtmosphereFromTransmittanceUv(a, uv, r, mu);
    u_Output[pixel] = float4(AtmosphereTransmittanceToTop(a, r, mu, 40), 1.0);
}

// ---- Multiple scattering ---------------------------------------------------------------------
// From a point at radius `r` with the sun at `muSun`: over 64 directions spread evenly over the
// sphere, the light scattered once towards the point (isotropically) and the share of light any
// scattering sends on (f_ms); multiple scattering of every order is then L2 / (1 - f_ms).
[numthreads(ATMOSPHERE_GROUP_SIZE, ATMOSPHERE_GROUP_SIZE, 1)]
void MultiScattering(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(ATMOSPHERE_MULTISCATTER_SIZE, ATMOSPHERE_MULTISCATTER_SIZE)))
        return;
    const AtmosphereConstants a = g_Sky.atmosphere;
    const float2 uv = (float2(pixel) + 0.5) / float(ATMOSPHERE_MULTISCATTER_SIZE);
    const float muSun = uv.x * 2.0 - 1.0;
    const float r = a.bottomRadius + max(uv.y * (a.topRadius - a.bottomRadius), 0.001);
    const float3 position = float3(0.0, r, 0.0);
    const float3 sun = float3(sqrt(max(1.0 - muSun * muSun, 0.0)), muSun, 0.0);
    const float isotropic = 1.0 / (4.0 * c_Pi);

    static const uint directionCount = 64;
    static const uint stepCount = 20;
    float3 secondOrder = 0.0;
    float3 transfer = 0.0;
    for (uint i = 0; i < directionCount; ++i)
    {
        // A spherical Fibonacci set: even over the sphere.
        const float z = 1.0 - (2.0 * float(i) + 1.0) / float(directionCount);
        const float ring = sqrt(max(1.0 - z * z, 0.0));
        const float angle = float(i) * 2.39996323;
        const float3 dir = float3(ring * cos(angle), z, ring * sin(angle));

        const float ground = AtmosphereDistanceToGround(a, r, dir.y);
        const float tMax = ground >= 0.0 ? ground : AtmosphereDistanceToTop(a, r, dir.y);
        const float dt = tMax / float(stepCount);
        float3 throughput = 1.0;
        float3 light = 0.0;
        float3 scatteredOn = 0.0;
        for (uint s = 0; s < stepCount; ++s)
        {
            const float3 p = position + dir * ((float(s) + 0.5) * dt);
            const float rp = length(p);
            const float height = rp - a.bottomRadius;
            const float3 scattering = a.rayleighScattering * AtmosphereRayleighDensity(a, height)
                + a.mieScattering * AtmosphereMieDensity(a, height);
            const float3 extinction = max(AtmosphereExtinction(a, height), 1e-7);
            const float3 stepTransmittance = exp(-extinction * dt);
            const float3 integral = (1.0 - stepTransmittance) / extinction;   // (the step's exact integral of the fade)
            light += throughput * scattering * isotropic * SunArriving(a, rp, dot(p / rp, sun)) * integral;
            scatteredOn += throughput * scattering * integral;
            throughput *= stepTransmittance;
        }
        if (ground >= 0.0)
        {
            const float3 p = position + dir * ground;
            const float3 up = normalize(p);
            const float muGround = dot(up, sun);
            light += throughput * SunArriving(a, a.bottomRadius + 1e-3, muGround) * saturate(muGround) * a.groundAlbedo / c_Pi;
        }
        secondOrder += light;
        transfer += scatteredOn;
    }
    secondOrder /= float(directionCount);
    transfer /= float(directionCount);
    u_Output[pixel] = float4(secondOrder / max(1.0 - transfer, 1e-3), 1.0);
}

// ---- The environment map ---------------------------------------------------------------------
// The sky in direction `dir`, given the atmosphere's there: the Sky shader's (lights and sky K3) or
// the atmosphere itself, times the Sky's Intensity; never negative, NaN or past what half floats hold.
float3 SkyRadiance(float3 dir, float3 atmosphere)
{
    float3 sky = atmosphere;
    if (g_Sky.skyShader != SKY_SHADER_NONE)
    {
        SkyInput input;
        input.direction = dir;
        input.sunDirection = g_Sky.sunDirection;
        input.sunColor = g_Sky.sunColor;
        input.atmosphere = atmosphere;
        input.time = g_Sky.time;
        input.pixelAngle = 2.0 * c_Pi / float(SKY_ENVIRONMENT_WIDTH);
        s_SurfaceBlock = SKY_BLOCK;   // (the Sky's shader's settings: surface/SurfaceProperties.hlsli)
        sky = RunSkyShader(g_Sky.skyShader, input);
    }
    sky *= g_Sky.intensity;
    return any(isnan(sky)) ? 0.0 : clamp(sky, 0.0, 60000.0);
}

[numthreads(ATMOSPHERE_GROUP_SIZE, ATMOSPHERE_GROUP_SIZE, 1)]
void Environment(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Sky.environmentSize))
        return;
    const AtmosphereConstants a = g_Sky.atmosphere;
    const float3 dir = SkyUvToDirection((float2(pixel) + 0.5) / float2(g_Sky.environmentSize));
    const float3 sun = g_Sky.sunDirection;
    if (!any(g_Sky.sunIrradiance > 0.0))
    {
        u_Output[pixel] = float4(SkyRadiance(dir, 0.0), 1.0);   // (no sun: no atmosphere; a Sky shader may still draw)
        return;
    }
    const float r = a.bottomRadius + a.viewHeight;
    const float3 position = float3(0.0, r, 0.0);

    const float ground = AtmosphereDistanceToGround(a, r, dir.y);
    const float tMax = ground >= 0.0 ? ground : AtmosphereDistanceToTop(a, r, dir.y);
    const float cosTheta = dot(dir, sun);
    const float rayleighPhase = RayleighPhase(cosTheta);
    const float miePhase = MiePhase(a.mieAnisotropy, cosTheta);

    // Steps closer together near the viewer, where the air is thickest (t grows with the square).
    static const uint stepCount = 40;
    float3 throughput = 1.0;
    float3 light = 0.0;
    float previousT = 0.0;
    for (uint s = 0; s < stepCount; ++s)
    {
        const float f = (float(s) + 1.0) / float(stepCount);
        const float t = tMax * f * f;
        const float dt = t - previousT;
        const float3 p = position + dir * (previousT + 0.5 * dt);
        previousT = t;
        const float rp = length(p);
        const float height = rp - a.bottomRadius;
        const float muSun = dot(p / rp, sun);
        const float3 rayleigh = a.rayleighScattering * AtmosphereRayleighDensity(a, height);
        const float3 mie = a.mieScattering * AtmosphereMieDensity(a, height);
        const float3 extinction = max(AtmosphereExtinction(a, height), 1e-7);
        const float3 source = (rayleigh * rayleighPhase + mie * miePhase) * SunArriving(a, rp, muSun)
            + (rayleigh + mie) * SampleMultiScattering(a, rp, muSun);
        const float3 stepTransmittance = exp(-extinction * dt);
        light += throughput * source * (1.0 - stepTransmittance) / extinction;
        throughput *= stepTransmittance;
    }
    if (ground >= 0.0)
    {
        // The ground, far below the horizon, lit by the sun (and dimmed by the air between).
        const float3 up = normalize(position + dir * ground);
        const float muGround = dot(up, sun);
        light += throughput * SunArriving(a, a.bottomRadius + 1e-3, muGround) * saturate(muGround) * a.groundAlbedo / c_Pi;
    }
    u_Output[pixel] = float4(SkyRadiance(dir, light * g_Sky.sunIrradiance), 1.0);
}

// ---- The clouds (lights and sky K4a) -----------------------------------------------------------
// The environment map: the sky just drawn (t0, the sky without clouds, which the camera's rays also
// read to draw the clouds sharply over it) with the clouds in front, at this map's coarse detail.
// Without clouds, the same sky.
[numthreads(SKY_GROUP_SIZE, SKY_GROUP_SIZE, 1)]
void CloudsOver(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Sky.environmentSize))
        return;
    const float3 clear = t_Read0.Load(int3(pixel, 0)).rgb;
    const float3 dir = SkyUvToDirection((float2(pixel) + 0.5) / float2(g_Sky.environmentSize));
    const float pixelAngle = c_Pi / float(g_Sky.environmentSize.y);
    // (Seen from the world's origin: the camera's sharp clouds are seen from where it is, the same
    // clouds a little shifted for a camera kilometres away; the light they give hardly differs.)
    const float3 sky = SkyWithClouds(float3(0.0, 0.0, 0.0), dir, pixelAngle, clear, g_Sky.sunDirection, g_Sky.sunColor);
    u_Output[pixel] = float4(any(isnan(sky)) ? 0.0 : clamp(sky, 0.0, 60000.0), 1.0);
}

// The clouds' shadow map: their density over a square of the layer (the engine's block says which),
// one texel each, for every ray towards the sun to read instead of running the shader.
[numthreads(SKY_GROUP_SIZE, SKY_GROUP_SIZE, 1)]
void CloudShadows(uint2 pixel : SV_DispatchThreadID)
{
    uint width, height;
    u_OutputTable.GetDimensions(width, height);
    if (any(pixel >= uint2(width, height)))
        return;
    const CloudLayer layer = LoadCloudLayer();
    if (!layer.on)
        return;
    const float texel = layer.shadowSize / float(width);
    const float2 position = layer.shadowCenter + ((float2(pixel) + 0.5) / float2(width, height) - 0.5) * layer.shadowSize;
    if (layer.thickness > 0.0 && layer.panorama >= 0)
    {
        // Volumetric clouds (K4b-2): the depth of cloud the sun's light crosses from the slab's base
        // here up through its top (CloudSunTransmittance takes exp(-it)), in 16 steps.
        const float3 sunDir = g_Sky.sunDirection;
        float depth = 0.0;
        if (sunDir.y > 0.0)
        {
            const float3 base = float3(position.x, layer.altitude, position.y);
            const float slant = layer.thickness / max(sunDir.y, 0.08);
            const float dt = slant / 16.0;
            for (uint i = 0; i < 16; ++i)
                depth += CloudDensityAt(layer, base + sunDir * ((float(i) + 0.5) * dt), layer.shadowCenter, max(texel, 0.5 * dt), true)
                    * CLOUD_EXTINCTION * dt;
        }
        u_OutputTable[pixel] = isnan(depth) ? 0.0 : min(depth, 1000.0);
        return;
    }
    const float density = CloudAt(layer, position, texel, true).density;
    u_OutputTable[pixel] = isnan(density) ? 0.0 : min(density, 1000.0);
}

// ---- Where the sky is bright ------------------------------------------------------------------
float SkyLuminance(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

[numthreads(SKY_GROUP_SIZE, SKY_GROUP_SIZE, 1)]
void PdfBase(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(SKY_PDF_SIZE, SKY_PDF_SIZE)))
        return;
    // The cell's middle, read from the map (t0) with its neighbours blended in: a cell is two of
    // the map's pixels across, one down.
    const float2 uv = (float2(pixel) + 0.5) / float(SKY_PDF_SIZE);
    const float brightness = SkyLuminance(t_Read0.SampleLevel(s_LinearClamp, uv, 0).rgb);
    u_OutputTable[pixel] = max(brightness, 0.0) * sin(uv.y * c_Pi);
}

[numthreads(SKY_GROUP_SIZE, SKY_GROUP_SIZE, 1)]
void PdfDown(uint2 pixel : SV_DispatchThreadID)
{
    uint width, height;
    u_OutputTable.GetDimensions(width, height);
    if (any(pixel >= uint2(width, height)))
        return;
    const int2 p = int2(pixel) * 2;
    const float sum = t_Read0.Load(int3(p, 0)).x + t_Read0.Load(int3(p + int2(1, 0), 0)).x
        + t_Read0.Load(int3(p + int2(0, 1), 0)).x + t_Read0.Load(int3(p + int2(1, 1), 0)).x;
    u_OutputTable[pixel] = 0.25 * sum;
}

// ---- The sky's average ------------------------------------------------------------------------
// The sky's light averaged over every direction (what fog that scatters evenly gets from it), and which
// way it leans (2026-11-13): texel 0 the average, texels 1 to 3 the average of the light times the x, y
// and z of where it comes from (the sky's first-order spherical harmonics, as averages). The fog's
// forward scattering takes the sky's light from these (fog/FogSky.hlsli): smooth, so the clouds behind
// aren't printed onto the fog in front (2026-11-13: "those blotches look like clouds"). One group
// of 16 x 16 threads, each summing a patch of 32 x 16 points of the map weighted by the solid angle they
// cover, then added up.
groupshared float3 s_SkySum[256];
groupshared float3 s_SkySumX[256];
groupshared float3 s_SkySumY[256];
groupshared float3 s_SkySumZ[256];

[numthreads(16, 16, 1)]
void Average(uint2 thread : SV_GroupThreadID)
{
    const uint flat = thread.y * 16 + thread.x;
    float3 sum = 0.0, sumX = 0.0, sumY = 0.0, sumZ = 0.0;
    for (uint j = 0; j < 16; ++j)
        for (uint i = 0; i < 32; ++i)
        {
            // A 512 x 256 grid of points over the map, this thread's patch of it.
            const float2 uv = (float2(thread.x * 32 + i, thread.y * 16 + j) + 0.5) / float2(512.0, 256.0);
            const float3 light = t_Read0.SampleLevel(s_LinearClamp, uv, 0).rgb * sin(uv.y * c_Pi);
            const float3 from = SkyUvToDirection(uv);
            sum += light;
            sumX += light * from.x;
            sumY += light * from.y;
            sumZ += light * from.z;
        }
    s_SkySum[flat] = sum;
    s_SkySumX[flat] = sumX;
    s_SkySumY[flat] = sumY;
    s_SkySumZ[flat] = sumZ;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 128; stride > 0; stride >>= 1)
    {
        if (flat < stride)
        {
            s_SkySum[flat] += s_SkySum[flat + stride];
            s_SkySumX[flat] += s_SkySumX[flat + stride];
            s_SkySumY[flat] += s_SkySumY[flat + stride];
            s_SkySumZ[flat] += s_SkySumZ[flat + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (flat == 0)
    {
        // Each point covers (2 pi / 512) x (pi / 256) x sin; over 4 pi for the average.
        const float scale = (2.0 * c_Pi / 512.0) * (c_Pi / 256.0) / (4.0 * c_Pi);
        u_Output[uint2(0, 0)] = float4(s_SkySum[0] * scale, 1.0);
        u_Output[uint2(1, 0)] = float4(s_SkySumX[0] * scale, 1.0);
        u_Output[uint2(2, 0)] = float4(s_SkySumY[0] * scale, 1.0);
        u_Output[uint2(3, 0)] = float4(s_SkySumZ[0] * scale, 1.0);
    }
}
