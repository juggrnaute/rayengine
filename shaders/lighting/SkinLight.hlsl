// RayEngine - skin in real time (the Skin shading model, decision 0027, step 2): for each pixel whose surface is skin,
// its diffuse light as it comes out after wandering under the surface. Runs after direct and bounce light, only in a
// scene that has skin, and only for skin's pixels; those passes light skin as a plain surface, and what they
// found for its reflection is kept, their diffuse light replaced by this.
//
// The light a pixel's skin gives back went in somewhere near. One such place is drawn each frame from Christensen and
// Burley's curve (SkinCurve.h) and found on the mesh by short rays: a disc of the curve is laid across the
// surface, a point drawn on it, and a ray sent through that point, along the normal and along two directions across it,
// so that folds, and an ear's far side, are found too. The places found are weighed by the chance of all the
// rays that could have found them, and one is kept (King, Kulla, Conty and Fajardo, "BSSRDF Importance Sampling", 2013;
// weighing them together: Veach and Guibas, 1995; keeping one of several in proportion: Talbot and others, 2005). All
// three rays are traced each frame, not one by chance: on a flat cheek only the first finds anything, and a cheek with
// two pixels in four black would be the noisier for it.
// That place then has its own light picked, its own shadow ray and its own bounce path, as any surface's.
//
// Its light is divided by the pixel's own colour, as the denoisers expect, so the skin's texture stays sharp.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/PathTracer.hlsli"
#include "lighting/BounceLight.hlsli"
#include "lighting/OwnLights.hlsli"
#include "SkinCurve.h"

// A point of a mesh as light sees it, its material left out: skin's diffuse light needs no more of where it went in.
struct SkinPoint
{
    float3 position;
    float3 flat;      // the triangle's normal, facing out
    float3 smooth;    // the vertex normals', facing out
    float  lift;      // how far the smooth surface lies above the triangle here (SurfaceHit.lift)
};

float3 SkinWorldNormal(GpuInstance instance, float3 n)
{
    // (The transform's cofactor, as GetSurfaceHit's.)
    const float3 c0 = float3(instance.transform[0][0], instance.transform[1][0], instance.transform[2][0]);
    const float3 c1 = float3(instance.transform[0][1], instance.transform[1][1], instance.transform[2][1]);
    const float3 c2 = float3(instance.transform[0][2], instance.transform[1][2], instance.transform[2][2]);
    const float3 x = cross(c1, c2);
    const float3 turned = mul(n, float3x3(x, cross(c2, c0), cross(c0, c1))) * (dot(x, c0) < 0.0 ? -1.0 : 1.0);
    return dot(turned, turned) > 0.0 ? normalize(turned) : 0.0;
}

