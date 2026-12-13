// RayEngine - light inside water (R2, shaders/water/WaterLight.h): its phase function is a proper
// one, the forward part's sampling matches it, and the real-time one-go sum of light scattered back
// along a path through the water agrees with summing it step by step.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <initializer_list>
#include "water/WaterLight.h"

using namespace ray::shader;

TEST_CASE("Water's phase function: a whole of light over every direction, mostly forward")
{
    double total = 0.0;
    constexpr int kSteps = 200000;
    for (int i = 0; i < kSteps; ++i)
    {
        const double c = -1.0 + 2.0 * (i + 0.5) / kSteps;
        total += WaterPhase(float(c)) * 2.0 * 3.14159265358979 * (2.0 / kSteps);
    }
    CHECK(total == doctest::Approx(1.0).epsilon(1e-3));
    CHECK(WaterPhase(1.f) > 20.f * WaterPhase(-1.f));    // (the glow of a wave lit from behind)
    CHECK(WaterPhase(-1.f) > 0.02f);                      // (yet some light comes back towards the sun)
}

TEST_CASE("Water's forward scattering: the cosines drawn follow its phase function")
{
    // The share of draws with cosine above 0.9, against the phase function's share there.
    constexpr int kDraws = 100000;
    int above = 0;
    for (int i = 0; i < kDraws; ++i)
        if (WaterSampleForwardCosine((i + 0.5f) / kDraws) > 0.9f)
            ++above;
    double expected = 0.0;
    constexpr int kSteps = 20000;
    for (int i = 0; i < kSteps; ++i)
    {
        const double c = 0.9 + 0.1 * (i + 0.5) / kSteps;
        expected += WaterForwardPhase(float(c)) * 2.0 * 3.14159265358979 * (0.1 / kSteps);
    }
    CHECK(double(above) / kDraws == doctest::Approx(expected).epsilon(0.01));
}

TEST_CASE("The light scattered back along a path through water, summed in one go, is the sum of its steps")
{
    // A path going down into flat water at 30 degrees below level; the sun 50 degrees up (its way
    // through the water grows as the path goes down); per channel, red absorbed fast.
    const float down = std::sin(30.f * 3.14159265f / 180.f), sunUp = std::sin(50.f * 3.14159265f / 180.f);
    const float rate = down / sunUp;
    for (const float extinction : { 0.9f, 0.35f, 0.05f })
        for (const float length : { 0.3f, 4.f, 40.f, 1e30f })
        {
            const float albedo = 0.4f, phase = 0.1f, arriving = 2.f;
            // Step by step: at each point, the light that got there (down through the water above
            // it), scattered towards the path, and what of that gets back up the path to its start.
            const double end = length >= 1e29f ? 200.0 / extinction : double(length);
            double sum = 0.0;
            constexpr int kSteps = 200000;
            for (int i = 0; i < kSteps; ++i)
            {
                const double s = (i + 0.5) * end / kSteps;
                const double sunWay = s * rate;   // (metres of water the sun's light has crossed to get there)
                sum += extinction * albedo * phase * arriving * std::exp(-extinction * sunWay) * std::exp(-extinction * s) * (end / kSteps);
            }
            CHECK(WaterInscatter(extinction, albedo, phase, arriving, rate, length) == doctest::Approx(sum).epsilon(1e-3));
        }
    // Nothing scattered without scattering, extinction or light.
    CHECK(WaterInscatter(0.5f, 0.f, 0.1f, 1.f, 1.f, 10.f) == 0.f);
    CHECK(WaterInscatter(0.f, 0.5f, 0.1f, 1.f, 1.f, 10.f) == 0.f);
    CHECK(WaterInscatter(0.5f, 0.5f, 0.1f, 0.f, 1.f, 10.f) == 0.f);
}

// ---- Living foam (R3, shaders/water/Foam.h) -----------------------------------------------------
#include "water/Foam.h"

TEST_CASE("Living foam: crests that fold make it, it fades over its lifetime, and thin foam covers only its pattern's highest parts")
{
    // None without Whitecaps; more Whitecaps, made on gentler crests.
    CHECK(FoamThreshold(0.f) < -1.0e20f);
    CHECK(FoamThreshold(1.f) > FoamThreshold(0.3f));
    const float threshold = FoamThreshold(0.5f);
    // Flat water (fold 1) makes none; a crest folding below the threshold makes it, faster the harder it folds.
    CHECK(FoamStep(0.f, 1.f, threshold, 0.1f, 4.f) == 0.f);
    const float gentle = FoamStep(0.f, threshold - 0.05f, threshold, 0.1f, 4.f);
    const float hard = FoamStep(0.f, threshold - 0.5f, threshold, 0.1f, 4.f);
    CHECK(gentle > 0.f);
    CHECK(hard > gentle);
    // Left alone, it fades to about a third over its lifetime, in any size of step.
    float foam = 1.f;
    for (int i = 0; i < 240; ++i)
        foam = FoamStep(foam, 1.f, threshold, 4.f / 240.f, 4.f);
    CHECK(foam == doctest::Approx(std::exp(-1.f)).epsilon(1e-3));
    CHECK(FoamStep(1.f, 1.f, threshold, 0.f, 4.f) == 1.f);   // (time standing still: unchanged)
    // Never more than the most a texel holds.
    float lots = 0.f;
    for (int i = 0; i < 1000; ++i)
        lots = FoamStep(lots, -2.f, threshold, 0.1f, 30.f);
    CHECK(lots == doctest::Approx(FOAM_MOST));
    // Covering: an amount of 1 covers all but the pattern's lowest parts; less, only its highest; none, nothing.
    CHECK(FoamCover(1.f, 0.05f) == doctest::Approx(1.f));
    CHECK(FoamCover(0.3f, 0.95f) > 0.9f);
    CHECK(FoamCover(0.3f, 0.3f) == 0.f);
    CHECK(FoamCover(0.f, 1.f) == 0.f);
    for (float detail = 0.f; detail <= 1.f; detail += 0.1f)
        CHECK(FoamCover(0.6f, detail) >= FoamCover(0.4f, detail));
}

