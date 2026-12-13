// RayEngine - texture detail from a ray's footprint (ray cones, shaders/surface/RayCone.h, master
// shaders step S1b): cases whose answer is known.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "surface/RayCone.h"

using namespace ray::shader;

TEST_CASE("Ray cones: one texel per footprint is full detail; each doubling of the footprint is one mip level")
{
    // A 1 m square with the texture once across it (texture area over world area = 1), seen head-on,
    // a 1024 x 1024 texture: a texel is 1/1024 m.
    const float texel = 1.f / 1024.f;
    auto lod = [&](float width, float cosine = 1.f, float uvScale = 1.f) {
        return RayConeTextureLod(RayConeLodBase(uvScale * uvScale, 1.f, width, cosine), 1024.f, 1024.f);
    };
    CHECK(lod(texel) == doctest::Approx(0.f));
    CHECK(lod(2.f * texel) == doctest::Approx(1.f));
    CHECK(lod(8.f * texel) == doctest::Approx(3.f));
    CHECK(lod(0.5f * texel) == doctest::Approx(0.f));   // finer than a texel: still full detail, never below
    // At a grazing angle the footprint stretches: at 60 degrees (cosine 0.5) twice as long, one level.
    CHECK(lod(texel, 0.5f) == doctest::Approx(1.f));
    // The texture tiled 4 times across the square: 4 times the texels per metre, two levels more.
    CHECK(lod(texel, 1.f, 4.f) == doctest::Approx(2.f));
    // A smaller texture: fewer texels to cover, fewer levels (256 x 256: two levels less).
    CHECK(RayConeTextureLod(RayConeLodBase(1.f, 1.f, 8.f * texel, 1.f), 256.f, 256.f) == doctest::Approx(1.f));
    // A world area or texture area in any common units (both doubled, as the shaders pass them).
    CHECK(RayConeLodBase(2.f, 2.f, texel, 1.f) == doctest::Approx(RayConeLodBase(1.f, 1.f, texel, 1.f)));
}

TEST_CASE("Ray cones: nothing to go by means full detail; a camera ray's footprint is one pixel")
{
    CHECK(RayConeTextureLod(RayConeLodBase(0.f, 1.f, 0.01f, 1.f), 1024.f, 1024.f) == doctest::Approx(0.f));   // no UVs
    CHECK(RayConeTextureLod(RayConeLodBase(1.f, 0.f, 0.01f, 1.f), 1024.f, 1024.f) == doctest::Approx(0.f));   // a degenerate triangle
    CHECK(RayConeTextureLod(RayConeLodBase(1.f, 1.f, 0.f, 1.f), 1024.f, 1024.f) == doctest::Approx(0.f));     // no footprint given
    CHECK(std::isfinite(RayConeLodBase(1.f, 1.f, 0.01f, 0.f)));   // edge-on: clamped, not infinite

    // 50 degrees of view over 1080 pixels: at 10 m the cone is one pixel tall (the screen's height
    // at 10 m, over 1080).
    const float tanHalf = std::tan(25.f * 3.14159265f / 180.f);
    const float spread = RayConePixelSpread(tanHalf, 1080.f);
    CHECK(10.f * spread == doctest::Approx(2.f * 10.f * tanHalf / 1080.f));
    CHECK(RayConePixelSpread(tanHalf, 0.f) > 0.f);   // (no viewport yet: no division by zero)
}

TEST_CASE("Ray cones: one reading for a whole triangle averages the texture over it")
{
    // A triangle over half of a 256 x 256 texture (its doubled texture area 1): about 181 texels on
    // a side, so the level where one texel covers it, log2(181) = 7.5.
    CHECK(RayConeTextureLod(RayConeTriangleLodBase(1.f), 256.f, 256.f) == doctest::Approx(7.5f));
    // A quarter of the area: one level more detail.
    CHECK(RayConeTextureLod(RayConeTriangleLodBase(0.25f), 256.f, 256.f) == doctest::Approx(6.5f));
    // No texture coordinates: full detail (any reading is the same).
    CHECK(RayConeTextureLod(RayConeTriangleLodBase(0.f), 256.f, 256.f) == doctest::Approx(0.f));
}