// The point a ray met, or false: its surface isn't skin (an eye, teeth, a shirt).
bool SkinPointAt(uint instanceIndex, uint geometryInBlas, uint primitiveIndex, float2 bary2, out SkinPoint found)
{
    found = (SkinPoint)0;
    const GpuInstance instance = t_Instances[instanceIndex];
    const GeometryData geometry = LoadGeometryData(t_GeometryData, (instance.firstGeometryIndex + geometryInBlas) * c_SizeOfGeometryData);
    if (!SurfaceShaderSkin(t_SurfaceProperties.Load(SurfaceBlockOf(geometry.materialIndex))))
        return false;
    ByteAddressBuffer indexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.indexBufferIndex))];
    ByteAddressBuffer vertexBuffer = t_BindlessBuffers[NonUniformResourceIndex(uint(geometry.vertexBufferIndex))];
    const uint3 indices = indexBuffer.Load3(geometry.indexOffset + primitiveIndex * c_SizeOfTriangleIndices);
    const float3 bary = float3(1.0 - bary2.x - bary2.y, bary2);
    const float3 p0 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.x * c_SizeOfPosition)), 1.0));
    const float3 p1 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.y * c_SizeOfPosition)), 1.0));
    const float3 p2 = mul(instance.transform, float4(asfloat(vertexBuffer.Load3(geometry.positionOffset + indices.z * c_SizeOfPosition)), 1.0));
    found.position = p0 * bary.x + p1 * bary.y + p2 * bary.z;
    const float3 across = cross(p1 - p0, p2 - p0);
    if (!(dot(across, across) > 0.0))
        return false;
    found.flat = normalize(across);
    found.smooth = found.flat;
    if (geometry.normalOffset != c_InvalidOffset)
    {
        const float3 n0 = SkinWorldNormal(instance, Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.x * c_SizeOfNormal)));
        const float3 n1 = SkinWorldNormal(instance, Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.y * c_SizeOfNormal)));
        const float3 n2 = SkinWorldNormal(instance, Unpack_RGB8_SNORM(vertexBuffer.Load(geometry.normalOffset + indices.z * c_SizeOfNormal)));
        const float3 n = n0 * bary.x + n1 * bary.y + n2 * bary.z;
        if (dot(n, n) > 0.0)
            found.smooth = normalize(n);
        if (dot(found.flat, found.smooth) < 0.0)   // (the mesh's own normals say which way is out)
            found.flat = -found.flat;
        // (The shadow terminator, as GetSurfaceHit's: light grazing a low-poly cheek isn't cut off a triangle at a time.)
        const float3 lifted = -bary.x * min(0.0, dot(found.position - p0, n0)) * n0 - bary.y * min(0.0, dot(found.position - p1, n1)) * n1
            - bary.z * min(0.0, dot(found.position - p2, n2)) * n2;
        found.lift = clamp(dot(lifted, found.smooth), 0.0, 0.5 * sqrt(length(across)));
    }
    else if (determinant((float3x3)instance.transform) < 0.0)
        found.flat = found.smooth = -found.flat;
    return true;
}

