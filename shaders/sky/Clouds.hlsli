// RayEngine - the clouds as every pass sees them (lights and sky K4a, docs/plans/lights-and-sky.md):
// a layer at the Clouds component's Altitude, how much cloud there is at each point of it from the
// component's Clouds shader (RunCloudShader), lit here the same way wherever it is seen:
//   - the sky pass draws it into the environment map (the sky's light, rough reflections, bounces);
//   - the camera's rays and sharp reflections see it per pixel, over the sky without clouds (the
//     environment map is about 0.7 degrees a pixel, too soft for clouds seen directly);
//   - every ray towards the sun is dimmed by the cloud where it crosses the layer: the clouds'
//     shadows on the ground and in the fog, and the sun's disc behind them.
// Everything comes from the engine's block (t17: EngineBlock.h, the clouds' shader's values at
// CLOUD_BLOCK_OFFSET) and the bindless textures (the sky without clouds), which every pass that
// includes SceneAccess.hlsli has, so no pass needs bindings of its own for them.
//
// The light (an approximation, for a layer seen from below and far off): the sun's light through
// the layer towards it, stepping through half the layer's thickness, scattered towards the viewer
// with several orders summed, each weaker, wider and less dimmed (Wrenninge's multiple-scattering
// octaves; bright edges and silver linings with the sun behind, dark bellies under thick cloud); and
// the sky's light, from straight up and the horizon. Far away the clouds fade into the sky behind.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CLOUDS_HLSLI
#define RAY_CLOUDS_HLSLI

#include "SkyParameters.h"
#include "surface/EngineBlock.h"
#include "sky/CloudGeometry.h"
#include "sky/CloudVolume.h"

static const float c_CloudThickness = 600.0;          // metres: how deep the layer is for the sun's light
static const float c_CloudOpacity = 3.0;              // density 1 hides 95% of the sky behind
static const float c_CloudLightDepth = 2.0;           // the sun's dimming per unit of density through half the layer
static const float c_CloudShadowDepth = 3.0;          // the shadow of density 1 lets 5% through
static const float c_CloudFadeDistance = 120000.0;    // metres: gone into the haze by here
static const float c_PanoramaZenithCap = 0.9945;      // cos 6 degrees: within it, the panorama's ring averaged in
static const float c_CloudShadowFootprint = 25.0;     // metres: the detail shadows keep

struct CloudLayer
{
    bool on;
    uint shader;
    float altitude;
    float thickness;    // a volumetric shader's slab (decision 0016); 0: a flat layer
    float shadows;
    int clearSky;
    int shadowMap;
    float shadowSize;
    float2 shadowCenter;
    int panorama;       // the volumetric clouds as the camera sees them (K4b-2); -1: none
};

// Which Clouds shaders a pass compiles in. A volumetric shader (the library's Clouds) is large, and
// each call to it is compiled in whole: in the real-time passes, which call the clouds from many
// places (the sun's light through them at every surface, the fog), it took the editor's start after
// a change to it to 4.5 minutes, nearly all of it in the real-time lighting's pipelines (the author,
// 2026-10-25). Those passes don't need it: they read the clouds the sky pass draws (the panorama,
// the shadow map, the cover map). So a pass gets the flat layers' shaders alone (RunFlatCloudShader)
// unless it defines CLOUDS_FULL_SHADER before including this: the reference path tracer, which walks
// through the clouds, and the sky pass's own shaders, which draw them.
#ifdef CLOUDS_FULL_SHADER
#define RUN_CLOUD_SHADER RunCloudShader
#else
// (No Clouds shader at all in the real-time passes since 2026-10-26: the flat ones are drawn into the
// panorama by the sky pass too. Clouds Simple worked out per pixel there cost the G-buffer pass about
// 2 ms, the author's measurement, and compiled its whole layer code into every one of them.)
void CloudShaderNone(uint shader, CloudInput input, inout CloudOutput o)
{
    o.density = 0.0;
}
#define RUN_CLOUD_SHADER CloudShaderNone
#endif

