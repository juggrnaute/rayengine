// RayEngine - the light tree (shaders/LightTree.h, src/render/LightSlots.h; research,
// docs/plans/nvidia-optional.md step 2): a walk ends at each light as often as the chance it
// reports, the chance worked out backwards agrees, near lights are favoured, lights that can't
// light a surface are never picked, and, the point of it all, light estimated with the tree comes
// out the same on average as light added up over every light, with less noise than picking by
// power where lights are near.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <cmath>
#include <random>
#include <vector>
#include "LightPick.h"
#include "LightTree.h"
#include "render/LightSlots.h"

using namespace ray;
using donut::math::float3;

namespace
{
    struct TestLight
    {
        float3 position;
        float radius;
        float power;
    };

    // The tree as lighting/LightTreeBuild.hlsl makes it: leaves from the lights in slot order, then
    // each level from the one below.
    std::vector<shader::LightTreeNode> BuildTree(const std::vector<TestLight>& lights, const std::vector<uint32_t>& slots)
    {
        const uint32_t count = uint32_t(lights.size());
        const uint32_t leaves = shader::LightTreeLeafCount(count);
        std::vector<shader::LightTreeNode> nodes(size_t(leaves) * 2, shader::LightTreeEmptyNode());
        for (uint32_t slot = 0; slot < count; ++slot)
        {
            const TestLight& light = lights[slots[slot]];
            nodes[leaves + slot] = shader::LightTreeLeaf(light.position - float3(light.radius), light.position + float3(light.radius),
                light.position + float3(light.radius), light.power);
        }
        for (uint32_t node = leaves - 1; node >= 1; --node)
            nodes[node] = shader::LightTreeMerge(nodes[node * 2], nodes[node * 2 + 1]);
        return nodes;
    }

    std::vector<uint32_t> SlotsByPosition(const std::vector<TestLight>& lights)
    {
        std::vector<LightGroup> groups;
        for (uint32_t i = 0; i < lights.size(); ++i)
            groups.push_back({ i, 1, lights[i].position });
        return BuildLightSlots(groups, uint32_t(lights.size()));
    }

    // Torches along a corridor 100 m long, and one big lamp at its far end.
    std::vector<TestLight> Corridor()
    {
        std::vector<TestLight> lights;
        std::mt19937 random(7);
        std::uniform_real_distribution<float> jitter(-0.3f, 0.3f);
        for (int i = 0; i < 37; ++i)
            lights.push_back({ float3(float((i * 17) % 37) * 2.7f + jitter(random), 2.f + jitter(random), jitter(random)), 0.1f, 10.f });
        lights.push_back({ float3(100.f, 3.f, 0.f), 0.5f, 400.f });
        return lights;
    }

    // What light `l` gives a floor point facing up: its power over the squared distance, by the cosine.
    float Arriving(const TestLight& l, float3 at)
    {
        const float3 to = l.position - at;
        const float d2 = dot(to, to);
        return to.y > 0.f ? l.power * (to.y / std::sqrt(d2)) / d2 : 0.f;
    }
}

