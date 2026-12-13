// RayEngine - parallax occlusion mapping (shaders/surface/Parallax.h): the march finds where a
// ray meets a height field, against height fields whose answer is known.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "surface/Parallax.h"

using namespace ray::shader;

namespace
{
    // A flat floor at `level` (0 deepest, 1 the surface).
    struct Flat
    {
        float level;
        float Height(float2) const { return level; }
    };

    // A step: the surface (1) left of u = 0.5, a pit (0) right of it.
    struct Step
    {
        float Height(float2 uv) const { return uv.x < 0.5f ? 1.f : 0.f; }
    };

    float3 Normalized(float3 v) { return v / length(v); }
}

TEST_CASE("Parallax: a flat floor below the surface is met where the ray reaches its depth")
{
    // Looking 45 degrees down towards -U (the viewer on the +U side): every metre down moves the point a
    // metre further along -U.
    const float3 view = Normalized(float3(1.f, 0.f, 1.f));
    const float depthUv = 0.1f;   // the deepest is 0.1 in texture units
    const float2 at = ParallaxMarch(Flat{ 0.5f }, float2(0.5f, 0.5f), view, depthUv);
    // The floor is half the depth down: 0.05 of depth at 45 degrees is 0.05 across, away from the viewer.
    CHECK(at.x == doctest::Approx(0.45f).epsilon(1e-3));
    CHECK(at.y == doctest::Approx(0.5f));
}

TEST_CASE("Parallax: the image's top is towards -V, so a viewer above the image's top sees the point move down it")
{
    const float3 view = Normalized(float3(0.f, 1.f, 1.f));   // the viewer towards the image's top
    const float2 at = ParallaxMarch(Flat{ 0.f }, float2(0.5f, 0.5f), view, 0.1f);
    CHECK(at.x == doctest::Approx(0.5f));
    CHECK(at.y == doctest::Approx(0.6f).epsilon(1e-3));   // (+V: down the image, away from the viewer)
}

TEST_CASE("Parallax: nothing moves looking straight down, with a white map, or with no depth")
{
    CHECK(ParallaxMarch(Flat{ 0.f }, float2(0.3f, 0.7f), float3(0.f, 0.f, 1.f), 0.1f).x == doctest::Approx(0.3f));
    const float2 white = ParallaxMarch(Flat{ 1.f }, float2(0.3f, 0.7f), Normalized(float3(1.f, 0.f, 1.f)), 0.1f);
    CHECK(white.x == doctest::Approx(0.3f));
    CHECK(ParallaxMarch(Flat{ 0.f }, float2(0.3f, 0.7f), Normalized(float3(1.f, 0.f, 1.f)), 0.f).x == doctest::Approx(0.3f));
    // From below the surface (a back face): left alone.
    CHECK(ParallaxMarch(Flat{ 0.f }, float2(0.3f, 0.7f), Normalized(float3(1.f, 0.f, -1.f)), 0.1f).x == doctest::Approx(0.3f));
}

TEST_CASE("Parallax: a wall in the way stops the ray at it")
{
    // Starting in the pit, looking towards +U's viewer... the ray goes towards -U and meets the
    // surface's edge at u = 0.5 before reaching the pit's floor.
    const float3 view = Normalized(float3(1.f, 0.f, 1.f));
    const float2 at = ParallaxMarch(Step{}, float2(0.55f, 0.5f), view, 0.1f);
    CHECK(at.x >= 0.49f);
    CHECK(at.x <= 0.55f);
}

TEST_CASE("Parallax: along the surface the shift stays bounded")
{
    const float3 view = Normalized(float3(1.f, 0.f, 0.01f));
    const float2 at = ParallaxMarch(Flat{ 0.f }, float2(0.5f, 0.5f), view, 0.1f);
    CHECK(std::fabs(at.x - 0.5f) <= 0.1f * 8.f + 1e-4f);
}

TEST_CASE("Parallax: a slope seen at a low angle is met where it really is, not a step away (no terraces)")
{
    // A ramp down to the right: height falls from 1 at u = 0.4 to 0 at u = 0.6.
    struct Ramp
    {
        float Height(float2 uv) const { const float h = (0.6f - uv.x) / 0.2f; return h < 0.f ? 0.f : h > 1.f ? 1.f : h; }
    };
    // A low view (about 10 degrees above the surface) towards +U's viewer: the exact crossing, worked
    // out by fine stepping, against the march's.
    const float3 view = Normalized(float3(1.f, 0.f, 0.18f));
    const float depthUv = 0.05f;
    for (float u0 = 0.62f; u0 < 0.80f; u0 += 0.013f)
    {
        const float2 at = ParallaxMarch(Ramp{}, float2(u0, 0.5f), view, depthUv);
        // Exact: walk the ray in tiny steps until it's under the ramp.
        const float slope = depthUv / (view.z < 0.125f ? 0.125f : view.z);   // shift per unit of depth
        float d = 0.f, u = u0;
        while (d < 1.f && d < 1.f - Ramp{}.Height(float2(u, 0.5f)))
        {
            d += 1e-4f;
            u = u0 - view.x * slope * d;
        }
        CHECK(std::fabs(at.x - u) < 2e-4f);
    }
}
