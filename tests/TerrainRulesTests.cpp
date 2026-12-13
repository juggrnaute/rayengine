// RayEngine tests - terrain rules (terrain T4, decision 0008).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TerrainRules.h"
#include "scene/ValueComponents.h"
#include "TestFiles.h"

#include <cmath>

using namespace ray;

namespace
{
    // A 100 m terrain whose height rises along +X at `rise` metres per metre (a ramp facing -X).
    std::vector<float> Ramp(const TerrainShape& shape, float rise)
    {
        std::vector<float> heights(size_t(shape.resolution) * size_t(shape.resolution));
        for (int z = 0; z < shape.resolution; ++z)
            for (int x = 0; x < shape.resolution; ++x)
                heights[size_t(z) * size_t(shape.resolution) + size_t(x)] = float(x) * shape.width / float(shape.resolution - 1) * rise;
        return heights;
    }

    TerrainShape Shape()
    {
        TerrainShape shape;
        shape.width = shape.length = 100.f;
        shape.height = 200.f;
        shape.resolution = 101;
        return shape;
    }

    RuleFilter Filter(RuleInput input, float min, float max, float fade)
    {
        RuleFilter f;
        f.input = input;
        f.min = min;
        f.max = max;
        f.fade = fade;
        return f;
    }
}

TEST_CASE("Rule shapes: full inside the range, fading over Fade outside it, nothing beyond; Invert; Direction wraps round")
{
    const RuleFilter f = Filter(RuleInput::Height, 10.f, 20.f, 5.f);
    CHECK(RuleShape(f, 15.f) == 1.f);
    CHECK(RuleShape(f, 10.f) == 1.f);
    CHECK(RuleShape(f, 22.5f) == doctest::Approx(0.5f));
    CHECK(RuleShape(f, 26.f) == 0.f);
    CHECK(RuleShape(f, 7.5f) == doctest::Approx(0.5f));
    RuleFilter hard = f;
    hard.fade = 0.f;
    CHECK(RuleShape(hard, 20.01f) == 0.f);
    RuleFilter inverted = f;
    inverted.invert = true;
    CHECK(RuleShape(inverted, 15.f) == 0.f);
    CHECK(RuleShape(inverted, 30.f) == 1.f);
    // Facing about -Z: 315 to 45 degrees, round through 0.
    const RuleFilter north = Filter(RuleInput::Direction, 315.f, 45.f, 10.f);
    CHECK(RuleShape(north, 0.f) == 1.f);
    CHECK(RuleShape(north, 350.f) == 1.f);
    CHECK(RuleShape(north, 50.f) == doctest::Approx(0.5f));
    CHECK(RuleShape(north, 180.f) == 0.f);
    CHECK(RuleShape(north, 310.f) == doctest::Approx(0.5f));
}

TEST_CASE("The ground: height, slope in degrees and the way it faces, from the heights; curvature's sign")
{
    const TerrainShape shape = Shape();
    const std::vector<float> ramp = Ramp(shape, 1.f);   // 45 degrees, rising along +X: faces -X
    const GroundAt g = SampleGround(shape, ramp, 0.5f, 0.5f);
    CHECK(g.height == doctest::Approx(50.f));
    CHECK(g.slope == doctest::Approx(45.f).epsilon(0.01));
    CHECK(g.direction == doctest::Approx(270.f).epsilon(0.01));
    // Rising along +Z instead: faces -Z (0 degrees).
    std::vector<float> north(ramp.size());
    for (int z = 0; z < shape.resolution; ++z)
        for (int x = 0; x < shape.resolution; ++x)
            north[size_t(z) * 101 + size_t(x)] = float(z);
    CHECK(SampleGround(shape, north, 0.5f, 0.5f).direction == doctest::Approx(0.f).epsilon(0.01));
    // A bump is a ridge (positive), a dip a hollow; a plane neither.
    std::vector<float> bump(ramp.size(), 0.f), dip(ramp.size(), 10.f);
    for (int z = 0; z < 101; ++z)
        for (int x = 0; x < 101; ++x)
        {
            const float d = std::hypot(float(x - 50), float(z - 50));
            bump[size_t(z) * 101 + size_t(x)] = std::max(0.f, 10.f - d);
            dip[size_t(z) * 101 + size_t(x)] = std::min(10.f, d);
        }
    CHECK(SampleCurvature(shape, bump, 0.5f, 0.5f, 5.f) > 0.5f);
    CHECK(SampleCurvature(shape, dip, 0.5f, 0.5f, 5.f) < -0.5f);
    CHECK(SampleCurvature(shape, ramp, 0.5f, 0.5f, 5.f) == doctest::Approx(0.f).epsilon(0.001));
}

