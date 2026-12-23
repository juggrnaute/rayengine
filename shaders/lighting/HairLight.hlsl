// RayEngine - hair in real time (the Hair shading model, decision 0029, step 2): for each pixel whose surface is a strand, its
// light as a strand scatters it, and as the strands behind and beside it do. Runs after direct and bounce light, only in a
// scene that has hair, and only for hair's pixels: those passes light a strand as a plain surface, and this
// replaces what they found.
//
// A path goes from strand to strand, as in the Reference (pathtrace/ReferenceHair.hlsli): at each, one light picked and one
// shadow ray, and a way on drawn as the strand scatters. It ends at the sky, at something that isn't hair (lit as any surface
// bounce light meets, with the bounces that are left), or by chance once little light is left in it: after a few strands
// in dark hair, more in fair hair (measured on a full head, 2026-12-23: brown hair has all its light after 6, blond 93% after 12 and
// all of it after 20).
// The strands after the first take the first's colour and roughness, not their own: they're the same head's, and no
// material is asked. Only where they are and which way they run is read.
//
// The denoisers get the first strand's white highlight as reflected light, and all the rest as diffuse, divided by the hair's colour.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/PathTracer.hlsli"
#include "lighting/BounceLight.hlsli"
#include "HairStrands.hlsli"

static const uint c_HairMeetings = 20;      // strands a path meets at most
static const uint c_HairMeetingsFew = 4;    // (a measurement: LIGHTING_TEST2_HAIR_FEW)

// The strand a ray met: which way it runs, its axis and radius. False: it isn't hair.
bool HairStrandAt(PathRayPayload met, float3 rayDir, out float3 along, out float3 middle, out float radius)
{
    along = middle = 0.0;
    radius = 0.0;
    const GpuInstance instance = t_Instances[met.instanceID];
    const GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + met.geometryIndex) * c_SizeOfGeometryData);
    if (!SurfaceShaderHair(t_SurfaceProperties.Load(SurfaceBlockOf(geometry.materialIndex))))
        return false;
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + met.primitiveIndex * c_SizeOfTriangleIndices);
    const float3 bary = float3(1.0 - met.barycentrics.x - met.barycentrics.y, met.barycentrics);
    const float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    const float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    const float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));
    float3 way = p1 - p0;
    if (geometry.tangentOffset != c_InvalidOffset)
    {
        const float3 t = Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.x * c_SizeOfNormal)).xyz * bary.x
            + Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.y * c_SizeOfNormal)).xyz * bary.y
            + Unpack_RGBA8_SNORM(vertexBuffer.Load(geometry.tangentOffset + indices.z * c_SizeOfNormal)).xyz * bary.z;
        way = mul(instance.transform, float4(t, 0.0));
    }
    along = dot(way, way) > 1e-20 ? normalize(way) : float3(0, 1, 0);
    radius = HairTubeRadius(p0, p1, p2, along);
    // (The tube's flat side is half its corners' distance from the axis. Its triangles are wound to face out.)
    float3 out3 = cross(p1 - p0, p2 - p0) * (determinant((float3x3)instance.transform) < 0.0 ? -1.0 : 1.0);
    out3 = dot(out3, out3) > 0.0 ? normalize(out3) : -rayDir;
    middle = p0 * bary.x + p1 * bary.y + p2 * bary.z - out3 * (0.5 * radius);
    return true;
}