CloudLayer LoadCloudLayer()
{
    CloudLayer layer;
    layer.shader = t_SurfaceProperties.Load(48);
    layer.altitude = asfloat(t_SurfaceProperties.Load(52));
    layer.thickness = asfloat(t_SurfaceProperties.Load(248));
    layer.shadows = saturate(asfloat(t_SurfaceProperties.Load(56)));
    layer.clearSky = asint(t_SurfaceProperties.Load(60));
    layer.shadowMap = asint(t_SurfaceProperties.Load(64));
    layer.shadowSize = asfloat(t_SurfaceProperties.Load(68));
    layer.shadowCenter = asfloat(t_SurfaceProperties.Load2(72));
    layer.panorama = asint(t_SurfaceProperties.Load(252));
    layer.on = layer.shader != CLOUD_SHADER_NONE;
    return layer;
}

// The cloud at `position` on the layer (metres), from the Clouds shader. The block of whatever
// material the caller is shading is kept.
CloudOutput CloudAt(CloudLayer layer, float2 position, float footprint, bool shadow)
{
    const uint saved = s_SurfaceBlock;
    s_SurfaceBlock = CLOUD_BLOCK_OFFSET;
    CloudInput input;
    input.position = position;
    input.time = SurfaceTime();
    input.footprint = footprint;
    input.shadow = shadow;
    // A volumetric shader (decision 0016), until the real-time passes march through it (K4b-2): its
    // density a little below the middle of its slab, drawn as the layer (a stand-in; the reference
    // path tracer goes through the volume itself).
    input.height = layer.thickness > 0.0 ? 0.35 * layer.thickness : 0.0;
    input.thickness = layer.thickness;
    CloudOutput o;
    o.density = 0.0;
    o.color = 1.0;
    RUN_CLOUD_SHADER(layer.shader, input, o);
    s_SurfaceBlock = saved;
    o.density = max(o.density, 0.0) * (layer.thickness > 0.0 ? 1.5 : 1.0);
    o.color = max(o.color, 0.0);
    return o;
}

// ---- Volumetric clouds (decision 0016; sky/CloudVolume.h) ----

// Whether the clouds fill a slab (a volumetric shader) rather than a flat layer.
bool CloudsVolumetric()
{
    const CloudLayer layer = LoadCloudLayer();
    return layer.on && layer.thickness > 0.0;
}

// How high `position` is in the slab, metres above its base, over a planet whose top is under
// `centre` (x, z: the camera's, so heights agree along every ray from round it): a point far off is
// lower than its y says, as the slab curves away.
float CloudHeightInSlab(CloudLayer layer, float3 position, float2 centre)
{
    const float2 away = position.xz - centre;
    return position.y + dot(away, away) * (0.5 / CLOUD_PLANET_RADIUS) - layer.altitude;
}

// The volumetric shader's density at `position` (CloudVolume.h: times CLOUD_EXTINCTION a metre),
// `footprint` metres the caller resolves; 0 outside the slab, thinning away with the distance from
// `centre` (CloudDistanceFade). The block of whatever material the caller is shading is kept.
float CloudDensityAt(CloudLayer layer, float3 position, float2 centre, float footprint, bool shadow)
{
    const float height = CloudHeightInSlab(layer, position, centre);
    if (!(height >= 0.0) || !(height <= layer.thickness))
        return 0.0;
    const float fade = CloudDistanceFade(length(position.xz - centre));
    if (!(fade > 0.0))
        return 0.0;
    const uint saved = s_SurfaceBlock;
    s_SurfaceBlock = CLOUD_BLOCK_OFFSET;
    CloudInput input;
    input.position = position.xz;
    input.time = SurfaceTime();
    input.footprint = footprint;
    input.shadow = shadow;
    input.height = height;
    input.thickness = layer.thickness;
    CloudOutput o;
    o.density = 0.0;
    o.color = 1.0;
    RUN_CLOUD_SHADER(layer.shader, input, o);
    s_SurfaceBlock = saved;
    return clamp(o.density, 0.0, CLOUD_DENSITY_MOST) * fade;
}