TEST_CASE("Light tree: the slot table places each light once, near lights side by side")
{
    // Two clusters far apart, listed interleaved.
    std::vector<LightGroup> groups;
    for (uint32_t i = 0; i < 8; ++i)
        groups.push_back({ i, 1, float3(i % 2 == 0 ? 0.f : 100.f, 0.f, float(i) * 0.1f) });
    const std::vector<uint32_t> slots = BuildLightSlots(groups, 8);
    REQUIRE(slots.size() == 16);
    std::vector<int> seen(8, 0);
    for (uint32_t slot = 0; slot < 8; ++slot)
    {
        REQUIRE(slots[slot] < 8);
        ++seen[slots[slot]];
        CHECK(slots[8 + slots[slot]] == slot);   // (the second half is the first, backwards)
    }
    for (int count : seen)
        CHECK(count == 1);
    // The first four slots hold one cluster, the last four the other.
    for (uint32_t slot = 0; slot < 4; ++slot)
        CHECK(slots[slot] % 2 == slots[0] % 2);
    for (uint32_t slot = 4; slot < 8; ++slot)
        CHECK(slots[slot] % 2 != slots[0] % 2);

    // A group of several lights stays together, in its own order; lights no group names come last.
    const std::vector<uint32_t> grouped = BuildLightSlots({ { 2, 3, float3(5.f, 0.f, 0.f) }, { 0, 1, float3(0.f) } }, 6);
    CHECK(grouped[0] == 0);
    CHECK(grouped[1] == 2);
    CHECK(grouped[2] == 3);
    CHECK(grouped[3] == 4);
    CHECK(grouped[4] == 1);
    CHECK(grouped[5] == 5);

    // No lights: still a table (of one unused entry each way), so there is always a buffer to bind.
    CHECK(BuildLightSlots({}, 0).size() == 2);
    CHECK(shader::LightTreeLeafCount(0) == 1);
    CHECK(shader::LightTreeLeafCount(1) == 1);
    CHECK(shader::LightTreeLeafCount(5) == 8);
    CHECK(shader::LightTreeLeafCount(8) == 8);
}

TEST_CASE("Light tree: a walk ends at each light as often as the chance it reports, and the chance backwards agrees")
{
    const std::vector<TestLight> lights = Corridor();
    const uint32_t count = uint32_t(lights.size());
    const std::vector<uint32_t> slots = SlotsByPosition(lights);
    const std::vector<shader::LightTreeNode> nodes = BuildTree(lights, slots);
    const uint32_t leaves = shader::LightTreeLeafCount(count);
    CHECK(nodes[1].power == doctest::Approx(37.f * 10.f + 400.f));

    const float3 at(20.f, 0.f, 0.f);
    const float3 up(0.f, 1.f, 0.f);
    std::vector<int> hits(count, 0);
    std::vector<float> chance(count, 0.f);
    const int draws = 400000;
    uint32_t rng = 12345u;
    for (int i = 0; i < draws; ++i)
    {
        const shader::LightTreePick pick = shader::LightTreeWalk(nodes.data(), leaves, at, up, up, false, rng);
        REQUIRE(pick.probability > 0.f);
        REQUIRE(pick.slot < count);
        ++hits[slots[pick.slot]];
        chance[slots[pick.slot]] = pick.probability;
    }
    float total = 0.f;
    for (uint32_t light = 0; light < count; ++light)
    {
        const float backwards = shader::LightTreeWalkProbability(nodes.data(), leaves, slots[count + light], at, up, up, false);
        total += backwards;
        if (hits[light] > 0)
            CHECK(backwards == doctest::Approx(chance[light]).epsilon(1e-4));
        const float expected = backwards * float(draws);
        CHECK(std::abs(float(hits[light]) - expected) < 6.f * std::sqrt(expected + 1.f) + 3.f);
    }
    CHECK(total == doctest::Approx(1.f).epsilon(1e-4));   // (every walk ends somewhere)

    // The torch nearest the point is likelier than the lamp 80 m off, though it has a fortieth of
    // its power: by power alone the lamp would win forty to one.
    uint32_t nearest = 0;
    for (uint32_t light = 1; light + 1 < count; ++light)
        if (std::abs(lights[light].position.x - at.x) < std::abs(lights[nearest].position.x - at.x))
            nearest = light;
    const float nearChance = shader::LightTreeWalkProbability(nodes.data(), leaves, slots[count + nearest], at, up, up, false);
    const float lampChance = shader::LightTreeWalkProbability(nodes.data(), leaves, slots[count + (count - 1)], at, up, up, false);
    CHECK(nearChance > lampChance);

    // A slot with no light, and one past the end: no chance.
    if (leaves > count)
        CHECK(shader::LightTreeWalkProbability(nodes.data(), leaves, count, at, up, up, false) == 0.f);
    CHECK(shader::LightTreeWalkProbability(nodes.data(), leaves, leaves, at, up, up, false) == 0.f);
}

