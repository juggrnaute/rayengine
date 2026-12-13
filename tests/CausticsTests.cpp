// RayEngine - caustics (R6, shaders/water/Caustics.h): flat water lets the sun's light down evenly;
// rays followed through waves (as water/Caustics.hlsl does: each bent where it enters, landing on the
// bottom, its light shared among the texels round it) gather the light under the crests and spread
// it under the troughs, and the light on the bottom adds up to flat water's at any depth, past where
// the waves focus it too; and the gain shows less up the water than at the bottom.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>
#include "surface/EngineBlock.h"
#include "water/Caustics.h"
#include "render/CausticsView.h"

using namespace ray;
using namespace ray::shader;

namespace
{
    // 9 texels, 16 rays: the strip's length unit (CAUSTIC_AREA 32 m over 512 texels; 36 m over 1024 rays).
    const float kRepeat = 9.f * CAUSTIC_AREA / float(CAUSTIC_N);

    // The surface's normal where it slopes by `slope` along x (and none along z).
    float3 Normal(float slope)
    {
        const float l = std::sqrt(1.f + slope * slope);
        return float3(-slope / l, 1.f / l, 0.f);
    }

    // The map over a strip of bottom `depth` metres under ripples along x (height a sin(k x), moved
    // sideways by choppiness c), the sun overhead: the rays as the GPU sends them, a texel's light as
    // a gain over flat water's. Texels along x (z alike), over `length` metres.
    std::vector<float> Map(float a, float k, float c, float depth, float length)
    {
        const float texel = CAUSTIC_AREA / float(CAUSTIC_N);
        const float spacing = CAUSTIC_SPACING;
        const int texels = int(length / texel);
        std::vector<float> light(size_t(texels), 0.f);
        const float3 down(0.f, -1.f, 0.f);
        // Rays along x over the strip and a margin either side (the pattern repeats: wrapped round),
        // a row of them (z) per texel's worth of z spacing.
        const int rays = int(length / spacing);
        const float rows = texel / spacing;   // (rays a texel holds along z)
        for (int i = 0; i < rays; ++i)
        {
            const float x = (float(i) + 0.5f) * spacing;
            const float moved = -c * a * std::cos(k * x);          // (sideways, towards the crests)
            const float fold = 1.f + c * a * k * std::sin(k * x);  // (its stretch)
            const float slope = a * k * std::cos(k * x);
            const float surface = a * std::sin(k * x);
            const float lands = x + moved + CausticSpread(down, Normal(slope / std::max(fold, 0.05f))).x * (surface + depth);
            float at = lands / texel - 0.5f;
            at -= std::floor(at / float(texels)) * float(texels);
            const int corner = int(std::floor(at));
            const float f = at - float(corner);
            const float l = CausticRayLight(fold, spacing) * rows;
            light[size_t(corner % texels)] += l * (1.f - f);
            light[size_t((corner + 1) % texels)] += l * f;
        }
        return light;
    }
}

TEST_CASE("Caustics: flat water lets the sun's light down evenly")
{
    // Light straight down through flat water goes straight down; a slanting sun's is bent towards
    // the vertical in the water (Snell's law).
    const float2 straight = CausticSpread(float3(0.f, -1.f, 0.f), float3(0.f, 1.f, 0.f));
    CHECK(straight.x == doctest::Approx(0.f));
    const float3 slant = normalize(float3(1.f, -1.f, 0.f));
    const float bent = CausticSpread(slant, float3(0.f, 1.f, 0.f)).x;
    CHECK(bent > 0.f);
    CHECK(bent < 1.f);
    CHECK(bent == doctest::Approx(std::tan(std::asin(std::sin(0.785398f) / CAUSTIC_IOR))).epsilon(1e-3));
    // The rays' light over flat water: a texel's worth each texel.
    // (9 texels hold 16 rays exactly: a strip of a whole number of them, so wrapping round is seamless.)
    std::vector<float> flat = Map(0.f, 1.f, 0.f, 2.f, 8.f * kRepeat);
    for (const float l : flat)
        CHECK(l == doctest::Approx(1.f).epsilon(0.05));   // (the rays' even grid, shared among texels: within a few percent)
}