// One light's light the strand sends on towards the path: the sun, or one of the others by power (as SampleLightsAtVertex).
// `glance`: the part of it off the strand's outside.
float3 LightsAtHair(HairHit h, inout RandomState rng, out float3 glance)
{
    glance = 0.0;
    const uint count = g_Const.own.localLightCount;
    const float sunChance = SunNeeChance();
    const float pick = RandomNext(rng);
    const float2 uv = float2(RandomNext(rng), RandomNext(rng));
    if (count == 0 && sunChance == 0.0)
        return 0.0;
    uint index = SUN_LIGHT_INDEX;
    float picked = sunChance;
    if (pick >= sunChance)
    {
        const LightPick local = PickLocalLight(min((pick - sunChance) / (1.0 - sunChance), 0.99999994));
        index = local.index;
        picked = (1.0 - sunChance) * local.probability;
        if (!(picked > 0.0))
            return 0.0;
    }
    PathSurface at = PathEmptySurface();   // (a light is sampled from a place; its facing isn't asked)
    at.worldPos = h.middle;
    const PathLightSample ls = PathSampleListedLight(PathLoadLightInfo(index, false), at, uv);
    if (!(ls.solidAnglePdf > 0.0) || all(ls.radiance <= 0.0))
        return 0.0;
    const float3 dir = normalize(ls.position - h.middle);
    const float3 local = HairToStrand(h, dir);
    float chance;
    const float3 sent = HairScattered(h.strand, h.meeting, local, chance);
    if (all(sent <= 0.0))
        return 0.0;
    const float3 arriving = TraceLightTransmittance(HairLeave(h, dir), ls.position, false) * ls.radiance
        * (PathGetMISWeightForNEE(index, ls, dir, ls.solidAnglePdf, chance) / (picked * ls.solidAnglePdf));
    glance = HairGlance(h.strand, h.meeting, local) * arriving;
    return sent * arriving;
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    float3 along;
    float radius, around, tilt;
    if (!UnpackHair(u_GBufferSpecular[pixel].rgb, along, radius, around, tilt))
        return;
    const PathSurface seen = PathGetGBufferSurface(pixel, false);
    if (!PathIsSurfaceValid(seen))
        return;

    PathRandomContext rand;
    rand.initialRandomSamplerState = RandomStart(pixel, g_Const.frameIndex, 121u);
    rand.replayRandomSamplerState = RandomStart(pixel, g_Const.frameIndex, 122u);
    const HairStrand strand = MakeHairStrand(HairColour(seen.material.diffuseAlbedo, seen.material.specularF0),
        seen.material.roughness, around, tilt);
    HairHit h = MeetHairAt(strand, along, seen.worldPos, radius, -seen.viewDir, RandomNext(rand.initialRandomSamplerState));

    const uint most = (g_Const.testFlags2 & LIGHTING_TEST2_HAIR_FEW) != 0 ? c_HairMeetingsFew : c_HairMeetings;
    float3 light = 0.0;           // all of it
    float3 shine = 0.0;           // of it, the first strand's white highlight
    float3 throughput = 1.0;
    float3 firstGlance = 0.0;     // how much of what the path brings back glanced off the first strand
    float firstFar = DENOISER_HALF_MAX;
    [loop]
    for (uint met = 0; met < most; ++met)
    {
        float3 glance;
        const float3 direct = throughput * LightsAtHair(h, rand.initialRandomSamplerState, glance);
        light += direct;
        shine += met == 0 ? glance : direct * firstGlance;

        const float4 u = float4(RandomNext(rand.initialRandomSamplerState), RandomNext(rand.initialRandomSamplerState),
            RandomNext(rand.initialRandomSamplerState), RandomNext(rand.initialRandomSamplerState));
        const float3 to = HairDraw(h.strand, h.meeting, u);
        float chance;
        const float3 sent = HairScattered(h.strand, h.meeting, to, chance);
        if (!(chance > 0.0) || !all(isfinite(sent)))
            break;
        throughput *= sent / chance;
        if (met == 0)
            firstGlance = saturate(HairGlance(h.strand, h.meeting, to) / max(sent, 1e-12));
        else
        {
            const float keep = clamp(max(throughput.r, max(throughput.g, throughput.b)), 0.05, 1.0);
            if (RandomNext(rand.initialRandomSamplerState) >= keep)
                break;
            throughput /= keep;
        }

        RayDesc ray;
        ray.Direction = normalize(HairToWorld(h, to));
        ray.Origin = HairLeave(h, ray.Direction);
        ray.TMin = 0.0;
        ray.TMax = 1.0e30;
        const PathRayPayload payload = TraceBounceRay(ray, true);
        if (met == 0 && PathIsValidHit(payload))
            firstFar = payload.hitT;
        if (!PathIsValidHit(payload))
        {
            const float3 sky = throughput * SkyEnvironmentRadiance(ray.Direction) * payload.transmittance;
            light += sky;
            shine += sky * firstGlance;
            break;
        }
        float3 middle;
        if (HairStrandAt(payload, ray.Direction, along, middle, radius))
        {
            throughput *= payload.transmittance;
            h = MeetHairAt(strand, along, middle, radius, ray.Direction, RandomNext(rand.initialRandomSamplerState));
            continue;
        }

        // Something else: what it gives off, and the light it reflects, as bounce light's second meeting.
        const PathSurface surface = SurfaceFromHit(payload, ray);
        float3 brought = 0.0;
        if (any(surface.emissive > 0.0))
        {
            PathSurface from = PathEmptySurface();
            from.worldPos = h.middle;
            PathBounce bounce;
            BounceClear(bounce);
            bounce.outDirection = ray.Direction;
            bounce.outPdf = chance;
            brought = EmissionAtHit(payload, surface) * EmissiveHitMisWeight(payload, from, bounce);
        }
        if (g_Const.enableIndirect != 0)
        {
            OwnPathContext ctx = OwnPathStart(surface, g_Const.own.pathMaxDepth);
            ctx.bounceDepth = 3;   // (past the depth whose light the direct light pass counts)
            SampleLightsAtVertex(ctx, surface, rand.initialRandomSamplerState);
            PathBounceState state = EmptyPathBounceState();
            state.pathType = PATH_TYPE_NEW;
            s_PtPixel = pixel;
            s_PtPathIndex = 0;
            PathTraceBounce<OwnPathContext, PathRandomContext, PathBounce>(ctx, rand, state);
            brought += ctx.light;
        }
        brought = throughput * SanitizeRadiance(brought);
        light += brought;
        shine += brought * firstGlance;
        break;
    }

    float3 diffFactor, specFactor;
    GetMaterialFactors(seen, diffFactor, specFactor);
    shine = min(SanitizeRadiance(shine), SanitizeRadiance(light));
    u_DiffuseLighting[pixel] = float4(SanitizeRadiance((SanitizeRadiance(light) - shine) / diffFactor), min(firstFar, DENOISER_HALF_MAX));
    u_SpecularLighting[pixel] = float4(SanitizeRadiance(shine / specFactor), min(firstFar, DENOISER_HALF_MAX));
}