TEST_CASE("Light tree: lights behind a surface are never picked, unless it lets light through")
{
    // Three lights above a floor and three below it.
    std::vector<TestLight> lights;
    for (int i = 0; i < 3; ++i)
    {
        lights.push_back({ float3(float(i) * 3.f, 2.f, 1.f), 0.1f, 5.f });
        lights.push_back({ float3(float(i) * 3.f, -2.f, 1.f), 0.1f, 50.f });
    }
    const uint32_t count = uint32_t(lights.size());
    const std::vector<uint32_t> slots = SlotsByPosition(lights);
    const std::vector<shader::LightTreeNode> nodes = BuildTree(lights, slots);
    const uint32_t leaves = shader::LightTreeLeafCount(count);
    const float3 at(3.f, 0.f, 0.f);
    const float3 up(0.f, 1.f, 0.f);

    uint32_t rng = 99u;
    int below = 0;
    for (int i = 0; i < 20000; ++i)
    {
        const shader::LightTreePick pick = shader::LightTreeWalk(nodes.data(), leaves, at, up, up, false, rng);
        REQUIRE(pick.probability > 0.f);
        if (lights[slots[pick.slot]].position.y < 0.f)
            ++below;
    }
    CHECK(below == 0);
    for (uint32_t light = 0; light < count; ++light)
        if (lights[light].position.y < 0.f)
            CHECK(shader::LightTreeWalkProbability(nodes.data(), leaves, slots[count + light], at, up, up, false) == 0.f);

    // A leaf lets light through: the lights below count again (and, being brighter, are likelier).
    below = 0;
    for (int i = 0; i < 20000; ++i)
        if (lights[slots[shader::LightTreeWalk(nodes.data(), leaves, at, up, up, true, rng).slot]].position.y < 0.f)
            ++below;
    CHECK(below > 10000);

    // A bent shading normal: a light under the shading normal's plane but above the real surface's
    // is still picked (only what is behind both is left out).
    const float3 bent = normalize(float3(1.f, 0.2f, 0.f));
    const std::vector<TestLight> side = { { float3(-5.f, 0.5f, 0.f), 0.1f, 5.f }, { float3(5.f, 3.f, 0.f), 0.1f, 5.f } };
    const std::vector<uint32_t> sideSlots = SlotsByPosition(side);
    const std::vector<shader::LightTreeNode> sideNodes = BuildTree(side, sideSlots);
    CHECK(shader::LightTreeWalkProbability(sideNodes.data(), 2, sideSlots[2 + 0], float3(0.f), bent, up, false) > 0.f);
    CHECK(shader::LightTreeWalkProbability(sideNodes.data(), 2, sideSlots[2 + 0], float3(0.f), bent, bent, false) == 0.f);
    CHECK(shader::LightTreeWalkProbability(sideNodes.data(), 2, sideSlots[2 + 1], float3(0.f), bent, bent, false) == 1.f);

    // No light with any power: nothing to pick, not a wrong light.
    const std::vector<TestLight> dark = { { float3(0.f, 2.f, 0.f), 0.1f, 0.f }, { float3(1.f, 2.f, 0.f), 0.1f, 0.f } };
    const std::vector<shader::LightTreeNode> darkNodes = BuildTree(dark, SlotsByPosition(dark));
    CHECK(shader::LightTreeWalk(darkNodes.data(), 2, at, up, up, false, rng).probability == 0.f);
    CHECK(shader::LightTreeWalk(darkNodes.data() , 1, at, up, up, false, rng).probability == 0.f);
}