// Where the light `skin` gives back this frame went in, as a surface to light: its diffuse colour what comes back to
// the pixel of light landing there. False: nowhere found.
bool SkinPlace(PathSurface skin, float3 distances, inout uint rng, out PathSurface place)
{
    place = PathEmptySurface();
    const float widest = max(distances.r, max(distances.g, distances.b));
    const float reach = SKIN_CURVE_REACH * widest;
    float3x3 axes;
    axes[0] = skin.geoNormal;
    axes[1] = normalize(abs(axes[0].y) < 0.9 ? cross(axes[0], float3(0, 1, 0)) : cross(axes[0], float3(1, 0, 0)));
    axes[2] = cross(axes[0], axes[1]);

    float total = 0.0, kept = 0.0;
    float3 share = 0.0;
    SkinPoint chosen = (SkinPoint)0;
    [loop]
    for (uint a = 0; a < 3u; ++a)
    {
        const float colour = LightTreeRandom(rng) * 3.0;
        const float which = LightTreeRandom(rng);
        const float r = SkinCurveDraw(colour < 1.0 ? distances.r : colour < 2.0 ? distances.g : distances.b, which, LightTreeRandom(rng));
        const float turn = 6.28318531 * LightTreeRandom(rng);
        if (r >= reach)
            continue;
        const float halfLength = sqrt(reach * reach - r * r);
        const float3 side = axes[(a + 1u) % 3u] * (r * cos(turn)) + axes[(a + 2u) % 3u] * (r * sin(turn));
        RayDesc ray;
        ray.Origin = skin.worldPos + side + axes[a] * halfLength;
        ray.Direction = -axes[a];
        ray.TMin = 0.0;
        ray.TMax = 2.0 * halfLength;
        // (Every surface along it is looked at, none ends it: solid ones are asked about as see-through ones are.)
        RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
        query.TraceRayInline(t_SceneBVH, RAY_FLAG_NONE, 0xFF, ray);
        while (query.Proceed())
        {
            if (query.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
                continue;
            SkinPoint met;
            if (!SkinPointAt(query.CandidateInstanceID(), query.CandidateGeometryIndex(), query.CandidatePrimitiveIndex(),
                    query.CandidateTriangleBarycentrics(), met))
                continue;
            const float3 off = met.position - skin.worldPos;
            const float along = length(off);
            // The chance, per square metre there, of all three rays finding it, each colour's distance as likely.
            float chance = 0.0;
            for (uint b = 0; b < 3u; ++b)
            {
                const float height = dot(off, axes[b]);
                const float around = sqrt(max(along * along - height * height, 0.0));
                chance += abs(dot(met.flat, axes[b])) * (SkinCurve(around, distances.r) + SkinCurve(around, distances.g)
                    + SkinCurve(around, distances.b)) / 3.0;
            }
            if (!(chance > 0.0))
                continue;
            const float3 back = float3(SkinCurve(along, distances.r), SkinCurve(along, distances.g), SkinCurve(along, distances.b)) / chance;
            const float weight = max(back.r, max(back.g, back.b));
            total += weight;
            if (LightTreeRandom(rng) * total < weight)
            {
                kept = weight;
                share = back;
                chosen = met;
            }
        }
    }
    if (!(kept > 0.0))
        return false;
    place.worldPos = chosen.position;
    place.viewDepth = skin.viewDepth;
    const bool follows = dot(chosen.flat, chosen.smooth) > 0.26;
    place.geoNormal = follows ? chosen.smooth : chosen.flat;
    place.lift = follows ? chosen.lift : 0.0;
    place.normal = place.geoNormal;
    place.viewDir = place.geoNormal;
    place.material.diffuseAlbedo = skin.material.diffuseAlbedo * share * (total / kept);
    return true;
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    float3 distances;
    if (!UnpackSkin(u_GBufferSpecular[pixel].rgb, distances))
        return;
    const PathSurface skin = PathGetGBufferSurface(pixel, false);
    if (!PathIsSurfaceValid(skin))
        return;

    uint rng = OwnLightsSeed(pixel, g_Const.frameIndex, 7u);
    PathSurface place;
    float3 light = 0.0;
    if (SkinPlace(skin, distances, rng, place))
    {
        // Direct light there: a light picked for it, and one shadow ray (OwnLights.hlsli, DirectShade.hlsl).
        OwnCandidates candidates = OwnCandidatesFromSettings();
        candidates.rays = 0;   // (nothing there reflects sharply)
        const OwnLightsChoice choice = OwnLightsChoose(pixel, place, candidates, 8u);
        if (choice.valid)
        {
            const float3 L = normalize(choice.sample.position - place.worldPos);
            float3 diffuse, shine;
            EvaluateBrdfTimesCosSplit(place, L, diffuse, shine);
            if (any(diffuse > 0.0))
                light += diffuse * SurfaceTransmittance(place, choice.sample.position) * choice.sample.radiance
                    / choice.sample.solidAnglePdf * choice.inverseChance;
        }
        // And bounce light: a path from there.
        if (g_Const.enableIndirect != 0)
        {
            PathRandomContext rand;
            rand.initialRandomSamplerState = RandomStart(pixel, g_Const.frameIndex, 111u);
            rand.replayRandomSamplerState = RandomStart(pixel, g_Const.frameIndex, 112u);
            PathBounceState state = EmptyPathBounceState();
            state.pathType = PATH_TYPE_NEW;
            s_PtPixel = pixel;
            s_PtPathIndex = 0;
            OwnPathContext ctx = OwnPathStart(place, g_Const.own.pathMaxDepth);
            PathTraceBounce<OwnPathContext, PathRandomContext, PathBounce>(ctx, rand, state);
            float3 diffuse, shine;
            SplitReflectedLight(place, ctx.firstDirection, SanitizeRadiance(ctx.light), diffuse, shine);
            light += diffuse;
        }
    }
    float3 diffFactor, specFactor;
    GetMaterialFactors(skin, diffFactor, specFactor);
    u_DiffuseLighting[pixel] = float4(SanitizeRadiance(light / diffFactor), u_DiffuseLighting[pixel].w);
}
