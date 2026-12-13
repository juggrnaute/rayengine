// RayEngine - picking lights by power (step F4b of the fog spike, shaders/LightPick.h): each light
// is picked as often as its share of the total power, the chance reported matches, lights without
// power are never picked, and with no power at all the pick is uniform.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <random>
#include <vector>
#include "LightPick.h"

using namespace ray;
using donut::math::float3;

namespace
{
    std::vector<float> RunningTotals(const std::vector<float>& powers)
    {
        std::vector<float> cdf;
        float total = 0.f;
        for (float p : powers)
            cdf.push_back(total += p);
        return cdf;
    }
}

TEST_CASE("Lights are picked in proportion to their power, with the chance the table gives")
{
    // A big panel, small torches, and one switched-off light (no power).
    const std::vector<float> powers = { 200.f, 1.f, 1.f, 0.f, 3.f, 1.f };
    const std::vector<float> cdf = RunningTotals(powers);
    const float total = cdf.back();
    std::mt19937 random(3);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    const int n = 400000;
    std::vector<int> counts(powers.size(), 0);
    for (int i = 0; i < n; ++i)
    {
        const shader::LightPick pick = shader::PickLightByPower(cdf.data(), uint32_t(cdf.size()), uniform(random));
        REQUIRE(pick.index < powers.size());
        CHECK(pick.probability == doctest::Approx(powers[pick.index] / total));
        ++counts[pick.index];
    }
    for (size_t i = 0; i < powers.size(); ++i)
        CHECK(double(counts[i]) / n == doctest::Approx(powers[i] / total).epsilon(0.002).scale(1.0));
    CHECK(counts[3] == 0);   // no power, never picked
    // The ends of the range.
    CHECK(shader::PickLightByPower(cdf.data(), uint32_t(cdf.size()), 0.f).index == 0);
    CHECK(shader::PickLightByPower(cdf.data(), uint32_t(cdf.size()), 0.99999994f).index == 5);
}

TEST_CASE("With no power in the table, lights are picked uniformly; with no lights, none")
{
    const std::vector<float> cdf(4, 0.f);
    std::mt19937 random(5);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    std::vector<int> counts(4, 0);
    for (int i = 0; i < 40000; ++i)
    {
        const shader::LightPick pick = shader::PickLightByPower(cdf.data(), 4, uniform(random));
        CHECK(pick.probability == doctest::Approx(0.25f));
        ++counts[pick.index];
    }
    for (int c : counts)
        CHECK(c / 40000.0 == doctest::Approx(0.25).epsilon(0.02).scale(1.0));
    CHECK(shader::PickLightByPower(cdf.data(), 0, 0.5f).probability == 0.f);
}

TEST_CASE("Mixed picks: part uniform, part by power; the chance reported is the blend, and matches how often each is picked")
{
    const std::vector<float> powers = { 200.f, 1.f, 1.f, 0.f, 3.f, 1.f };
    const std::vector<float> cdf = RunningTotals(powers);
    const float total = cdf.back();
    const float share = LIGHT_PICK_UNIFORM_SHARE;
    std::mt19937 random(9);
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    const int n = 400000;
    std::vector<int> counts(powers.size(), 0);
    for (int i = 0; i < n; ++i)
    {
        const shader::LightPick pick = shader::PickLightMixed(cdf.data(), uint32_t(cdf.size()), uniform(random), share);
        REQUIRE(pick.index < powers.size());
        ++counts[pick.index];
    }
    for (size_t i = 0; i < powers.size(); ++i)
    {
        const float expected = share / float(powers.size()) + (1.f - share) * powers[i] / total;
        CHECK(shader::PickLightMixed(cdf.data(), uint32_t(cdf.size()), 0.f, share).probability > 0.f);
        CHECK(double(counts[i]) / n == doctest::Approx(expected).epsilon(0.002).scale(1.0));
    }
    // Even a light with no power is picked now and then (by the uniform part), so a small light
    // beside a big one is never so rare that its rare samples flicker.
    CHECK(counts[3] > 0);
    // A share of 1: uniform; of 0: by power alone.
    CHECK(shader::PickLightMixed(cdf.data(), uint32_t(cdf.size()), 0.5f, 1.f).probability == doctest::Approx(1.f / 6.f));
    CHECK(shader::PickLightMixed(cdf.data(), uint32_t(cdf.size()), 0.1f, 0.f).probability == doctest::Approx(200.f / total));
    // Each pick's chance is the blend, for every light.
    for (float u : { 0.01f, 0.1f, 0.3f, 0.6f, 0.99f })
    {
        const shader::LightPick pick = shader::PickLightMixed(cdf.data(), uint32_t(cdf.size()), u, share);
        CHECK(pick.probability == doctest::Approx(share / float(powers.size()) + (1.f - share) * powers[pick.index] / total));
    }
    // The chance of a light asked for directly (a ray that hit it) is the same, and they add up to one.
    float sum = 0.f;
    for (uint32_t i = 0; i < powers.size(); ++i)
    {
        const float p = shader::LightPickProbabilityMixed(cdf.data(), uint32_t(cdf.size()), i, share);
        CHECK(p == doctest::Approx(share / float(powers.size()) + (1.f - share) * powers[i] / total));
        sum += p;
    }
    CHECK(sum == doctest::Approx(1.f));
    CHECK(shader::LightPickProbabilityMixed(cdf.data(), uint32_t(cdf.size()), 6, share) == 0.f);
    const std::vector<float> empty(4, 0.f);   // (no power yet: uniform)
    CHECK(shader::LightPickProbabilityMixed(empty.data(), 4, 2, share) == doctest::Approx(0.25f));
}

TEST_CASE("A light's power is its brightness times its area; dark lights have none")
{
    // A 2 x 1 right triangle (area 1) emitting white at 10: power 10.
    CHECK(shader::LightPower(float3(10.f), 2.f) == doctest::Approx(10.f));
    CHECK(shader::LightPower(float3(0.f, 5.f, 0.f), 2.f) == doctest::Approx(0.7152f * 5.f));
    CHECK(shader::LightPower(float3(0.f), 2.f) == 0.f);
}