// The most density the shader allows anywhere in the slab's column over `position` (x, z), within
// `reach` metres round it (the column query, decision 0016: CloudInput.height -1): what lets the
// reference's tracking stride over clear sky. 0: clear sky there.
float CloudColumnBound(CloudLayer layer, float2 position, float reach)
{
    const uint saved = s_SurfaceBlock;
    s_SurfaceBlock = CLOUD_BLOCK_OFFSET;
    CloudInput input;
    input.position = position;
    input.time = SurfaceTime();
    input.footprint = reach;
    input.shadow = true;
    input.height = -1.0;
    input.thickness = layer.thickness;
    CloudOutput o;
    o.density = CLOUD_DENSITY_MOST;
    o.color = 1.0;
    RUN_CLOUD_SHADER(layer.shader, input, o);
    s_SurfaceBlock = saved;
    return clamp(o.density, 0.0, CLOUD_DENSITY_MOST);
}

// ---- The volumetric clouds' light in real time (K4b-2: the cloud panorama marches through them with
// it, sky/CloudPanorama.hlsl). The reference scatters the light hundreds of times for real; here a
// point's light is the sun's through the cloud towards it (a few growing steps) scattered by the
// droplets' phase function, plus weaker, wider, less dimmed copies standing in for the light
// scattered again and again (Wrenninge's octaves), plus the sky's. Tuned against the reference. ----

static const uint c_CloudSunSteps = 4;             // steps towards the sun: 50 m, tripling (2 km), then one to the top
static const float c_CloudSunFirstStep = 50.0;

// How much the cloud dims the sun's light on its way to `position`: the optical depth (the light
// times exp(-depth) gets there), through the slab towards `sunDir`.
float CloudSunDepth(CloudLayer layer, float3 position, float2 centre, float3 sunDir)
{
    float depth = 0.0;
    float t = 0.0;
    float stepLength = c_CloudSunFirstStep;
    [loop]
    for (uint i = 0; i < c_CloudSunSteps; ++i)
    {
        const float3 p = position + sunDir * (t + 0.5 * stepLength);
        if (CloudHeightInSlab(layer, p, centre) > layer.thickness)
            break;   // (out of the top)
        // (The first step with all the shape's detail: neighbouring puffs shade each other, what makes
        // a cumulus look lumpy rather than smooth; the far ones need only its big shapes.)
        depth += CloudDensityAt(layer, p, centre, stepLength, i > 0) * CLOUD_EXTINCTION * stepLength;
        t += stepLength;
        stepLength *= 3.0;
    }
    // Still inside (a deep slab, a low sun): the rest of the way to the top, the density at
    // CLOUD_SUN_FAR_SAMPLES points along it (a thick cloud's light depends on all of it above), and
    // at most CLOUD_SUN_FAR_DEPTH of it counted. One sample there, up to 20 km of the sun's way with
    // a low sun, either found another cloud (often one behind the camera), black, or missed it,
    // lit: hard-edged black blocks on sunlit clouds at sunset (2026-10-25: "the shadowing here
    // is definitely the most egregious issue"). The cap: light scattered round a cloud far off
    // still reaches into its shadow; the octaves' wider copies then light it, grey, not black.
    const float3 end = position + sunDir * t;
    const float rest = layer.thickness - CloudHeightInSlab(layer, end, centre);
    if (rest > 0.0 && sunDir.y > 0.0)
    {
        const float length = min(rest / max(sunDir.y, 0.05), 20000.0);
        const float part = length / float(CLOUD_SUN_FAR_SAMPLES);
        float far = 0.0;
        [unroll]
        for (int i = 0; i < CLOUD_SUN_FAR_SAMPLES; ++i)
            far += CloudDensityAt(layer, end + sunDir * ((float(i) + 0.5) * part), centre, part * 0.5, true) * CLOUD_EXTINCTION * part;
        depth += min(far, CLOUD_SUN_FAR_DEPTH);
    }
    return depth;
}