TEST_CASE("Rules: the first layer covers everywhere, a later one without filters nowhere; filters combine; Strength")
{
    const TerrainShape shape = Shape();
    const std::vector<float> ramp = Ramp(shape, 1.f);   // height = x metres
    LayerRule first;
    first.coversAll = true;
    CHECK(EvaluateRule(first, shape, ramp, 0.3f, 0.3f) == 1.f);
    LayerRule none;
    CHECK(EvaluateRule(none, shape, ramp, 0.3f, 0.3f) == 0.f);

    // High (above 60 m), or (Max) steep: the ramp is 45 degrees everywhere, so all of it.
    LayerRule high;
    high.filters.push_back(Filter(RuleInput::Height, 60.f, 1000.f, 0.f));
    CHECK(EvaluateRule(high, shape, ramp, 0.3f, 0.5f) == 0.f);
    CHECK(EvaluateRule(high, shape, ramp, 0.8f, 0.5f) == 1.f);
    LayerRule highOrSteep = high;
    RuleFilter steep = Filter(RuleInput::Slope, 30.f, 90.f, 0.f);
    steep.combine = RuleCombine::Max;
    highOrSteep.filters.push_back(steep);
    CHECK(EvaluateRule(highOrSteep, shape, ramp, 0.3f, 0.5f) == 1.f);
    // High and (Multiply) flat: nowhere on the ramp.
    LayerRule highAndFlat = high;
    RuleFilter flat = Filter(RuleInput::Slope, 0.f, 10.f, 0.f);
    highAndFlat.filters.push_back(flat);
    CHECK(EvaluateRule(highAndFlat, shape, ramp, 0.8f, 0.5f) == 0.f);
    // At half Strength the flat filter only halves it; at 0 it's as if it weren't there.
    highAndFlat.filters[1].strength = 0.5f;
    CHECK(EvaluateRule(highAndFlat, shape, ramp, 0.8f, 0.5f) == doctest::Approx(0.5f));
    highAndFlat.filters[1].strength = 0.f;
    CHECK(EvaluateRule(highAndFlat, shape, ramp, 0.8f, 0.5f) == 1.f);
    // Subtract takes away; an input this engine doesn't know counts as 1 (no effect when multiplied).
    LayerRule minus = high;
    RuleFilter all = Filter(RuleInput::Height, -1000.f, 1000.f, 0.f);
    all.combine = RuleCombine::Subtract;
    minus.filters.push_back(all);
    CHECK(EvaluateRule(minus, shape, ramp, 0.8f, 0.5f) == 0.f);
    LayerRule unknown = high;
    unknown.filters.push_back(Filter(RuleInput::Unknown, 0.f, 0.f, 0.f));
    CHECK(EvaluateRule(unknown, shape, ramp, 0.8f, 0.5f) == 1.f);
    // Direction on flat ground passes (it faces no way).
    LayerRule south;
    south.filters.push_back(Filter(RuleInput::Direction, 135.f, 225.f, 0.f));
    const std::vector<float> plain(ramp.size(), 5.f);
    CHECK(EvaluateRule(south, shape, plain, 0.5f, 0.5f) == 1.f);
    CHECK(EvaluateRule(south, shape, ramp, 0.5f, 0.5f) == 0.f);   // (the ramp faces 270)
}

TEST_CASE("Rule weights: a texture's worth at once or a rectangle of it; the same either way; the rectangle a change reaches")
{
    const TerrainShape shape = Shape();
    std::vector<float> heights = Ramp(shape, 0.5f);
    LayerRule rule;
    rule.filters.push_back(Filter(RuleInput::Height, 20.f, 1000.f, 5.f));
    RuleFilter noise = Filter(RuleInput::Noise, 0.4f, 1.f, 0.2f);
    noise.noise.size = 15.f;
    rule.filters.push_back(noise);
    std::vector<uint8_t> whole, parts;
    EvaluateLayerWeights(rule, shape, heights, 64, { 0, 0, 64, 64 }, whole);
    REQUIRE(whole.size() == 64 * 64);
    EvaluateLayerWeights(rule, shape, heights, 64, { 0, 0, 64, 30 }, parts);
    EvaluateLayerWeights(rule, shape, heights, 64, { 0, 30, 64, 64 }, parts);
    CHECK(parts == whole);
    CHECK(whole[10 * 64 + 2] == 0);          // (low ground: under 20 m)
    int some = 0;
    for (uint8_t w : whole)
        some += w > 0;
    CHECK(some > 0);

    // A change to samples 40..50 reaches the texels over them, a little around, and as far as the
    // largest curvature reaches.
    const SampleRect near = TexelsAffected(shape, 64, 40, 40, 50, 50, 0.f);
    CHECK(near.x0 <= 40 * 64 / 100);
    CHECK(near.x1 >= 50 * 64 / 100);
    CHECK(near.x1 < 40);
    const SampleRect far = TexelsAffected(shape, 64, 40, 40, 50, 50, 20.f);
    CHECK(far.x0 < near.x0);
    CHECK(far.x1 > near.x1);
}

