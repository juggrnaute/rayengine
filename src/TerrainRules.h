// RayEngine - terrain rules (terrain T4, decision 0008): how much a layer covers the layers below
// it at each spot, worked out from the ground (height, slope, the way it faces, curvature), noise
// and images. Plain data on the CPU, no GPU, so the tests cover it; the viewer turns the results
// into the textures the Terrain shader reads as each layer's weight.
//
// A rule is a list of filters. Each reads one input, shapes it into 0 (no) to 1 (yes) by a range
// with soft edges, and meets the filters above it by its combine. The same rules will decide grass
// and trees later (spec 02: one rules system for all of it).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "TerrainContent.h"
#include "TerrainEdits.h"
#include "TerrainNoise.h"

#include <json/json.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    enum class RuleInput
    {
        Height,     // metres above the Terrain's position
        Slope,      // degrees, 0 flat to 90 sheer
        Direction,  // degrees the slope faces: 0 towards -Z (a heightmap's top), 90 towards +X
        Curvature,  // -1 in hollows to 1 on ridges, measured over `size` metres
        Noise,      // 0 to 1
        Map,        // 0 to 1, an image stretched over the terrain
        Layer,      // 0 to 1, how much of a terrain layer shows (grass only, decision 0009): `map` holds it; none reads 0
        Unknown,    // a newer engine's: left out (as if it weren't there)
    };
    enum class RuleCombine { Multiply, Max, Min, Add, Subtract };

    struct RuleFilter
    {
        RuleInput input = RuleInput::Height;
        float min = 0.f, max = 1.f;
        float fade = 0.f;               // in the input's units; 0: a hard edge
        bool invert = false;
        RuleCombine combine = RuleCombine::Multiply;
        float strength = 1.f;           // 0 as if it weren't there, 1 fully
        float size = 20.f;              // Curvature: metres it's measured over
        NoiseSettings noise;            // Noise
        const HeightImage* map = nullptr;   // Map (none: left out, as if it weren't there); Layer (none: 0)
        bool raw = false;               // the value itself, unshaped (a T1 Weight Map: white covers, grey partly)
    };

    // One layer's rule. The first layer covers everywhere; after it, a layer without filters covers
    // nothing (adding a layer doesn't hide the ones below until it's given a rule or a Weight Map),
    // and so does one whose filters all can't be read (unknown inputs, Maps without images).
    struct LayerRule
    {
        bool coversAll = false;
        std::vector<RuleFilter> filters;
    };

    // A filter's shape: how much `value` (in the input's units) counts, 0 to 1. Direction's range
    // wraps round (min 315, max 45: facing about -Z).
    float RuleShape(const RuleFilter& filter, float value);

    // The ground at a spot (u, v: 0 to 1 across the terrain, v = 0 along its -Z edge), read between
    // height samples.
    struct GroundAt
    {
        float height = 0.f;         // metres
        float slope = 0.f;          // degrees
        float direction = 0.f;      // degrees, 0 to 360
    };
    GroundAt SampleGround(const TerrainShape& shape, const std::vector<float>& heights, float u, float v);
    // Curvature at (u, v) over `size` metres: -1 hollow to 1 ridge.
    float SampleCurvature(const TerrainShape& shape, const std::vector<float>& heights, float u, float v, float size);

    // How much the layer covers at (u, v), 0 to 1.
    float EvaluateRule(const LayerRule& rule, const TerrainShape& shape, const std::vector<float>& heights, float u, float v);

    // The layer's weights at `resolution` x `resolution` texels (texel centres; row 0 along the -Z
    // edge, as a heightmap's top row), 0 to 255, for the texels in `texels` (the rest left as they
    // are; `weights` sized to fit when it isn't). Worked out on the computer's cores.
    void EvaluateLayerWeights(const LayerRule& rule, const TerrainShape& shape, const std::vector<float>& heights,
        int resolution, const SampleRect& texels, std::vector<uint8_t>& weights);

    // The texels a change of height samples [x0, x1) x [z0, z1) can move, with `reach` metres
    // around (the rules' largest curvature size: a bump changes the curvature that far away).
    SampleRect TexelsAffected(const TerrainShape& shape, int resolution, int x0, int z0, int x1, int z1, float reach);

    // A layer entry's rule (its Weight Map first, if it has one, then its Rules), as the component
    // holds it (ListField-mended). `image(guid)` gives a texture's grey levels (null: none or
    // unreadable). `unknown` collects filters whose input this engine doesn't know.
    LayerRule ReadLayerRule(const Json::Value& layer, bool first,
        const std::function<const HeightImage*(const std::string& guid)>& image, std::vector<std::string>* unknown = nullptr);
    // The weight textures' texels a side for a Splat Resolution: the power of two at or above it
    // (16 to 8192), so every mip level halves exactly. The paint brush paints at this size too.
    int TerrainWeightResolution(int splatResolution);
    // Reads a rule's filters from a `rules` list (decision 0008) into `rule`. `layer(id)`, when given,
    // reads Layer filters (grass, decision 0009: how much of the layer with that id shows; null when
    // it's gone, which reads 0); without it a Layer filter is unknown.
    void ReadRuleFilters(const Json::Value& rules, LayerRule& rule,
        const std::function<const HeightImage*(const std::string& guid)>& image,
        const std::function<const HeightImage*(const std::string& layerId)>& layer, std::vector<std::string>* unknown);
    // How far the rule's curvature filters reach, in metres (0 without any).
    float RuleReach(const LayerRule& rule);
}