// The light the cloud at `position` sends back along -`dir` (`dir`: from the viewer), per unit of
// scattering (times the droplets' albedo and how much scatters there): the sun's (`sunDir` towards it,
// `sunIrradiance` as it arrives above the clouds) and the sky's (`skyLight`: its radiance, about even).
float3 CloudVolumeLight(CloudLayer layer, float3 position, float2 centre, float3 dir, float3 sunDir, float3 sunIrradiance, float3 skyLight)
{
    // The sky's light: dimmed by the cloud above (straight up to the top, one step: its density
    // halfway), CloudSkyShare.
    const float rest = max(layer.thickness - CloudHeightInSlab(layer, position, centre), 0.0);
    const float depthUp = rest > 0.0
        ? CloudDensityAt(layer, position + float3(0.0, 0.5 * rest, 0.0), centre, 0.25 * rest, true) * CLOUD_EXTINCTION * rest : 0.0;
    float3 light = skyLight * CloudSkyShare(depthUp);
    // (Clouds kilometres up see the sun a little after it has set for the ground: faded out by three
    // degrees below the horizon, not cut off.)
    sunIrradiance *= saturate((sunDir.y + 0.05) / 0.07);
    // The ground's light from below (CloudGroundLight), dimmed by the cloud under the point the same
    // way: what keeps a thick cloud's base grey rather than black (2026-10-25).
    const float below = max(CloudHeightInSlab(layer, position, centre), 0.0);
    const float depthDown = below > 0.0
        ? CloudDensityAt(layer, position - float3(0.0, 0.5 * below, 0.0), centre, 0.25 * below, true) * CLOUD_EXTINCTION * below : 0.0;
    light += CloudGroundLight(sunIrradiance, sunDir, skyLight) * CloudSkyShare(depthDown);
    if (any(sunIrradiance > 0.0) && sunDir.y > -0.05)
        light += sunIrradiance * CloudOctaves(CloudSunDepth(layer, position, centre, sunDir), dot(dir, sunDir));
    return light;
}

// The sky without clouds (SkyPass's), along `dir`; black before it is drawn.
float3 CloudClearSky(CloudLayer layer, float3 dir)
{
    if (layer.clearSky < 0)
        return 0.0;
    float2 uv = SkyDirectionToUv(dir);
    uv.y = clamp(uv.y, 0.5 / float(SKY_ENVIRONMENT_HEIGHT), 1.0 - 0.5 / float(SKY_ENVIRONMENT_HEIGHT));   // (no wrapping over the poles)
    return t_BindlessTextures[uint(layer.clearSky)].SampleLevel(s_MaterialSampler, uv, 0).rgb;
}

float CloudPhase(float g, float cosTheta)
{
    const float g2 = g * g;
    const float denominator = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (4.0 * 3.14159265 * denominator * sqrt(denominator));
}

// The light the cloud at `position` (`cloud`) sends back along -`dir`: the sun's (`sunDir` towards
// it, `sunIrradiance` as it reaches the ground) and the sky's.
float3 CloudLight(CloudLayer layer, float2 position, CloudOutput cloud, float3 dir, float3 sunDir, float3 sunIrradiance)
{
    // The sky's light: from straight up and from the horizon under the view, less inside thick cloud.
    const float2 level = length(dir.xz) > 1e-4 ? normalize(dir.xz) : float2(1.0, 0.0);
    const float3 ambient = 0.5 * (CloudClearSky(layer, float3(0.0, 1.0, 0.0)) + CloudClearSky(layer, float3(level.x, 0.02, level.y)));
    float3 light = ambient * lerp(1.0, 0.5, saturate(cloud.density * 0.5));
    if (any(sunIrradiance > 0.0) && sunDir.y > 0.0)
    {
        // Through half the layer towards the sun, slanted as the sun is low: four steps.
        const float slant = 0.5 * c_CloudThickness / max(sunDir.y, 0.08);
        float through = 0.0;
        [unroll]
        for (int i = 0; i < 4; ++i)
            through += CloudAt(layer, position + sunDir.xz * slant * ((float(i) + 0.5) / 4.0), slant * 0.25, true).density;
        const float depth = c_CloudLightDepth * (0.5 * cloud.density + through * 0.25) * slant / (0.5 * c_CloudThickness);
        // Scattering orders: each half as strong, its dimming a third, its lobe half as forward.
        const float cosTheta = dot(dir, sunDir);
        float orders = 0.0;
        float strength = 1.0;
        float dimming = 1.0;
        float forward = 0.6;
        [unroll]
        for (int k = 0; k < 4; ++k)
        {
            orders += strength * exp(-depth * dimming) * lerp(CloudPhase(forward, cosTheta), CloudPhase(-0.2, cosTheta), 0.25);
            strength *= 0.5;
            dimming *= 0.35;
            forward *= 0.5;
        }
        light += sunIrradiance * 4.0 * orders;
    }
    return light * cloud.color;
}