TEST_CASE("Caustics: ripples gather the light under their crests, and the bottom's light adds up to flat water's at any depth")
{
    // Ripples 56 cm long, 2.4 cm high (a = 0.012 m), a little choppy: they focus about 2 m down.
    const float k = 2.f * 3.14159265f / kRepeat, a = 0.012f, c = 0.5f;
    for (const float depth : { 0.3f, 1.f, 3.f })
    {
        const std::vector<float> light = Map(a, k, c, depth, 8.f * kRepeat);
        double total = 0.0;
        float most = 0.f;
        for (const float l : light)
        {
            total += l;
            most = std::max(most, l);
        }
        CHECK(total / double(light.size()) == doctest::Approx(1.0).epsilon(0.01));   // (what flat water lets down)
        CHECK(most > 1.1f);                                                         // (gathered somewhere)
    }
    // Before the focus: brighter under the crests (sin(k x) = 1), dimmer under the troughs (each the
    // average over a ripple's crests or troughs, the rays' grid's own few percent averaged out).
    const std::vector<float> shallow = Map(a, k, 0.f, 1.f, 8.f * kRepeat);
    const float texel = CAUSTIC_AREA / float(CAUSTIC_N);
    float underCrest = 0.f, underTrough = 0.f;
    for (int ripple = 0; ripple < 8; ++ripple)
    {
        underCrest += shallow[size_t(std::lround((float(ripple) + 0.25f) * kRepeat / texel - 0.5f))] / 8.f;
        underTrough += shallow[size_t(std::lround((float(ripple) + 0.75f) * kRepeat / texel - 0.5f))] / 8.f;
    }
    CHECK(underCrest > 1.2f);
    CHECK(underTrough < 0.9f);
}

TEST_CASE("Caustics: the gain grows from none at the surface to all of it at the bottom, and fades out in deep water")
{
    CHECK(CausticGainAt(3.f, 0.f, 2.f) == doctest::Approx(1.f));
    CHECK(CausticGainAt(3.f, 2.f, 2.f) == doctest::Approx(3.f));
    CHECK(CausticGainAt(3.f, 1.f, 2.f) == doctest::Approx(2.f));
    CHECK(CausticGainAt(0.5f, 2.f, 2.f) == doctest::Approx(0.5f));
    CHECK(CausticGainAt(100.f, 2.f, 2.f) == doctest::Approx(CAUSTIC_MOST));
    CHECK(CausticDepthShare(1.f) == 1.f);
    CHECK(CausticDepthShare(CAUSTIC_DEEP + 1.f) == 0.f);
    CHECK(CausticDepthShare(0.5f * (CAUSTIC_SHALLOW + CAUSTIC_DEEP)) == doctest::Approx(0.5f));
    // A ray's light: a flat water texel's share; none where the surface folds over.
    const float spacing = CAUSTIC_SPACING, texel = CAUSTIC_AREA / float(CAUSTIC_N);
    CHECK(CausticRayLight(1.f, spacing) == doctest::Approx(spacing * spacing / (texel * texel)));
    CHECK(CausticRayLight(-0.5f, spacing) == 0.f);
    // Half the rays: each carries twice the light, so the bottom's as bright.
    CHECK(CausticRayLight(1.f, CAUSTIC_SPACING_HALF) == doctest::Approx(2.f * CausticRayLight(1.f, spacing)).epsilon(1e-4));
}

TEST_CASE("Caustics: under a low sun the rays start far enough out on its side to light the whole map, deep water too")
{
    const float2 origin(100.f, -50.f);
    for (const float3 towardsSun : { normalize(float3(1.f, 0.4f, 0.f)), normalize(float3(-0.5f, 0.6f, 0.8f)), float3(0.f, 1.f, 0.f) })
    {
        const float2 spread = CausticSpread(-towardsSun, float3(0.f, 1.f, 0.f));
        float2 start;
        uint2 count;
        CausticLaunch(origin, spread, CAUSTIC_SPACING, start, count);
        const float2 end = start + float2(float(count.x), float(count.y)) * CAUSTIC_SPACING;
        // Through flat water, down to CAUSTIC_DEEP: where the first and last rays land, past the map's sides.
        for (const float depth : { 0.f, 5.f, CAUSTIC_DEEP })
        {
            const float2 first = start + spread * depth, last = end + spread * depth;
            CHECK(first.x <= origin.x);
            CHECK(first.y <= origin.y);
            CHECK(last.x >= origin.x + CAUSTIC_AREA);
            CHECK(last.y >= origin.y + CAUSTIC_AREA);
        }
    }
}

