// RayEngine - terrain rules (terrain T4, decision 0008).
// Copyright (c) 2026 RayEngine contributors.

#include "TerrainRules.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        constexpr float kDegrees = 57.29578f;

        float Smooth(float t)
        {
            t = std::clamp(t, 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        }

        float HeightBetween(const std::vector<float>& heights, int n, float x, float z);

        // Heights past the terrain's edge continue its slope there (mirrored about the edge sample),
        // so slope and curvature near the edge read the ground, not a cliff or a flat that isn't there.
        float HeightBeyond(const std::vector<float>& heights, int n, float x, float z)
        {
            const float last = float(n - 1);
            float sx = x, sz = z, ex = x, ez = z;
            if (x < 0.f) { sx = -x; ex = 0.f; }
            else if (x > last) { sx = 2.f * last - x; ex = last; }
            if (z < 0.f) { sz = -z; ez = 0.f; }
            else if (z > last) { sz = 2.f * last - z; ez = last; }
            if (sx == x && sz == z)
                return HeightBetween(heights, n, x, z);
            return 2.f * HeightBetween(heights, n, ex, ez) - HeightBetween(heights, n, sx, sz);
        }

        // Heights read between samples, x and z in samples.
        float HeightBetween(const std::vector<float>& heights, int n, float x, float z)
        {
            x = std::clamp(x, 0.f, float(n - 1));
            z = std::clamp(z, 0.f, float(n - 1));
            const int x0 = std::min(int(x), n - 2), z0 = std::min(int(z), n - 2);
            const float fx = x - float(x0), fz = z - float(z0);
            const float* row0 = &heights[size_t(z0) * size_t(n)];
            const float* row1 = row0 + n;
            const float a = row0[x0] + (row0[x0 + 1] - row0[x0]) * fx;
            const float b = row1[x0] + (row1[x0 + 1] - row1[x0]) * fx;
            return a + (b - a) * fz;
        }
    }

    float RuleShape(const RuleFilter& filter, float value)
    {
        if (filter.raw)
            return std::clamp(filter.invert ? 1.f - value : value, 0.f, 1.f);
        float outside = 0.f;   // how far outside the range, in the input's units
        if (filter.input == RuleInput::Direction)
        {
            // Round the circle: a range from min to max going clockwise (wrapping past 360).
            auto wrap = [](float a) { return a - 360.f * std::floor(a / 360.f); };
            const float v = wrap(value), lo = wrap(filter.min), span = std::clamp(filter.max - filter.min < 0.f
                ? filter.max - filter.min + 360.f : filter.max - filter.min, 0.f, 360.f);
            const float along = wrap(v - lo);
            if (along > span)
                outside = std::min(along - span, 360.f - along);
        }
        else if (value < filter.min)
            outside = filter.min - value;
        else if (value > filter.max)
            outside = value - filter.max;
        float shape = outside <= 0.f ? 1.f : filter.fade > 0.f ? 1.f - Smooth(outside / filter.fade) : 0.f;
        if (filter.invert)
            shape = 1.f - shape;
        return shape;
    }

    GroundAt SampleGround(const TerrainShape& shape, const std::vector<float>& heights, float u, float v)
    {
        const int n = shape.resolution;
        GroundAt g;
        if (n < 2 || heights.size() != size_t(n) * size_t(n))
            return g;
        const float x = u * float(n - 1), z = v * float(n - 1);
        g.height = HeightBetween(heights, n, x, z);
        // The slope from a sample either side (metres per metre).
        const float dx = shape.width / float(n - 1), dz = shape.length / float(n - 1);
        const float gx = (HeightBeyond(heights, n, x + 1.f, z) - HeightBeyond(heights, n, x - 1.f, z)) / (2.f * dx);
        const float gz = (HeightBeyond(heights, n, x, z + 1.f) - HeightBeyond(heights, n, x, z - 1.f)) / (2.f * dz);
        g.slope = std::atan(std::sqrt(gx * gx + gz * gz)) * kDegrees;
        // The way it faces: downhill, 0 towards -Z, 90 towards +X.
        float facing = std::atan2(-gx, gz) * kDegrees;
        if (facing < 0.f)
            facing += 360.f;
        g.direction = facing;
        return g;
    }

    float SampleCurvature(const TerrainShape& shape, const std::vector<float>& heights, float u, float v, float size)
    {
        const int n = shape.resolution;
        if (n < 2 || heights.size() != size_t(n) * size_t(n) || size <= 0.f)
            return 0.f;
        const float x = u * float(n - 1), z = v * float(n - 1);
        const float sx = size / (shape.width / float(n - 1)), sz = size / (shape.length / float(n - 1));
        const float h = HeightBetween(heights, n, x, z);
        const float around = 0.25f * (HeightBeyond(heights, n, x - sx, z) + HeightBeyond(heights, n, x + sx, z)
            + HeightBeyond(heights, n, x, z - sz) + HeightBeyond(heights, n, x, z + sz));
        // Higher than its surroundings: a ridge (towards 1); lower: a hollow. A rise of a quarter of
        // the size above its surroundings reads as about 0.76.
        return std::tanh(4.f * (h - around) / size);
    }

    float EvaluateRule(const LayerRule& rule, const TerrainShape& shape, const std::vector<float>& heights, float u, float v)
    {
        if (rule.coversAll)
            return 1.f;
        if (rule.filters.empty())
            return 0.f;
        float result = 1.f;
        bool started = false;   // (a filter has set the result: filters that can't be read are left out)
        bool groundRead = false;
        GroundAt ground;
        for (size_t i = 0; i < rule.filters.size(); ++i)
        {
            const RuleFilter& f = rule.filters[i];
            if (f.input == RuleInput::Unknown || (f.input == RuleInput::Map && !f.map))
                continue;   // (a newer engine's input, a Map without its image: as if it weren't there)
            // Nothing this filter says can change the result (0 multiplied, 1 or'd): not read at all
            // (steep-and-noisy rock skips its noise on flat ground).
            if (started && ((result <= 0.f && (f.combine == RuleCombine::Multiply || f.combine == RuleCombine::Min))
                    || (result >= 1.f && f.combine == RuleCombine::Max)))
                continue;
            float value = 1.f;
            bool known = true;
            switch (f.input)
            {
            case RuleInput::Height:
            case RuleInput::Slope:
            case RuleInput::Direction:
                if (!groundRead)
                {
                    ground = SampleGround(shape, heights, u, v);
                    groundRead = true;
                }
                value = f.input == RuleInput::Height ? ground.height : f.input == RuleInput::Slope ? ground.slope : ground.direction;
                break;
            case RuleInput::Curvature:
                value = SampleCurvature(shape, heights, u, v, f.size);
                break;
            case RuleInput::Noise:
                value = TerrainNoise(f.noise, u * shape.width, v * shape.length);
                break;
            case RuleInput::Map:
                if (f.map)
                {
                    // (An imported image: lying as a heightmap does, as seen in the Top view.)
                    float imageU, imageV;
                    TerrainImageUv(u, v, imageU, imageV);
                    value = SampleHeightImage(*f.map, imageU, imageV);
                }
                else
                    known = false;
                break;
            case RuleInput::Layer:   // (a layer that's gone shows nowhere)
                value = f.map ? SampleHeightImage(*f.map, u, v) : 0.f;
                break;
            case RuleInput::Unknown:
                known = false;
                break;
            }
            float shaped = known ? RuleShape(f, value) : 1.f;
            if (known && f.input == RuleInput::Direction)
            {
                // Flat ground faces no way: it passes, the rule taking hold as the ground tilts.
                shaped = 1.f + (shaped - 1.f) * Smooth((ground.slope - 0.5f) / 2.5f);
            }
            const float strength = std::clamp(f.strength, 0.f, 1.f);
            float combined = shaped;
            if (started)
                switch (f.combine)
                {
                case RuleCombine::Multiply: combined = result * shaped; break;
                case RuleCombine::Max: combined = std::max(result, shaped); break;
                case RuleCombine::Min: combined = std::min(result, shaped); break;
                case RuleCombine::Add: combined = std::min(result + shaped, 1.f); break;
                case RuleCombine::Subtract: combined = std::max(result - shaped, 0.f); break;
                }
            result = result + (combined - result) * strength;
            started = true;
        }
        return started ? std::clamp(result, 0.f, 1.f) : 0.f;   // (no filter that could be read: covers nothing)
    }

    void EvaluateLayerWeights(const LayerRule& rule, const TerrainShape& shape, const std::vector<float>& heights,
        int resolution, const SampleRect& texels, std::vector<uint8_t>& weights)
    {
        if (resolution < 1)
            return;
        const size_t count = size_t(resolution) * size_t(resolution);
        if (weights.size() != count)
            weights.assign(count, 0);
        const int x0 = std::clamp(texels.x0, 0, resolution), x1 = std::clamp(texels.x1, 0, resolution);
        const int z0 = std::clamp(texels.z0, 0, resolution), z1 = std::clamp(texels.z1, 0, resolution);
        if (x0 >= x1 || z0 >= z1)
            return;
        // (Noise read at the texels' spacing: finer octaves would only speckle.)
        LayerRule sampled = rule;
        const float texel = std::min(shape.width, shape.length) / float(resolution);
        for (RuleFilter& f : sampled.filters)
            f.noise.spacing = texel;
        ParallelRows(z1 - z0, [&](int first, int last) {
            for (int z = z0 + first; z < z0 + last; ++z)
            {
                const float v = (float(z) + 0.5f) / float(resolution);
                for (int x = x0; x < x1; ++x)
                {
                    const float u = (float(x) + 0.5f) / float(resolution);
                    const float w = EvaluateRule(sampled, shape, heights, u, v);
                    weights[size_t(z) * size_t(resolution) + size_t(x)] = uint8_t(std::lround(w * 255.f));
                }
            }
        });
    }

    SampleRect TexelsAffected(const TerrainShape& shape, int resolution, int x0, int z0, int x1, int z1, float reach)
    {
        const int n = std::max(shape.resolution, 2);
        // Sample i lies at i / (n - 1) across; texel t's centre at (t + 0.5) / resolution. One sample
        // more around (slopes read a sample either side), and the reach.
        const float perSample = float(resolution) / float(n - 1);
        const float reachTexels = reach / std::max(std::min(shape.width, shape.length) / float(resolution), 1e-6f);
        SampleRect r;
        r.x0 = int(std::floor((float(x0) - 2.f) * perSample - reachTexels));
        r.z0 = int(std::floor((float(z0) - 2.f) * perSample - reachTexels));
        r.x1 = int(std::ceil((float(x1) + 1.f) * perSample + reachTexels)) + 1;
        r.z1 = int(std::ceil((float(z1) + 1.f) * perSample + reachTexels)) + 1;
        r.x0 = std::clamp(r.x0, 0, resolution);
        r.z0 = std::clamp(r.z0, 0, resolution);
        r.x1 = std::clamp(r.x1, 0, resolution);
        r.z1 = std::clamp(r.z1, 0, resolution);
        return r;
    }

    LayerRule ReadLayerRule(const Json::Value& layer, bool first,
        const std::function<const HeightImage*(const std::string& guid)>& image, std::vector<std::string>* unknown)
    {
        LayerRule rule;
        if (first)
        {
            rule.coversAll = true;
            return rule;
        }
        auto text = [](const Json::Value& v, const char* field) { return v[field].isString() ? v[field].asString() : std::string(); };
        // A T1 Weight Map: the first filter, as it is (white covers, grey partly).
        const std::string weight = text(layer, "weight");
        if (!weight.empty())
        {
            RuleFilter map;
            map.input = RuleInput::Map;
            map.raw = true;
            map.map = image(weight);
            if (map.map)
                rule.filters.push_back(map);
        }
        ReadRuleFilters(layer["rules"], rule, image, nullptr, unknown);
        return rule;
    }

    void ReadRuleFilters(const Json::Value& rules, LayerRule& rule,
        const std::function<const HeightImage*(const std::string& guid)>& image,
        const std::function<const HeightImage*(const std::string& layerId)>& layer, std::vector<std::string>* unknown)
    {
        auto text = [](const Json::Value& v, const char* field) { return v[field].isString() ? v[field].asString() : std::string(); };
        auto number = [](const Json::Value& v, const char* field, float fallback) { return v[field].isNumeric() ? v[field].asFloat() : fallback; };
        if (!rules.isArray())
            return;
        for (const Json::Value& entry : rules)
        {
            RuleFilter f;
            const std::string input = text(entry, "input");
            f.input = input == "Height" ? RuleInput::Height : input == "Slope" ? RuleInput::Slope
                : input == "Direction" ? RuleInput::Direction : input == "Curvature" ? RuleInput::Curvature
                : input == "Noise" ? RuleInput::Noise : input == "Map" ? RuleInput::Map
                : input == "Layer" && layer ? RuleInput::Layer : RuleInput::Unknown;
            if (f.input == RuleInput::Unknown && unknown)
                unknown->push_back(input);
            f.min = number(entry, "min", 0.f);
            f.max = number(entry, "max", 1.f);
            f.fade = std::max(number(entry, "fade", 0.f), 0.f);
            f.invert = entry["invert"].isBool() && entry["invert"].asBool();
            const std::string combine = text(entry, "combine");
            f.combine = combine == "Max" ? RuleCombine::Max : combine == "Min" ? RuleCombine::Min : combine == "Add" ? RuleCombine::Add
                : combine == "Subtract" ? RuleCombine::Subtract : RuleCombine::Multiply;
            f.strength = number(entry, "strength", 1.f);
            f.size = std::max(number(entry, "size", 20.f), 0.1f);
            const float noiseSize = f.size;
            if (f.input == RuleInput::Curvature)   // (a brush re-works the weights this far around it)
                f.size = std::min(f.size, 500.f);
            const std::string style = text(entry, "style");
            f.noise.style = style == "Ridged" ? NoiseStyle::Ridged : style == "Billow" ? NoiseStyle::Billow : NoiseStyle::Fractal;
            f.noise.size = noiseSize;
            f.noise.seed = uint32_t(std::clamp(number(entry, "seed", 0.f), 0.f, 1.0e9f));
            f.noise.octaves = int(std::clamp(number(entry, "octaves", 4.f), 1.f, 12.f));
            if (f.input == RuleInput::Map)
            {
                const std::string map = text(entry, "map");
                f.map = map.empty() ? nullptr : image(map);
            }
            else if (f.input == RuleInput::Layer)
            {
                const std::string id = text(entry, "layer");
                f.map = id.empty() ? nullptr : layer(id);
            }
            rule.filters.push_back(f);
        }
    }

    float RuleReach(const LayerRule& rule)
    {
        float reach = 0.f;
        for (const RuleFilter& f : rule.filters)
            if (f.input == RuleInput::Curvature)
                reach = std::max(reach, f.size);
        return reach;
    }

    int TerrainWeightResolution(int splatResolution)
    {
        int resolution = 16;
        while (resolution < splatResolution && resolution < 8192)
            resolution *= 2;
        return resolution;
    }
}