// The clouds along a ray from `origin` in `dir`: their light, and how much of what's behind still
// shows (1: clear). `pixelAngle`: radians a pixel spans (detail finer than the pixel is left out).
struct CloudsSeen
{
    float3 light;
    float clear;
};

// A flat layer of clouds (or a volumetric shader's flat stand-in) along `dir` from `origin`, worked
// out from its shader: what CloudsAlong draws without a panorama, and what the panorama draws for a
// flat shader (Clouds Simple).
CloudsSeen CloudsFlatAlong(CloudLayer layer, float3 origin, float3 dir, float pixelAngle, float3 sunDir, float3 sunIrradiance)
{
    CloudsSeen seen;
    seen.light = 0.0;
    seen.clear = 1.0;
    const float t = CloudLayerDistance(layer.altitude, origin, dir);
    if (!(t > 0.0))
        return seen;
    float fade = saturate(1.0 - t / c_CloudFadeDistance);
    fade *= fade;
    if (fade <= 0.0)
        return seen;
    const float2 position = (origin + dir * t).xz;
    // A pixel's width on the layer: wider seen at a slant (towards the horizon a pixel spans a long
    // way across it), so detail that would only shimmer there is left out.
    const CloudOutput cloud = CloudAt(layer, position, t * pixelAngle / max(abs(dir.y), 0.03), false);
    const float alpha = (1.0 - exp(-cloud.density * c_CloudOpacity)) * fade;
    if (!(alpha > 0.0))
        return seen;
    seen.light = CloudLight(layer, position, cloud, dir, sunDir, sunIrradiance) * alpha;
    seen.clear = 1.0 - alpha;
    return seen;
}

CloudsSeen CloudsAlong(float3 origin, float3 dir, float pixelAngle, float3 sunDir, float3 sunIrradiance)
{
    CloudsSeen seen;
    seen.light = 0.0;
    seen.clear = 1.0;
    const CloudLayer layer = LoadCloudLayer();
    if (!layer.on)
        return seen;
    // From the panorama the sky pass draws, a volumetric shader's or (in the real-time passes, which
    // don't compile the clouds' shaders) a flat one's; the reference and the sky pass work a flat
    // layer out themselves (CloudsFlatAlong).
#ifdef CLOUDS_FULL_SHADER
    if (layer.thickness > 0.0 && layer.panorama >= 0)
#else
    if (layer.panorama >= 0)
#endif
    {
        // Volumetric clouds (K4b-2): as the panorama has them from the camera, along `dir` (from
        // anywhere near it: a reflection off the sea sees the same clouds). None below the horizon.
        if (!(dir.y > 0.0))
            return seen;
        float2 uv = CloudPanoramaUv(dir);
        uv.y = clamp(uv.y, 0.5 / float(CLOUD_PANORAMA_HEIGHT), 1.0 - 0.5 / float(CLOUD_PANORAMA_HEIGHT));   // (no wrapping)
        const Texture2D<float4> map = t_BindlessTextures[uint(layer.panorama)];
        float4 panorama = map.SampleLevel(s_MaterialSampler, uv, 0);
        // Near straight up every column of the panorama meets in one point, each redrawn on frames of
        // its own (the wind moving the clouds in between): neighbours that differ showed as a thin wedge
        // pointing at the zenith (2026-11-04). There, the average round its ring blended in, all
        // of it straight up. (Eight more reads, only within c_PanoramaZenithCap of straight up.)
        if (dir.y > c_PanoramaZenithCap)
        {
            float4 ring = 0.0;
            [unroll]
            for (uint k = 0; k < 8u; ++k)
                ring += map.SampleLevel(s_MaterialSampler, float2((float(k) + 0.5) / 8.0, uv.y), 0);
            panorama = lerp(panorama, ring / 8.0, smoothstep(c_PanoramaZenithCap, 1.0, dir.y));
        }
        seen.light = max(panorama.rgb, 0.0);
        seen.clear = saturate(panorama.a);
        return seen;
    }
    return CloudsFlatAlong(layer, origin, dir, pixelAngle, sunDir, sunIrradiance);
}