TEST_CASE("Caustics: a sloping bottom's own light isn't counted again (the map is over flat water's on it)")
{
    // The sun's light going across as it goes down: a bottom deepening that way spreads it out
    // (each horizontal metre gets less), shallowing that way crowds it; level, as flat.
    const float2 spread(0.5f, 0.f);
    CHECK(CausticFlatDensity(spread, float2(0.f, 0.f)) == doctest::Approx(1.f));
    CHECK(CausticFlatDensity(spread, float2(0.2f, 0.f)) == doctest::Approx(0.9f));
    CHECK(CausticFlatDensity(spread, float2(-0.2f, 0.f)) == doctest::Approx(1.1f));
    CHECK(CausticFlatDensity(spread, float2(0.f, 0.7f)) == doctest::Approx(1.f));   // (sloping across the light's way)
    CHECK(CausticFlatDensity(spread, float2(10.f, 0.f)) == doctest::Approx(0.2f)); // (never nearly none)
    // As flat water lands it on a bottom sloping 1 in 5 along the light's way: rays 1 m apart start
    // over depths 2 and 2.2 m... and land 1 + 0.5 x 0.2 / (1 - 0.1) m apart: a horizontal metre gets
    // 1 / that of the light.
    const float apart = 1.f / (1.f - 0.5f * 0.2f);
    CHECK(1.f / apart == doctest::Approx(CausticFlatDensity(spread, float2(0.2f, 0.f))));
}

TEST_CASE("Caustics: the engine's block carries the map where surface/Ocean.hlsli reads it")
{
    CHECK(offsetof(shader::EngineBlock, caustics) == 208);
    CHECK(offsetof(shader::EngineBlock, causticTexture) == 212);
    CHECK(offsetof(shader::EngineBlock, causticOrigin) == 216);
    CHECK(offsetof(shader::EngineBlock, causticSun) == 224);
    CHECK(offsetof(shader::EngineBlock, causticSunCos) == 236);
    CHECK(sizeof(shader::EngineBlock) <= CLOUD_BLOCK_OFFSET);
}

TEST_CASE("Caustics: the map is made only when some of it is in view")
{
    // (2026-11-10: "up to 0.50ms for something you cant even see half the time".)
    const float3 eye(0.f, 2.f, 0.f);
    const float2 origin(eye.x - 0.5f * CAUSTIC_AREA, eye.z - 0.5f * CAUSTIC_AREA);
    const float3 up(0.f, 1.f, 0.f);
    // Looking out over the water, or down at it: in view.
    CHECK(CausticsInView(origin, 0.f, eye, float3(0.f, 0.f, 1.f), up, 60.f, 16.f / 9.f));
    CHECK(CausticsInView(origin, 0.f, eye, normalize(float3(0.f, -1.f, 0.2f)), float3(0.f, 0.f, 1.f), 60.f, 16.f / 9.f));
    // Looking up at the sky from a few metres over the water: none of it (all of the water is behind
    // the view). (The test is cautious: a box beside the view's corner can count as seen.)
    const float3 standing(0.f, 5.f, 0.f);
    const float2 under(standing.x - 0.5f * CAUSTIC_AREA, standing.z - 0.5f * CAUSTIC_AREA);
    CHECK_FALSE(CausticsInView(under, 0.f, standing, float3(0.f, 1.f, 0.f), float3(0.f, 0.f, 1.f), 60.f, 16.f / 9.f));
    // High above, looking at the horizon: the water round the camera is under the view's bottom edge.
    const float3 high(0.f, 500.f, 0.f);
    CHECK_FALSE(CausticsInView(float2(high.x - 0.5f * CAUSTIC_AREA, high.z - 0.5f * CAUSTIC_AREA), 0.f, high, float3(0.f, 0.f, 1.f), up, 60.f, 16.f / 9.f));
}