TEST_CASE("Light tree: light estimated from it is right on average, and less noisy than by power among near lights")
{
    // What OwnLights.hlsli does with the lights of the list, on the CPU with point lights: a few
    // candidates (the tree's, with LIGHT_TREE_POWER_SHARE of them from the power table), each
    // weighed by what it gives over its chance, one kept; against the same with every candidate
    // from the power table, and against the sum over every light.
    const std::vector<TestLight> lights = Corridor();
    const uint32_t count = uint32_t(lights.size());
    const std::vector<uint32_t> slots = SlotsByPosition(lights);
    const std::vector<shader::LightTreeNode> nodes = BuildTree(lights, slots);
    const uint32_t leaves = shader::LightTreeLeafCount(count);
    std::vector<float> cdf;
    float running = 0.f;
    for (const TestLight& light : lights)
        cdf.push_back(running += light.power);

    const float3 up(0.f, 1.f, 0.f);
    const float share = float(LIGHT_TREE_POWER_SHARE);
    const int candidates = 4;
    for (const float x : { 3.f, 41.f, 77.f, 99.f })
    {
        const float3 at(x, 0.f, 0.4f);
        float truth = 0.f;
        for (const TestLight& light : lights)
            truth += Arriving(light, at);

        const auto estimate = [&](bool tree, uint32_t& rng)
        {
            float sum = 0.f;
            float kept = 0.f;   // the kept candidate's own value
            for (int c = 0; c < candidates; ++c)
            {
                uint32_t light = 0;
                float chance = 0.f;
                const float which = shader::LightTreeRandom(rng);
                if (tree && which >= share)
                {
                    const shader::LightTreePick pick = shader::LightTreeWalk(nodes.data(), leaves, at, up, up, false, rng);
                    if (!(pick.probability > 0.f))
                        continue;
                    light = slots[pick.slot];
                }
                else
                    light = shader::PickLightMixed(cdf.data(), count, shader::LightTreeRandom(rng), float(LIGHT_PICK_UNIFORM_SHARE)).index;
                const float byPower = shader::LightPickProbabilityMixed(cdf.data(), count, light, float(LIGHT_PICK_UNIFORM_SHARE));
                chance = tree
                    ? share * byPower + (1.f - share) * shader::LightTreeWalkProbability(nodes.data(), leaves, slots[count + light], at, up, up, false)
                    : byPower;
                const float value = Arriving(lights[light], at);
                const float weight = value / (float(candidates) * chance);
                if (!(weight > 0.f))
                    continue;
                sum += weight;
                if (shader::LightTreeRandom(rng) * sum < weight)
                    kept = value;
            }
            // (The kept light's value times the sum of weights over its value: the sum itself here,
            // as the value and the score it was kept by are the same thing.)
            return kept > 0.f ? sum : 0.f;
        };

        const int runs = 200000;
        double meanTree = 0, meanPower = 0, squareTree = 0, squarePower = 0;
        uint32_t rngTree = 1u + uint32_t(x), rngPower = 77u + uint32_t(x);
        for (int i = 0; i < runs; ++i)
        {
            const double t = estimate(true, rngTree);
            const double p = estimate(false, rngPower);
            meanTree += t;
            squareTree += t * t;
            meanPower += p;
            squarePower += p * p;
        }
        meanTree /= runs;
        meanPower /= runs;
        const double varianceTree = squareTree / runs - meanTree * meanTree;
        const double variancePower = squarePower / runs - meanPower * meanPower;
        CAPTURE(x);
        CHECK(meanTree == doctest::Approx(truth).epsilon(0.02));
        CHECK(meanPower == doctest::Approx(truth).epsilon(0.03));
        // Among the torches the tree is far less noisy; beside the big lamp, where power alone
        // already picks well, it must at least not be much worse.
        if (x < 90.f)
            CHECK(varianceTree < 0.5 * variancePower);
        else
            CHECK(varianceTree < 2.0 * variancePower);
    }
}

TEST_CASE("Light tree: its random numbers are spread evenly and differ between seeds")
{
    uint32_t a = 1u, b = 2u;
    double sum = 0;
    int same = 0;
    std::vector<int> buckets(16, 0);
    const int draws = 160000;
    for (int i = 0; i < draws; ++i)
    {
        const float u = shader::LightTreeRandom(a);
        const float v = shader::LightTreeRandom(b);
        REQUIRE(u >= 0.f);
        REQUIRE(u < 1.f);
        sum += u;
        ++buckets[size_t(u * 16.f)];
        if (u == v)
            ++same;
    }
    CHECK(sum / draws == doctest::Approx(0.5).epsilon(0.01));
    for (int count : buckets)
        CHECK(std::abs(count - draws / 16) < 600);
    CHECK(same < 10);
}