// ---- A volumetric shader's high flat layer (K4b-4: the Clouds shader's Cirrus): thin cloud far
// above the slab, a layer as Clouds Simple's: asked with CloudInput.height -3 where it is (o.density:
// its altitude in metres above y = 0; 0, none) and with -2 how much is at a point of it (o.density, as
// a flat layer's: 1 hides most of the sky behind). Drawn behind the slab's clouds. ----

float CloudHighQuery(CloudLayer layer, float2 position, float footprint, float which)
{
    const uint saved = s_SurfaceBlock;
    s_SurfaceBlock = CLOUD_BLOCK_OFFSET;
    CloudInput input;
    input.position = position;
    input.time = SurfaceTime();
    input.footprint = footprint;
    input.shadow = false;
    input.height = which;
    input.thickness = layer.thickness;
    CloudOutput o;
    o.density = 0.0;
    o.color = 1.0;
    RUN_CLOUD_SHADER(layer.shader, input, o);
    s_SurfaceBlock = saved;
    return max(o.density, 0.0);
}

// The high layer's altitude (metres above y = 0), at least half a kilometre over the slab's top; 0:
// the shader has none.
float CloudHighAltitude(CloudLayer layer)
{
    if (!(layer.thickness > 0.0))
        return 0.0;
    const float altitude = CloudHighQuery(layer, 0.0, 0.0, -3.0);
    return altitude > 0.0 ? max(altitude, layer.altitude + layer.thickness + 500.0) : 0.0;
}

// The high layer along a ray from `origin` in `dir`: its light (the sun's through thin ice, forward
// scattering mostly; the sky's) and how much of what's behind it shows. `pixelAngle`: radians a
// pixel spans (finer detail left out).
CloudsSeen CloudHighAlong(CloudLayer layer, float3 origin, float3 dir, float pixelAngle, float3 sunDir, float3 sunIrradiance, float3 skyLight)
{
    CloudsSeen seen;
    seen.light = 0.0;
    seen.clear = 1.0;
    const float altitude = CloudHighAltitude(layer);
    if (!(altitude > 0.0) || origin.y >= altitude)
        return seen;
    const float t = CloudLayerDistance(altitude, origin, dir);
    if (!(t > 0.0))
        return seen;
    const float fade = CloudDistanceFade(t * 0.5);   // (a high layer is seen farther off: fades by 120 km)
    if (!(fade > 0.0))
        return seen;
    const float2 position = (origin + dir * t).xz;
    const float density = CloudHighQuery(layer, position, t * pixelAngle / max(abs(dir.y), 0.03), -2.0);
    const float alpha = (1.0 - exp(-density * c_CloudOpacity)) * fade;
    if (!(alpha > 0.0))
        return seen;
    // Thin ice: the sun's light scattered once, mostly forward (a bright halo near the sun), little
    // dimmed; the sky's light all round.
    float3 light = skyLight * 0.8;
    if (any(sunIrradiance > 0.0) && sunDir.y > -0.05)
        light += sunIrradiance * saturate((sunDir.y + 0.05) / 0.07) * lerp(CloudPhase(0.75, dot(dir, sunDir)), 1.0 / (4.0 * 3.14159265), 0.5) * 2.0;
    seen.light = light * alpha;
    seen.clear = 1.0 - alpha;
    return seen;
}

// Whether there are clouds at all (a pass can then look at the sky without them).
bool CloudsOn()
{
    return LoadCloudLayer().on;
}

// The sky seen along `dir` with the clouds in front of `behind` (the sky without clouds, and the
// sun's disc). Without clouds, `behind` as it is.
float3 SkyWithClouds(float3 origin, float3 dir, float pixelAngle, float3 behind, float3 sunDir, float3 sunIrradiance)
{
    const CloudsSeen seen = CloudsAlong(origin, dir, pixelAngle, sunDir, sunIrradiance);
    return behind * seen.clear + seen.light;
}

// The sky without clouds along `dir`, if there are clouds (for a pass that then adds them sharply).
float3 ClearSkyRadiance(float3 dir)
{
    return CloudClearSky(LoadCloudLayer(), dir);
}

