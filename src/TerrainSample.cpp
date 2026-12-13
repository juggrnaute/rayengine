// RayEngine - the terrain test scene (terrain T1, --create-terrain-sample): a 1 km Terrain from a
// heightmap the engine makes (hills round a valley, mountains behind), four layers (grass, dirt,
// rock, snow) with textures and weight maps the engine makes too, so the Terrain and its shader can
// be checked without any outside files. Test content only: plain noise, not art.
// Copyright (c) 2026 RayEngine contributors.

#include "ProjectContent.h"
#include "TerrainContent.h"

#include "assets/SurfaceShaders.h"
#include "project/AssetMeta.h"
#include "scene/SceneFiles.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // Value noise: a smooth random field, the same every time. `period` > 0 makes it repeat
        // every `period` units (tileable textures).
        float Hash(int x, int y, int seed)
        {
            uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(seed) * 2246822519u;
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            return float(h & 0xffffff) / float(0xffffff);
        }

        float ValueNoise(float x, float y, int seed, int period = 0)
        {
            const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
            const float fx = x - float(x0), fy = y - float(y0);
            const float sx = fx * fx * (3.f - 2.f * fx), sy = fy * fy * (3.f - 2.f * fy);
            auto at = [&](int ix, int iy) {
                if (period > 0)
                {
                    ix = ((ix % period) + period) % period;
                    iy = ((iy % period) + period) % period;
                }
                return Hash(ix, iy, seed);
            };
            const float a = at(x0, y0), b = at(x0 + 1, y0), c = at(x0, y0 + 1), d = at(x0 + 1, y0 + 1);
            return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
        }

        // Several octaves of it, 0 to about 1.
        float Fractal(float x, float y, int octaves, int seed, int period = 0)
        {
            float sum = 0.f, amplitude = 0.5f, total = 0.f;
            for (int i = 0; i < octaves; ++i)
            {
                sum += amplitude * ValueNoise(x, y, seed + i * 17, period);
                total += amplitude;
                x *= 2.f;
                y *= 2.f;
                period *= 2;
                amplitude *= 0.5f;
            }
            return sum / total;
        }

        // Sharp crests: mountains.
        float Ridged(float x, float y, int octaves, int seed)
        {
            float sum = 0.f, amplitude = 0.5f, total = 0.f;
            for (int i = 0; i < octaves; ++i)
            {
                const float n = 1.f - std::abs(ValueNoise(x, y, seed + i * 31) * 2.f - 1.f);
                sum += amplitude * n * n;
                total += amplitude;
                x *= 2.f;
                y *= 2.f;
                amplitude *= 0.5f;
            }
            return sum / total;
        }

        float Smooth(float edge0, float edge1, float x)
        {
            const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        }
    }

    // The sample's land, 0 to 1 of the terrain's Height, at (u, v) across the heightmap image (v = 0
    // at its top: the terrain's +Z side, the far side as the editor's camera first looks): rolling
    // hills, a valley winding across the middle, and mountains rising towards the far side.
    float TerrainSampleHeight(float u, float v)
    {
        const float hills = Fractal(u * 4.f, v * 4.f, 4, 11) * 0.14f;
        const float far = Smooth(0.62f, 0.12f, v);   // (0 near, 1 towards the far side)
        const float mountains = Ridged(u * 2.5f + 7.f, v * 2.5f + 3.f, 5, 23) * 0.8f * far;
        const float path = 0.66f + 0.05f * std::sin(u * 9.f);   // the valley's line
        const float valley = Smooth(0.f, 0.2f, std::abs(v - path));
        return std::clamp((0.04f + hills + mountains) * (0.35f + 0.65f * valley), 0.f, 1.f);
    }

    bool ProjectContent::CreateTerrainSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/TerrainTest.scene";
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        const std::string folder = "Textures/TerrainTest";
        for (const std::string& f : { folder, std::string("Prefabs/TerrainTest"), std::string("Scenes") })
            std::filesystem::create_directories(Absolute(f), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            if (!WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error))
                return false;
            if (write())
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };

        // The heightmap: 513 by 513, 16 bits (no steps on the slopes), as Unity's .r16.
        constexpr int kSide = 513;
        Guid heightmap;
        if (!ensure(folder + "/T_TerrainTest_Height.r16", [&]() {
                std::vector<uint16_t> samples(size_t(kSide) * kSide);
                for (int y = 0; y < kSide; ++y)
                    for (int x = 0; x < kSide; ++x)
                        samples[size_t(y) * kSide + size_t(x)] = uint16_t(std::lround(
                            TerrainSampleHeight(float(x) / float(kSide - 1), float(y) / float(kSide - 1)) * 65535.f));
                return WriteRawHeights(Absolute(folder + "/T_TerrainTest_Height.r16"), kSide, samples);
            }, heightmap))
            return false;

        // The weight maps, 512 by 512 over the terrain, from the land's slope and height (what rules
        // will do from step T4): dirt on gentle slopes and in the valley, rock on steep ones, snow high up.
        constexpr int kWeights = 512;
        constexpr float kWidth = 1000.f, kHeight = 600.f;
        auto slopeAt = [&](float u, float v) {
            const float e = 3.f / 512.f;   // (over 12 m: the land's slope, not every bump's)
            const float dx = (TerrainSampleHeight(u + e, v) - TerrainSampleHeight(u - e, v)) * kHeight / (2.f * e * kWidth);
            const float dz = (TerrainSampleHeight(u, v + e) - TerrainSampleHeight(u, v - e)) * kHeight / (2.f * e * kWidth);
            return std::atan(std::sqrt(dx * dx + dz * dz)) * 57.2958f;   // degrees
        };
        auto weightMap = [&](const std::string& name, const std::function<float(float, float, float, float)>& weight, Guid& guid) {
            const std::string path = folder + "/" + name;
            return ensure(path, [&]() {
                std::vector<uint8_t> pixels(size_t(kWeights) * kWeights);
                for (int y = 0; y < kWeights; ++y)
                    for (int x = 0; x < kWeights; ++x)
                    {
                        const float u = (float(x) + 0.5f) / kWeights, v = (float(y) + 0.5f) / kWeights;
                        const float w = weight(u, v, TerrainSampleHeight(u, v) * kHeight, slopeAt(u, v));
                        pixels[size_t(y) * kWeights + size_t(x)] = uint8_t(std::lround(std::clamp(w, 0.f, 1.f) * 255.f));
                    }
                return WritePng(Absolute(path), kWeights, kWeights, 1, pixels);
            }, guid);
        };
        Guid dirtWeight, rockWeight, snowWeight;
        if (!weightMap("T_TerrainTest_DirtWeight.png", [](float u, float v, float h, float slope) {
                    const float noise = Fractal(u * 40.f, v * 40.f, 4, 5);
                    return Smooth(14.f, 26.f, slope + noise * 10.f) + Smooth(40.f, 10.f, h) * Smooth(0.45f, 0.7f, noise);
                }, dirtWeight)
            || !weightMap("T_TerrainTest_RockWeight.png", [](float u, float v, float, float slope) {
                    return Smooth(26.f, 36.f, slope + (Fractal(u * 30.f, v * 30.f, 4, 9) - 0.5f) * 12.f);
                }, rockWeight)
            || !weightMap("T_TerrainTest_SnowWeight.png", [](float u, float v, float h, float slope) {
                    return Smooth(250.f, 310.f, h + (Fractal(u * 20.f, v * 20.f, 4, 13) - 0.5f) * 80.f) * Smooth(48.f, 38.f, slope);
                }, snowWeight))
            return false;

        // Each layer's textures, 512 by 512, repeating: a height field, and from it the colour, the
        // normal map and the ORM map.
        constexpr int kTexture = 512;
        struct LayerLook
        {
            const char* name;
            float3 dark, light;         // colour from low to high
            float roughness;
            std::function<float(float, float)> height;   // 0 to 1 at (x, y) in texels' units of 0..1, repeating
        };
        const LayerLook looks[] = {
            { "Grass", float3(0.10f, 0.17f, 0.05f), float3(0.26f, 0.36f, 0.12f), 0.85f,
                [](float x, float y) { return Fractal(x * 16.f, y * 16.f, 5, 41, 16); } },
            { "Dirt", float3(0.20f, 0.14f, 0.09f), float3(0.42f, 0.33f, 0.24f), 0.9f,
                [](float x, float y) {   // pebbles in soil
                    const float soil = Fractal(x * 8.f, y * 8.f, 4, 51, 8) * 0.4f;
                    const float stones = Smooth(0.55f, 0.75f, Fractal(x * 24.f, y * 24.f, 2, 53, 24));
                    return std::clamp(soil + stones * 0.6f, 0.f, 1.f);
                } },
            { "Rock", float3(0.18f, 0.17f, 0.16f), float3(0.50f, 0.48f, 0.45f), 0.75f,
                [](float x, float y) {   // blocky rock with cracks
                    const float blocks = Fractal(x * 4.f, y * 4.f, 5, 61, 4);
                    const float cracks = 1.f - std::pow(1.f - std::abs(Fractal(x * 10.f, y * 10.f, 3, 67, 10) * 2.f - 1.f), 8.f);
                    return std::clamp(blocks * 0.8f + 0.2f, 0.f, 1.f) * (0.35f + 0.65f * cracks);
                } },
            { "Snow", float3(0.75f, 0.78f, 0.82f), float3(0.93f, 0.95f, 0.98f), 0.5f,
                [](float x, float y) { return Fractal(x * 6.f, y * 6.f, 4, 71, 6); } },
        };
        struct LayerTextures
        {
            Guid color, normal, orm, height;
        };
        std::vector<LayerTextures> textures;
        for (const LayerLook& look : looks)
        {
            std::vector<float> h(size_t(kTexture) * kTexture);
            for (int y = 0; y < kTexture; ++y)
                for (int x = 0; x < kTexture; ++x)
                    h[size_t(y) * kTexture + size_t(x)] = look.height(float(x) / kTexture, float(y) / kTexture);
            auto at = [&](int x, int y) { return h[size_t((y + kTexture) % kTexture) * kTexture + size_t((x + kTexture) % kTexture)]; };
            LayerTextures layer;
            const std::string base = folder + "/T_TerrainTest_" + look.name;
            std::vector<uint8_t> pixels;
            if (!ensure(base + "_Color.png", [&]() {
                    pixels.assign(size_t(kTexture) * kTexture * 3, 0);
                    for (int y = 0; y < kTexture; ++y)
                        for (int x = 0; x < kTexture; ++x)
                        {
                            const float t = at(x, y);
                            const float3 c = look.dark + (look.light - look.dark) * t;
                            for (int k = 0; k < 3; ++k)   // (sRGB, as colour maps are)
                                pixels[(size_t(y) * kTexture + size_t(x)) * 3 + size_t(k)] = uint8_t(std::lround(std::pow(std::clamp((&c.x)[k], 0.f, 1.f), 1.f / 2.2f) * 255.f));
                        }
                    return WritePng(Absolute(base + "_Color.png"), kTexture, kTexture, 3, pixels);
                }, layer.color)
                || !ensure(base + "_Normal.png", [&]() {
                    // OpenGL-style (green towards the image's top), from the height's slopes.
                    pixels.assign(size_t(kTexture) * kTexture * 3, 0);
                    const float strength = 6.f;
                    for (int y = 0; y < kTexture; ++y)
                        for (int x = 0; x < kTexture; ++x)
                        {
                            const float nx = -(at(x + 1, y) - at(x - 1, y)) * strength;
                            const float ny = (at(x, y + 1) - at(x, y - 1)) * strength;
                            const float3 n = normalize(float3(nx, ny, 1.f));
                            for (int k = 0; k < 3; ++k)
                                pixels[(size_t(y) * kTexture + size_t(x)) * 3 + size_t(k)] = uint8_t(std::lround(((&n.x)[k] * 0.5f + 0.5f) * 255.f));
                        }
                    return WritePng(Absolute(base + "_Normal.png"), kTexture, kTexture, 3, pixels);
                }, layer.normal)
                || !ensure(base + "_ORM.png", [&]() {
                    // Occlusion darker in the low parts, roughness the layer's own, no metal.
                    pixels.assign(size_t(kTexture) * kTexture * 3, 0);
                    for (int y = 0; y < kTexture; ++y)
                        for (int x = 0; x < kTexture; ++x)
                        {
                            const float t = at(x, y);
                            uint8_t* p = &pixels[(size_t(y) * kTexture + size_t(x)) * 3];
                            p[0] = uint8_t(std::lround((0.6f + 0.4f * t) * 255.f));
                            p[1] = uint8_t(std::lround(std::clamp(look.roughness + (0.5f - t) * 0.1f, 0.f, 1.f) * 255.f));
                            p[2] = 0;
                        }
                    return WritePng(Absolute(base + "_ORM.png"), kTexture, kTexture, 3, pixels);
                }, layer.orm)
                || !ensure(base + "_Height.png", [&]() {
                    pixels.assign(size_t(kTexture) * kTexture, 0);
                    for (size_t i = 0; i < pixels.size(); ++i)
                        pixels[i] = uint8_t(std::lround(std::clamp(h[i], 0.f, 1.f) * 255.f));
                    return WritePng(Absolute(base + "_Height.png"), kTexture, kTexture, 1, pixels);
                }, layer.height))
                return false;
            textures.push_back(layer);
        }

        // The Terrain prefab: Unity's sizes, the heightmap as its one height step, the four layers.
        Guid terrainPrefab;
        const std::string prefabPath = "Prefabs/TerrainTest/TestTerrain.prefab";
        if (!ensure(prefabPath, [&]() {
                const ValueType* type = FindValueType("Terrain");
                const ValueField* steps = FindValueField(*type, "heightSteps");
                const ValueField* layersField = FindValueField(*type, "layers");
                ComponentData terrain{ "Terrain#" + NewEntityId().substr(0, 4) };
                terrain.fields = WithDefaults(*type, Json::Value(Json::objectValue));
                terrain.fields["shader"] = kTerrainShader.ToString();
                Json::Value step = NewListEntry(*steps);
                step["texture"] = heightmap.ToString();
                terrain.fields["heightSteps"] = Json::Value(Json::arrayValue);
                terrain.fields["heightSteps"].append(step);
                const Guid weights[] = { Guid(), dirtWeight, rockWeight, snowWeight };
                const float tiling[] = { 4.f, 3.f, 8.f, 6.f };
                const float blend[] = { 0.5f, 0.6f, 0.8f, 0.4f };
                const float depth[] = { 0.01f, 0.03f, 0.08f, 0.02f };
                Json::Value layers(Json::arrayValue);
                for (size_t i = 0; i < textures.size(); ++i)
                {
                    Json::Value layer = NewListEntry(*layersField);
                    layer["name"] = looks[i].name;
                    layer["color"] = textures[i].color.ToString();
                    layer["normal"] = textures[i].normal.ToString();
                    layer["roughness"] = textures[i].orm.ToString();   // (an ORM: roughness green, metallic blue)
                    layer["roughnessChannel"] = "Green";
                    layer["metallic"] = textures[i].orm.ToString();
                    layer["metallicChannel"] = "Blue";
                    layer["height"] = textures[i].height.ToString();
                    layer["weight"] = weights[i].IsNull() ? std::string() : weights[i].ToString();
                    layer["tiling"] = tiling[i];
                    layer["heightBlend"] = blend[i];
                    layer["parallaxDepth"] = depth[i];
                    layers.append(layer);
                }
                terrain.fields["layers"] = layers;
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = "TestTerrain";
                root.components = { terrain };
                data.entities.push_back(root);
                return WriteTextFile(Absolute(prefabPath), FormatPrefabFile(data));
            }, terrainPrefab))
            return false;

        // The scene: the terrain centred on the origin, and the project's Settings and Sun.
        SceneFileData scene;
        InstanceData instance;
        instance.id = NewEntityId();
        instance.prefab = terrainPrefab;
        instance.prefabPath = prefabPath;
        instance.name = "TestTerrain";
        instance.position = float3(-500.f, 0.f, -500.f);
        scene.instances.push_back(instance);
        if (!AddSampleSettings(scene, "Prefabs/TerrainTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !WriteTextFile(Absolute(scenePath), FormatSceneFile(scene)))
        {
            if (error.empty())
                error = "couldn't write Assets/" + scenePath;
            return false;
        }
        made.push_back(scenePath);
        messages.push_back("Made the terrain test scene " + scenePath + " (a 1 km Terrain: a heightmap, four layers with weight maps)");
        m_assets.Refresh(made);
        return true;
    }
}