TEST_CASE("Whitewater (R8d): thick foam stands on the water as a roll, none where it's lace, up to a share of the swell's amplitude")
{
    CHECK(FoamThickness(0.f, 0.5f) == 0.f);
    CHECK(FoamThickness(1.f, 0.5f) == 0.f);                              // (just covered: lace, no thickness)
    CHECK(FoamThickness(FOAM_MOST, 0.5f) == doctest::Approx(WHITEWATER_HEIGHT * 0.5f));
    CHECK(FoamThickness(FOAM_MOST, 0.f) == 0.f);                         // (no swell: no roll)
    CHECK(FoamThickness(2.5f, 0.5f) > 0.f);
    CHECK(FoamThickness(2.5f, 0.5f) < FoamThickness(3.5f, 0.5f));        // (thicker with more foam)
    CHECK(FoamThickness(3.f, 1.f) == doctest::Approx(2.f * FoamThickness(3.f, 0.5f)));   // (with the swell)
    CHECK(WHITEWATER_HEIGHT < 1.f);
}

TEST_CASE("Whitewater (R8d-2): the roll covers by its thickness, its thin edges showing the water through")
{
    CHECK(WhitewaterCover(0.f) == 0.f);
    CHECK(WhitewaterCover(-0.1f) == 0.f);
    // A centimetre: about half; three: most; a hand's width: all but nothing.
    CHECK(WhitewaterCover(0.01f) == doctest::Approx(0.45f).epsilon(0.05));
    CHECK(WhitewaterCover(0.03f) > 0.8f);
    CHECK(WhitewaterCover(0.03f) < 0.9f);
    CHECK(WhitewaterCover(0.1f) > 0.99f);
    // Monotone, and never past 1.
    float last = 0.f;
    for (float t = 0.f; t <= 0.5f; t += 0.005f)
    {
        const float c = WhitewaterCover(t);
        CHECK(c >= last);
        CHECK(c <= 1.f);
        last = c;
    }
    // A full roll for a half-metre swell (FoamThickness at the most foam) is solid.
    CHECK(WhitewaterCover(FoamThickness(FOAM_MOST, 0.25f)) > 0.99f);
}

TEST_CASE("Foam: the shore's breaking makes none where the swash decides the water")
{
    // A small swell breaking in 0.4 m: the swash owns the water from 0.5 m in, so none of its breaking's foam is kept.
    CHECK(FoamBreakingKept(0.3f, 0.4f, 1.f) == 0.f);
    CHECK(FoamBreakingKept(2.f, 0.4f, 1.f) == 1.f);                     // (out past the handover: all)
    const float between = FoamBreakingKept(0.75f, 0.4f, 1.f);           // (in the blend: some)
    CHECK(between > 0.f);
    CHECK(between < 1.f);
    // A big swell breaking in 3 m: its breaking's foam is kept out where the waves are drawn.
    CHECK(FoamBreakingKept(2.f, 3.f, 1.f) == 1.f);
    CHECK(FoamBreakingKept(0.3f, 3.f, 1.f) == 0.f);
    // Outside the swash's grid, or with no swash (the test switch): all of it, as before.
    CHECK(FoamBreakingKept(0.3f, 0.4f, 0.f) == 1.f);
    CHECK(FoamBreakingKept(0.3f, 0.f, 1.f) == 1.f);
}

TEST_CASE("Foam: the swash's front is white from its first moment, and keeps growing past that")
{
    // A fast, thin front: full rush; no rush in deep water, slow water, or on dry sand.
    CHECK(SwashRush(0.01f, 1.5f) == doctest::Approx(0.95f).epsilon(0.02));
    CHECK(SwashRush(0.3f, 1.5f) == 0.f);
    CHECK(SwashRush(0.01f, 0.2f) == 0.f);
    CHECK(SwashRush(0.f, 2.f) == 0.f);
    // The front covers the surface at once (foam 1 covers it), not after a third of a second.
    CHECK(FoamAtFront(0.f, 1.f, 1.f / 240.f) == 1.f);
    CHECK(FoamAtFront(0.f, 0.5f, 1.f / 240.f) == 0.5f);
    // And goes on thickening where the rush lasts (towards the whitewater roll), never past the most.
    float foam = 0.f;
    for (int i = 0; i < 240; ++i)
        foam = FoamAtFront(foam, 1.f, 1.f / 240.f);
    CHECK(foam > 1.5f);
    CHECK(foam <= FOAM_MOST);
    // No rush: nothing added.
    CHECK(FoamAtFront(0.7f, 0.f, 0.1f) == 0.7f);
}