// How much of the sun's light gets through the clouds to `position` (1: all), towards `sunDir`:
// from the shadow map when there is one (SkyPass draws the clouds' density over a square of the layer
// round the camera each frame), else from the shader itself.
// The caller multiplies the sun's light by it: shadows on the ground, in the fog, on everything. A
// thread asking again for the same point (the lighting asks the sun's light several times at a surface)
// gets the answer it had.
static float3 s_CloudShadowAt = float3(1e30, 1e30, 1e30);
static const float c_CloudCoverShadowDepth = 4.0;   // (a column the cover map has fully covered lets a fiftieth through)
static float s_CloudShadow = 1.0;

float CloudSunTransmittance(float3 position, float3 sunDir)
{
    const CloudLayer layer = LoadCloudLayer();
    if (!layer.on || !(layer.shadows > 0.0) || !(sunDir.y > 0.0))
        return 1.0;
    if (position.y >= layer.altitude)
        return 1.0;   // (above the clouds)
    const float t = CloudLayerDistance(layer.altitude, position, sunDir);   // (the same curved layer the camera sees)
    if (!(t > 0.0))
        return 1.0;
    if (all(position == s_CloudShadowAt))
        return s_CloudShadow;
    const float2 onLayer = position.xz + sunDir.xz * t;
    float density;
    const bool volumetricMap = layer.thickness > 0.0 && layer.panorama >= 0;   // (its map holds the depth through the slab: K4b-2)
    // Past the shadow map's edge (or without one): the clouds' shader asked here, once: the layer's
    // density, or a volumetric shader's in the middle of the slab along the sun's way through it.
    // (Not "no shadow" out there: distant sea under heavy cloud would catch the full sun, a bright
    // strip at the horizon with sharp ends: 2026-10-23.)
    float depthHere = 0.0;   // as exp(-depthHere) lets through
    float edge = 0.0;
    float2 uv = 0.0;
    if (layer.shadowMap >= 0 && layer.shadowSize > 0.0)
    {
        // The shadow map (drawn round the camera): one read, its last tenth blended into the shader's.
        uv = (onLayer - layer.shadowCenter) / layer.shadowSize + 0.5;
        const float2 inside = 0.5 - abs(uv - 0.5);
        edge = saturate(min(inside.x, inside.y) * 10.0);
    }
    if (edge > 0.0)
        depthHere = t_BindlessTextures[uint(layer.shadowMap)].SampleLevel(s_MaterialSampler, saturate(uv), 0).r * (volumetricMap ? 1.0 : c_CloudShadowDepth) * edge;
    if (edge < 1.0)
    {
        float direct;
        if (volumetricMap)
        {
#ifdef CLOUDS_FULL_SHADER
            const float slant = layer.thickness / max(sunDir.y, 0.08);
            const float3 middle = float3(onLayer.x, layer.altitude, onLayer.y) + sunDir * (0.5 * slant);
            direct = CloudDensityAt(layer, middle, position.xz, 0.25 * slant, true) * CLOUD_EXTINCTION * slant;
#else
            // (Without the volumetric shader compiled in: the cover map's cover there, its layers added
            // up, each fully covered column taken as nearly opaque; none without a cover map.)
            direct = CloudCoverReady() ? dot(CloudCoverRead(onLayer), 1.0) * c_CloudCoverShadowDepth : 0.0;
#endif
        }
        else
        {
#ifdef CLOUDS_FULL_SHADER
            direct = CloudAt(layer, onLayer, c_CloudShadowFootprint, true).density * c_CloudShadowDepth;
#else
            // (Without the clouds' shader compiled in: the shadow map's nearest edge, carried on.)
            direct = layer.shadowMap >= 0 ? t_BindlessTextures[uint(layer.shadowMap)].SampleLevel(s_MaterialSampler, saturate(uv), 0).r * c_CloudShadowDepth : 0.0;
#endif
        }
        depthHere += direct * (1.0 - edge);
    }
    density = depthHere;
    const float transmittance = lerp(1.0, exp(-density), layer.shadows);
    s_CloudShadowAt = position;
    s_CloudShadow = transmittance;
    return transmittance;
}

#endif // RAY_CLOUDS_HLSLI
