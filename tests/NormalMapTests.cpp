// RayEngine - a normal map's direction from its colour (shaders/surface/NormalMap.h).
// Copyright (c) 2026 RayEngine contributors.

#include <cmath>
#include <doctest/doctest.h>
#include "surface/NormalMap.h"

using namespace ray::shader;

TEST_CASE("A normal map with no blue gets the z its red and green leave")
{
    // Flat, and tilted: as a map with all three channels stores them, and with red and green alone.
    for (const float2 xy : { float2(0.f, 0.f), float2(0.08f, -0.05f), float2(0.6f, 0.3f), float2(-0.7f, 0.7f) })
    {
        const float z = std::sqrt(1.f - xy.x * xy.x - xy.y * xy.y);
        const float3 full(xy.x * 0.5f + 0.5f, xy.y * 0.5f + 0.5f, z * 0.5f + 0.5f);
        const float3 a = NormalMapDirection(full), b = NormalMapDirection(float3(full.x, full.y, 0.f));
        CHECK(a.z == doctest::Approx(z));
        CHECK(b.x == doctest::Approx(a.x));
        CHECK(b.y == doctest::Approx(a.y));
        CHECK(b.z == doctest::Approx(a.z));
    }
    // Compression can leave x and y a little too long: sideways then, never a number that isn't one.
    CHECK(NormalMapDirection(float3(1.f, 1.f, 0.f)).z == 0.f);
}

TEST_CASE("A normal map with blue is read as it is")
{
    const float3 t = NormalMapDirection(float3(0.75f, 0.25f, 0.9f));   // (not unit length: left so)
    CHECK(t.x == doctest::Approx(0.5f));
    CHECK(t.y == doctest::Approx(-0.5f));
    CHECK(t.z == doctest::Approx(0.8f));
}
