// RayEngine - Point and Spot lights (lights and sky L2): small spheres of light, in the light list
// beside the emissive triangles (LightingParameters.h's TriangleLight, marked by its pad0), sampled
// by the direct light pass and PT, the fog and the reference. Shared by the C++ side (and its tests) and the
// shaders. They aren't geometry: real time only samples them directly; the reference also tests
// its rays against their spheres (IntersectSphereLight).
//
// Relative units (decision 0005): Intensity is what a surface facing the light, 1 m away, receives
// (falling off with the square of the distance), on the sun's and the emissive materials' scale.
// A Spot Light is a Point Light whose light stays within a cone along its axis, fading from the
// inner angle to the outer.
//
// The record, in a TriangleLight: base = the sphere's centre; pad0 = LIGHT_TYPE_SPHERE;
// edge1 = the spot's axis (where it shines); pad1 = the radius (float bits); edge2.x and .y = the
// cosines of the outer and inner half-angles (-2 for a point light: all round); radiance = the
// sphere's (Intensity / (pi radius^2), so its light at a distance adds up to Intensity / d^2);
// pad3 = its power for the power table (float bits; LightPower.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LOCAL_LIGHTS_H
#define RAY_LOCAL_LIGHTS_H

#ifdef __cplusplus
#include <cstdint>
#endif
#include "LightingParameters.h"

#define LIGHT_TYPE_TRIANGLE 0u
#define LIGHT_TYPE_SUN 1u       // the light from far away (SUN_LIGHT_INDEX), never in the list
#define LIGHT_TYPE_SPHERE 2u    // a Point or Spot Light
#define LIGHT_TYPE_ENVIRONMENT 3u   // the sky as a light (ENVIRONMENT_LIGHT_INDEX), never in the list

#ifdef __cplusplus
#include <cmath>
#include <cstring>
namespace ray::shader
{
// A light's record. `axis`: where a spot shines (any length); `spotAngle`, `innerAngle`: full cone
// angles in degrees (spotAngle >= 180: a point light). Radius at least a millimetre.
inline TriangleLight MakeSphereLight(float3 position, float3 colour, float intensity, float radius,
    float3 axis = float3(0.f, 0.f, -1.f), float spotAngle = 360.f, float innerAngle = 360.f)
{
    TriangleLight light = {};
    if (!(intensity > 0.f))
        return light;
    const float r = radius < 0.001f ? 0.001f : radius;
    const float pi = 3.14159265f;
    light.base = position;
    light.pad0 = LIGHT_TYPE_SPHERE;
    const float len = length(axis);
    light.edge1 = len > 0.f ? axis / len : float3(0.f, 0.f, -1.f);
    std::memcpy(&light.pad1, &r, sizeof(float));
    const bool spot = spotAngle < 180.f;
    const float outer = spot ? std::cos(0.5f * spotAngle * pi / 180.f) : -2.f;
    const float innerDegrees = innerAngle < spotAngle ? innerAngle : spotAngle;
    const float inner = spot ? std::cos(0.5f * innerDegrees * pi / 180.f) : -2.f;
    light.edge2 = float3(outer, inner, 0.f);
    light.radiance = colour * (intensity / (pi * r * r));
    // Power on the triangles' scale (LightPower: luminance x area, a two-sided emitter's flux over
    // 2 pi): the intensity's luminance times the solid angle it fills, over 2 pi.
    const float luminance = intensity * (colour.x * 0.2126f + colour.y * 0.7152f + colour.z * 0.0722f);
    const float power = luminance * (spot ? (1.f - outer) : 2.f);
    std::memcpy(&light.pad3, &power, sizeof(float));
    return light;
}
} // namespace ray::shader
#else