TEST_CASE("A layer's rule as the component holds it: Weight Map first, then Rules; the first layer covers all; unknown inputs said")
{
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    const ValueField* layers = FindValueField(*type, "layers");
    REQUIRE(layers);
    REQUIRE(layers->entries);
    const ValueField* rulesField = nullptr;
    for (const ValueField& sub : *layers->entries)
        if (std::string(sub.name) == "rules")
            rulesField = &sub;
    REQUIRE(rulesField);
    REQUIRE(rulesField->entries);

    // A new rule entry: Height, with its range; changing the input to Slope sets a range in degrees.
    Json::Value rule = NewListEntry(*rulesField);
    CHECK(rule["input"].asString() == "Height");
    CHECK(rule["combine"].asString() == "Multiply");
    rule["input"] = "Slope";
    REQUIRE((*rulesField->entries)[0].choiceChanged);
    (*rulesField->entries)[0].choiceChanged(rule);
    CHECK(rule["min"].asDouble() == doctest::Approx(30.0));
    CHECK(rule["max"].asDouble() == doctest::Approx(90.0));

    // Mended on read: a rule missing fields gets them; an unknown input is kept.
    Json::Value layer = NewListEntry(*layers);
    Json::Value partial(Json::objectValue);
    partial["input"] = "Slope";
    Json::Value future(Json::objectValue);
    future["input"] = "Moisture";
    layer["rules"].append(partial);
    layer["rules"].append(future);
    Json::Value list(Json::arrayValue);
    list.append(layer);
    const Json::Value mended = MendList(*layers, list);
    REQUIRE(mended[0]["rules"].size() == 2);
    CHECK(mended[0]["rules"][0]["fade"].isNumeric());
    CHECK(mended[0]["rules"][0]["id"].isString());
    CHECK(mended[0]["rules"][1]["input"].asString() == "Moisture");

    HeightImage white;
    white.width = white.height = 1;
    white.values = { 1.f };
    std::vector<std::string> unknown;
    Json::Value withMap = mended[0];
    withMap["weight"] = "00000000000000000000000000000001";
    const LayerRule read = ReadLayerRule(withMap, false, [&](const std::string&) { return &white; }, &unknown);
    REQUIRE(read.filters.size() == 3);
    CHECK(read.filters[0].raw);                       // (the Weight Map, as it is)
    CHECK(read.filters[1].input == RuleInput::Slope);
    CHECK(read.filters[2].input == RuleInput::Unknown);
    CHECK(unknown == std::vector<std::string>{ "Moisture" });
    CHECK(ReadLayerRule(withMap, true, [&](const std::string&) { return &white; }).coversAll);
}

TEST_CASE("Rules at the terrain's edge read the ground there; filters that can't be read are left out; images read their first channel")
{
    const TerrainShape shape = Shape();
    const std::vector<float> ramp = Ramp(shape, 1.f);
    // A plain slope is neither ridge nor hollow, right up to its edges, and keeps its steepness there.
    CHECK(SampleCurvature(shape, ramp, 0.01f, 0.5f, 20.f) == doctest::Approx(0.f).epsilon(0.001));
    CHECK(SampleCurvature(shape, ramp, 0.99f, 0.99f, 20.f) == doctest::Approx(0.f).epsilon(0.001));
    CHECK(SampleGround(shape, ramp, 0.f, 0.f).slope == doctest::Approx(45.f).epsilon(0.01));

    // A Map with no image, or an input this engine doesn't know: as if it weren't there.
    LayerRule mapOnly;
    mapOnly.filters.push_back(Filter(RuleInput::Map, 0.5f, 1.f, 0.f));
    CHECK(EvaluateRule(mapOnly, shape, ramp, 0.5f, 0.5f) == 0.f);   // (nothing left: covers nothing)
    LayerRule unknownFirst;
    unknownFirst.filters.push_back(Filter(RuleInput::Unknown, 0.f, 0.f, 0.f));
    unknownFirst.filters.push_back(Filter(RuleInput::Height, 60.f, 1000.f, 0.f));
    CHECK(EvaluateRule(unknownFirst, shape, ramp, 0.8f, 0.5f) == 1.f);   // (Height starts the result)
    CHECK(EvaluateRule(unknownFirst, shape, ramp, 0.2f, 0.5f) == 0.f);

    // A pure red image reads as 1 (its first channel), not as red's share of grey.
    const test::TempFolder temp;
    const std::filesystem::path file = temp.Path() / "red.png";
    std::vector<uint8_t> red;
    for (int i = 0; i < 4; ++i)
        red.insert(red.end(), { 255, 0, 0 });
    REQUIRE(WritePng(file, 2, 2, 3, red));
    HeightImage image;
    std::string error;
    REQUIRE(ReadHeightImage(file, image, error));
    CHECK(image.values[0] == doctest::Approx(1.f));
}
