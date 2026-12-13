// RayEngine - a Transparent surface's cover (shaders/surface/Cover.h, water W2): foam along a shore
// from the water's depth and a breakup pattern, and the whole cover as the more of that and the
// shader's own (crest foam).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "surface/Cover.h"

using namespace ray::shader;

TEST_CASE("Cover: foam along a shore gathers where the water is shallow, breaking up towards its depth")
{
    // At the water's edge: foam wherever the pattern is below about 0.8, but never a solid band:
    // its highest parts stay clear.
    for (float breakup : { 0.f, 0.5f, 0.8f })
        CHECK(ShoreCover(0.f, 0.3f, breakup) == doctest::Approx(1.f));
    CHECK(ShoreCover(0.f, 0.3f, 1.f) == 0.f);
    // At or past the depth set: none.
    CHECK(ShoreCover(0.3f, 0.3f, 0.f) == 0.f);
    CHECK(ShoreCover(5.f, 0.3f, 0.f) == 0.f);
    // Half as deep: only where the pattern is low (blotches), none where it's high.
    CHECK(ShoreCover(0.15f, 0.3f, 0.1f) == doctest::Approx(1.f));
    CHECK(ShoreCover(0.15f, 0.3f, 0.9f) == 0.f);
    // Deeper water never has more foam than shallower, for the same pattern.
    for (float breakup : { 0.2f, 0.5f, 0.8f })
    {
        float last = 2.f;
        for (float depth = 0.f; depth <= 0.35f; depth += 0.01f)
        {
            const float cover = ShoreCover(depth, 0.3f, breakup);
            CHECK(cover >= 0.f);
            CHECK(cover <= 1.f);
            CHECK(cover <= last + 1e-6f);
            last = cover;
        }
    }
    // No shore foam asked for: none, even at the shore.
    CHECK(ShoreCover(0.f, 0.f, 0.f) == 0.f);
}

TEST_CASE("Cover: the whole cover is the shader's own or the shore's, whichever is more")
{
    CHECK(SurfaceCover(0.f, 1.0e30f, 0.3f, 0.5f) == 0.f);              // deep water, no crest foam
    CHECK(SurfaceCover(0.7f, 1.0e30f, 0.3f, 0.5f) == doctest::Approx(0.7f));   // a crest out at sea
    CHECK(SurfaceCover(0.2f, 0.f, 0.3f, 0.5f) == doctest::Approx(1.f));   // at the shore, where the pattern is low
    CHECK(SurfaceCover(1.5f, 1.0e30f, 0.f, 0.f) == doctest::Approx(1.f)); // (kept to 0..1)
    CHECK(SurfaceCover(-1.f, 1.0e30f, 0.f, 0.f) == 0.f);
}