// A sphere light's record written on the graphics card, as MakeSphereLight's (glowing particles, P2b; a Volume's glow, decision
// 0025): `intensity` rgb, all round.
TriangleLight GlowSphereLight(float3 centre, float3 intensity, float radius)
{
    TriangleLight light;
    radius = max(radius, 0.001);
    light.base = centre;
    light.pad0 = LIGHT_TYPE_SPHERE;
    light.edge1 = float3(0.0, 0.0, -1.0);
    light.pad1 = asuint(radius);
    light.edge2 = float3(-2.0, -2.0, 0.0);   // (a point light: no cone)
    light.pad2 = 0u;
    const bool bad = any(isnan(intensity)) || any(isinf(intensity)) || any(isnan(centre)) || any(isinf(centre));
    intensity = bad ? 0.0 : max(intensity, 0.0);
    light.radiance = intensity / (3.14159265 * radius * radius);
    light.pad3 = asuint(dot(intensity, float3(0.2126, 0.7152, 0.0722)) * 2.0);   // (its power, on the triangles' scale)
    return light;
}

// How much of a spot's light goes towards a direction from it with cosine `cosAngle` to its axis.
float SpotFactor(float cosAngle, float cosOuter, float cosInner)
{
    if (cosInner > cosOuter)
        return smoothstep(cosOuter, cosInner, cosAngle);
    return cosAngle >= cosOuter ? 1.0 : 0.0;
}

// A point of a sphere light seen from `from`: drawn evenly over the solid angle the sphere fills
// (its visible cap), with the light it sends towards `from`. From inside the sphere (a light pushed
// into a wall), the sphere is all around: a direction drawn evenly over every way, to the point of
// the sphere it meets, so a surface there is lit from everywhere above it (very brightly, as it
// would be). solidAnglePdf 0: no sample (outside a spot's cone).
struct SphereLightSample
{
    float3 position;
    float3 normal;
    float3 radiance;
    float  solidAnglePdf;
};

// What the fog at `from` receives from a Point or Spot light (its irradiance there): the fog sees
// each one as a point at its centre, its light falling off with distance squared but never closer
// than its Radius (as games light fog: 1 / max(d^2, r^2)). Lit by the sphere itself, the fog shows
// the sphere as a glowing ball the size of the Radius, which nothing else draws (2026-10-14,
// in the reference and real time alike); a bigger Radius softens surfaces' shadows and highlights
// without growing a ball in the fog. Far from the light it's the same light as the sphere's; the
// fog's shafts are sharp-edged, from the centre.
float3 SphereLightFogIrradiance(TriangleLight light, float3 from)
{
    const float radius = asfloat(light.pad1);
    const float3 fromCentre = from - light.base;
    const float d2 = dot(fromCentre, fromCentre);
    const float spot = d2 > 1e-12 ? SpotFactor(dot(light.edge1, fromCentre * rsqrt(d2)), light.edge2.x, light.edge2.y) : 1.0;
    // (radiance x pi r^2 is the Intensity: what a surface facing it receives at 1 m.)
    return light.radiance * (3.14159265 * radius * radius) * spot / max(d2, radius * radius);
}

