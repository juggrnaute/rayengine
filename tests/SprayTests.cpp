// RayEngine - spray and mist (R5, shaders/water/Spray.h): where breaking waves make it, how it fades
// and spreads, and the fog that draws it when the scene has none (SceneFog's FogForSpray).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include "render/Zeroed.h"
#include "render/SceneFog.h"
#include "water/Spray.h"

using namespace ray;
using namespace ray::shader;

TEST_CASE("Spray: made over breaking crests, thickest at the crest, thinning upwards, none in the water")
{
    CHECK(SpraySource(0.f, 0.f, 1.f, 1.f) == 0.f);         // (no breaking: none)
    CHECK(SpraySource(1.f, -1.f, 1.f, 1.f) == 0.f);        // (well under the crest's surface: water)
    CHECK(SpraySource(1.f, 0.f, 1.f, 0.f) == 0.f);         // (Spray Amount 0)
    const float atCrest = SpraySource(1.f, 0.f, 1.f, 1.f);
    CHECK(atCrest == doctest::Approx(SPRAY_RATE));
    CHECK(SpraySource(1.f, 1.f, 1.f, 1.f) < atCrest);
    CHECK(SpraySource(1.f, 1.f, 1.f, 1.f) > 0.f);
    CHECK(SpraySource(0.5f, 0.f, 1.f, 1.f) == doctest::Approx(0.5f * atCrest));
    CHECK(SpraySource(1.f, 0.f, 1.f, 2.f) == doctest::Approx(2.f * atCrest));
    // Bigger waves throw it higher.
    CHECK(SpraySource(1.f, 2.f, 3.f, 1.f) > SpraySource(1.f, 2.f, 1.f, 1.f));
}

TEST_CASE("Spray: left alone it fades to about a third over its lifetime, and never goes below none or past its most")
{
    float spray = 1.f;
    const float dt = 1.f / 60.f;
    for (int i = 0; i < int(SPRAY_LIFETIME / dt + 0.5f); ++i)
        spray = SprayStep(spray, spray, 0.f, dt);
    CHECK(spray == doctest::Approx(std::exp(-1.f)).epsilon(0.02));
    CHECK(SprayStep(0.f, 0.f, 0.f, dt) == 0.f);
    CHECK(SprayStep(SPRAY_MOST, SPRAY_MOST, 100.f, dt) == doctest::Approx(SPRAY_MOST));
    // It spreads towards its neighbours': a cell with none beside thick spray gains some.
    CHECK(SprayStep(0.f, 1.f, 0.f, dt) > 0.f);
    CHECK(SprayStep(1.f, 0.f, 0.f, dt) < SprayStep(1.f, 1.f, 0.f, dt));
    // Time standing still: nothing changes.
    CHECK(SprayStep(0.7f, 0.1f, 5.f, 0.f) == doctest::Approx(0.7f));
    // A steady source over a while builds to about its rate times the lifetime (until SPRAY_MOST).
    spray = 0.f;
    for (int i = 0; i < 60 * 30; ++i)
        spray = SprayStep(spray, spray, 0.2f, dt);
    CHECK(spray == doctest::Approx(0.2f * SPRAY_LIFETIME).epsilon(0.02));
    // The grid's edges fade it out.
    CHECK(SprayEdgeFade(0.f) == 0.f);
    CHECK(SprayEdgeFade(SPRAY_EDGE) == 1.f);
}

TEST_CASE("Spray: with no fog in the scene, a fog of no thickness draws it; the scene's own fog is kept")
{
    shader::FogConstants none = Zeroed<shader::FogConstants>();
    none.hasFloor = 1u;
    none.floorHeight = 2.f;
    const shader::FogConstants drawn = FogForSpray(none, 96.f);
    CHECK(drawn.enabled == 1u);
    CHECK(drawn.density == 0.f);
    CHECK(drawn.maxDistance == doctest::Approx(96.f));
    CHECK(drawn.hasFloor == 1u);   // (stopping at the sea's surface, as the spray does)
    CHECK(drawn.floorHeight == doctest::Approx(2.f));
    CHECK(drawn.sliceCount > 0u);
    CHECK(drawn.cellSize > 0u);
    // Nothing of a fog of no thickness on the way to anything.
    CHECK(FogTransmittance(drawn, float3(0.f, 5.f, 0.f), float3(1.f, 0.f, 0.f), 1000.f) == doctest::Approx(1.f));
    shader::FogConstants fog = Zeroed<shader::FogConstants>();
    fog.enabled = 1u;
    fog.density = 0.02f;
    fog.maxDistance = 50.f;
    const shader::FogConstants kept = FogForSpray(fog, 96.f);
    CHECK(kept.density == doctest::Approx(0.02f));
    CHECK(kept.maxDistance == doctest::Approx(50.f));
    // A fog of no thickness made for particles first (P4: they're simulated before the spray): the
    // spray's reach if further, either way round.
    CHECK(FogForSpray(FogForParticles(none, 40.f), 96.f).maxDistance == doctest::Approx(96.f));
    CHECK(FogForSpray(FogForParticles(none, 140.f), 96.f).maxDistance == doctest::Approx(140.f));
}

TEST_CASE("Spray: its grid lies round the camera, from under the water up, moving in whole steps")
{
    const float3 a = SprayOrigin(10.f, -3.f, 2.f);
    const float width = SPRAY_NX * SPRAY_CELL, depth = SPRAY_NZ * SPRAY_CELL;
    CHECK(a.y == doctest::Approx(2.f - SPRAY_BELOW));
    CHECK(10.f > a.x);
    CHECK(10.f < a.x + width);
    CHECK(-3.f > a.z);
    CHECK(-3.f < a.z + depth);
    // Near the middle (within a step), on whole steps (so whole cells: the spray moves across exactly).
    CHECK(std::abs(a.x + 0.5f * width - 10.f) <= SPRAY_STEP);
    CHECK(std::fmod(std::abs(a.x), SPRAY_STEP) == doctest::Approx(0.f));
    CHECK(std::fmod(SPRAY_STEP, SPRAY_CELL) == doctest::Approx(0.f));
    // A little camera movement: the same grid.
    const float3 b = SprayOrigin(10.5f, -3.2f, 2.f);
    CHECK(b.x == a.x);
    CHECK(b.z == a.z);
}