SphereLightSample SampleSphereLight(TriangleLight light, float3 from, float2 u)
{
    SphereLightSample s = (SphereLightSample)0;
    const float radius = asfloat(light.pad1);
    const float3 toCentre = light.base - from;
    const float d2 = dot(toCentre, toCentre);
    if (d2 <= radius * radius * 1.0001)
    {
        // Inside: every direction, evenly (pdf 1 / 4 pi), to where it leaves the sphere.
        const float z = 1.0 - 2.0 * u.x;
        const float ring = sqrt(max(1.0 - z * z, 0.0));
        const float angle = 6.28318531 * u.y;
        const float3 dir = float3(ring * cos(angle), ring * sin(angle), z);
        const float3 fromCentre = -toCentre;
        const float b = dot(fromCentre, dir);
        const float along = -b + sqrt(max(b * b - (d2 - radius * radius), 0.0));
        // (A spot's cone, judged from the centre towards `from`; right at the centre, full.)
        const float spotInside = d2 > 1e-12 ? SpotFactor(dot(light.edge1, fromCentre * rsqrt(d2)), light.edge2.x, light.edge2.y) : 1.0;
        if (!(spotInside > 0.0))
            return s;
        s.position = from + dir * max(along, 1e-4);
        s.normal = -dir;   // (the sphere's inside, facing `from`)
        s.radiance = light.radiance * spotInside;
        s.solidAnglePdf = 1.0 / 12.5663706;
        return s;
    }
    const float d = sqrt(d2);
    const float3 w = toCentre / d;
    const float spot = SpotFactor(dot(light.edge1, -w), light.edge2.x, light.edge2.y);
    if (!(spot > 0.0))
        return s;
    // The cap: cos of its half-angle; 1 - cos without cancellation (small, far lights).
    const float sin2Max = radius * radius / d2;
    const float cosMax = sqrt(max(1.0 - sin2Max, 0.0));
    const float oneMinusCosMax = sin2Max / (1.0 + cosMax);
    const float cosTheta = 1.0 - u.x * oneMinusCosMax;
    const float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    const float phi = 6.28318531 * u.y;
    const float3 helper = abs(w.y) < 0.999 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 t = normalize(cross(helper, w));
    const float3 b = cross(w, t);
    const float3 dir = normalize(w * cosTheta + (t * cos(phi) + b * sin(phi)) * sinTheta);
    // Where that direction meets the sphere (the near side).
    const float along = d * cosTheta - sqrt(max(radius * radius - d2 * sinTheta * sinTheta, 0.0));
    s.position = from + dir * along;
    s.normal = normalize(s.position - light.base);
    s.radiance = light.radiance * spot;
    s.solidAnglePdf = 1.0 / (6.28318531 * oneMinusCosMax);
    return s;
}

// The chance per solid angle that SampleSphereLight, from `from`, gives a direction towards the
// sphere (the same for every such direction: even over the cap, or over every way from inside).
float SphereLightSolidAnglePdf(TriangleLight light, float3 from)
{
    const float radius = asfloat(light.pad1);
    const float3 toCentre = light.base - from;
    const float d2 = dot(toCentre, toCentre);
    if (d2 <= radius * radius * 1.0001)
        return 1.0 / 12.5663706;
    const float sin2Max = radius * radius / d2;
    const float oneMinusCosMax = sin2Max / (1.0 + sqrt(max(1.0 - sin2Max, 0.0)));
    return 1.0 / (6.28318531 * oneMinusCosMax);
}

// The light a sphere light sends towards `from` (its radiance, times a spot's cone there).
float3 SphereLightRadianceTowards(TriangleLight light, float3 from)
{
    const float3 fromCentre = from - light.base;
    const float d2 = dot(fromCentre, fromCentre);
    const float spot = d2 > 1e-12 ? SpotFactor(dot(light.edge1, fromCentre * rsqrt(d2)), light.edge2.x, light.edge2.y) : 1.0;
    return light.radiance * spot;
}

// Where a ray meets a sphere light first (from inside, as SampleSphereLight counts inside: where
// it leaves), before `maxT`. (The distance from the centre to the ray, squared, worked out
// directly: the textbook b^2 - c loses a small, far sphere's edge to rounding.)
bool IntersectSphereLight(TriangleLight light, float3 origin, float3 dir, float maxT, out float t)
{
    t = 0.0;
    const float radius = asfloat(light.pad1);
    const float3 oc = origin - light.base;
    const float b = dot(oc, dir);
    const float3 closest = oc - b * dir;
    const float h = radius * radius - dot(closest, closest);
    if (h < 0.0)
        return false;
    const float root = sqrt(h);
    const bool inside = dot(oc, oc) <= radius * radius * 1.0001;
    t = inside ? -b + root : -b - root;
    return t > 0.0 && t < maxT;
}
#endif

#endif // RAY_LOCAL_LIGHTS_H
