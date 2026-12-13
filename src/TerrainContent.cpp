// RayEngine - what the engine makes for a Terrain component.
// Copyright (c) 2026 RayEngine contributors.

#include "TerrainContent.h"
#include "assets/ExrImage.h"
#include "project/ContentFiles.h"

#include "assets/ShaderHeader.h"
#include "project/Guid.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>
#include <thread>

// Donut's copy of stb_image, compiled here with its functions private to this file, so it never
// meets Donut's own (in donut_engine) at link time.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace donut::math;

namespace ray
{
    bool DecodeRawHeights(const std::vector<uint8_t>& bytes, HeightImage& image, std::string& error)
    {
        const size_t samples = bytes.size() / 2;
        const int side = int(std::lround(std::sqrt(double(samples))));
        if (bytes.size() % 2 != 0 || side < 2 || size_t(side) * size_t(side) != samples)
        {
            error = "a .raw or .r16 heightmap is 16-bit samples (PC byte order), as many rows as columns (this file's "
                "size, " + std::to_string(bytes.size()) + " bytes, isn't: an 8-bit RAW? export 16-bit)";
            return false;
        }
        image.width = image.height = side;
        image.values.resize(samples);
        for (size_t i = 0; i < samples; ++i)
            image.values[i] = float(uint16_t(bytes[2 * i]) | uint16_t(bytes[2 * i + 1]) << 8) / 65535.f;
        return true;
    }

    bool ReadHeightImage(const std::filesystem::path& file, HeightImage& image, std::string& error)
    {
        image = HeightImage();
        std::vector<uint8_t> bytes;
        if (!ContentFiles::ReadBytes(file, bytes))   // (a built game's from its pack)
        {
            error = "can't open it";
            return false;
        }
        std::string extension = file.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (extension == ".raw" || extension == ".r16")
            return DecodeRawHeights(bytes, image, error);
        if (extension == ".exr")
        {
            // Its first channel, as floats. A heightmap made 0 to 1 (Gaea's, by default) as it is; one
            // in other units (metres) brought to 0 to 1 by its lowest and highest, as the Terrain's Height
            // scales 0 to 1 (a weight map, 0 to 1, is never touched).
            if (!DecodeExrFirstChannel(bytes, image.width, image.height, image.values, error))
                return false;
            float lowest = 1e30f, highest = -1e30f;
            for (const float v : image.values)
                if (std::isfinite(v))
                {
                    lowest = std::min(lowest, v);
                    highest = std::max(highest, v);
                }
            const bool rescale = highest >= lowest && (lowest < 0.f || highest > 1.f);
            for (float& v : image.values)
                v = !std::isfinite(v) ? 0.f : rescale ? (v - lowest) / std::max(highest - lowest, 1e-6f) : v;
            if (image.width < 2 || image.height < 2)
            {
                error = "it's smaller than 2 by 2 pixels";
                return false;
            }
            return true;
        }

        int width = 0, height = 0, channels = 0;
        const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
        const int size = int(bytes.size());
        if (stbi_is_16_bit_from_memory(data, size))
        {
            // (Its first channel as it is, not a grey mix of its colours: a red mask is red's levels.)
            stbi_us* pixels = stbi_load_16_from_memory(data, size, &width, &height, &channels, 0);
            if (!pixels)
            {
                error = std::string("can't read it as an image (") + stbi_failure_reason() + ")";
                return false;
            }
            image.values.resize(size_t(width) * size_t(height));
            for (size_t i = 0; i < image.values.size(); ++i)
                image.values[i] = float(pixels[i * size_t(std::max(channels, 1))]) / 65535.f;
            stbi_image_free(pixels);
        }
        else
        {
            stbi_uc* pixels = stbi_load_from_memory(data, size, &width, &height, &channels, 0);
            if (!pixels)
            {
                error = std::string("can't read it as an image (") + stbi_failure_reason() + ")";
                return false;
            }
            image.values.resize(size_t(width) * size_t(height));
            for (size_t i = 0; i < image.values.size(); ++i)
                image.values[i] = float(pixels[i * size_t(std::max(channels, 1))]) / 255.f;
            stbi_image_free(pixels);
        }
        image.width = width;
        image.height = height;
        if (width < 2 || height < 2)
        {
            error = "it's smaller than 2 by 2 pixels";
            return false;
        }
        return true;
    }

    bool WritePng(const std::filesystem::path& file, int width, int height, int channels, const std::vector<uint8_t>& pixels)
    {
        if (width < 1 || height < 1 || channels < 1 || channels > 4 || pixels.size() != size_t(width) * size_t(height) * size_t(channels))
            return false;
        int length = 0;
        unsigned char* png = stbi_write_png_to_mem(pixels.data(), width * channels, width, height, channels, &length);
        if (!png)
            return false;
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(png), length);
        STBIW_FREE(png);
        return bool(out);
    }

    bool WriteRawHeights(const std::filesystem::path& file, int side, const std::vector<uint16_t>& samples)
    {
        if (side < 2 || samples.size() != size_t(side) * size_t(side))
            return false;
        std::vector<char> bytes(samples.size() * 2);
        for (size_t i = 0; i < samples.size(); ++i)
        {
            bytes[2 * i] = char(samples[i] & 0xff);
            bytes[2 * i + 1] = char(samples[i] >> 8);
        }
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), std::streamsize(bytes.size()));
        return bool(out);
    }

    float SampleHeightImage(const HeightImage& image, float u, float v)
    {
        if (image.width < 1 || image.height < 1)
            return 0.f;
        const float x = std::clamp(u, 0.f, 1.f) * float(image.width - 1);
        const float y = std::clamp(v, 0.f, 1.f) * float(image.height - 1);
        const int x0 = std::min(int(x), image.width - 1), y0 = std::min(int(y), image.height - 1);
        const int x1 = std::min(x0 + 1, image.width - 1), y1 = std::min(y0 + 1, image.height - 1);
        const float fx = x - float(x0), fy = y - float(y0);
        auto at = [&](int px, int py) { return image.values[size_t(py) * size_t(image.width) + size_t(px)]; };
        const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * fx;
        const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * fx;
        return top + (bottom - top) * fy;
    }

    float TerraceHeight(float h, float spacing, float sharpness, float amount)
    {
        if (spacing <= 0.f || amount <= 0.f)
            return h;
        // Each step a flat tread then a riser; Sharpness narrows the riser (0: the whole step is a
        // smooth slope, so only a gentle ripple; 1: a sheer edge).
        const float t = h / spacing;
        const float k = std::floor(t);
        const float riser = std::max(1.f - std::clamp(sharpness, 0.f, 1.f), 0.02f);
        float f = std::clamp((t - k - (1.f - riser)) / riser, 0.f, 1.f);
        f = f * f * (3.f - 2.f * f);
        const float stepped = (k + f) * spacing;
        return h + (stepped - h) * std::clamp(amount, 0.f, 1.f);
    }

    void ParallelRows(int count, const std::function<void(int, int)>& rows)
    {
        {
            const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, 64);
            if (threads == 1 || count < 64)
            {
                rows(0, count);
                return;
            }
            const int band = std::max(8, (count + threads * 4 - 1) / (threads * 4));
            std::atomic<int> next{ 0 };
            auto worker = [&] {
                for (int first; (first = next.fetch_add(band)) < count;)
                    rows(first, std::min(first + band, count));
            };
            std::vector<std::thread> pool;
            pool.reserve(size_t(threads));   // (before any thread runs: a failure here leaves none to join)
            try
            {
                for (int i = 1; i < threads; ++i)
                    pool.emplace_back(worker);
            }
            catch (const std::system_error&)
            {
                // (No more threads to be had: the ones made, and this one, do the rest.)
            }
            worker();
            for (std::thread& t : pool)
                t.join();
        }
    }

    std::vector<float> BuildTerrainHeights(const TerrainShape& shape, const std::vector<HeightStep>& steps)
    {
        const int n = std::max(shape.resolution, 2);
        std::vector<float> heights(size_t(n) * size_t(n), 0.f);
        const float stepX = shape.width / float(n - 1), stepZ = shape.length / float(n - 1);
        std::vector<HeightStep> sampled = steps;
        for (HeightStep& step : sampled)
            step.noise.spacing = std::min(stepX, stepZ);
        // Each sample depends only on itself (its steps in order), so rows are shared out once.
        ParallelRows(n, [&](int z0, int z1) {
            for (int z = z0; z < z1; ++z)
            {
                // The image's top row along z = Length, its left column along x = Width: as seen from
                // above in the Top view, +Z up the screen (TerrainContent.h; 2026-11-03).
                const float v = 1.f - float(z) / float(n - 1);
                for (int x = 0; x < n; ++x)
                {
                    float& h = heights[size_t(z) * size_t(n) + size_t(x)];
                    for (const HeightStep& step : sampled)
                    {
                        if (step.kind == HeightStepKind::Terraces)
                        {
                            h = TerraceHeight(h, step.spacing, step.sharpness, step.amount);
                            continue;
                        }
                        float value = step.offset;
                        if (step.kind == HeightStepKind::Heightmap && step.image)
                            value += step.strength * shape.height * SampleHeightImage(*step.image, 1.f - float(x) / float(n - 1), v);
                        else if (step.kind == HeightStepKind::Noise)
                            value += step.strength * shape.height * TerrainNoise(step.noise, float(x) * stepX, float(z) * stepZ);
                        switch (step.blend)
                        {
                        case HeightBlend::Add: h += value; break;
                        case HeightBlend::Subtract: h -= value; break;
                        case HeightBlend::Max: h = std::max(h, value); break;
                        case HeightBlend::Min: h = std::min(h, value); break;
                        }
                    }
                }
            }
        });
        for (float& h : heights)
            h = std::clamp(std::isfinite(h) ? h : 0.f, 0.f, shape.height);
        return heights;
    }

    int TerrainTileQuads(int resolution)
    {
        const int quads = std::max(resolution - 1, 1);
        int perTile = 64;
        while (quads / perTile > 32)
            perTile *= 2;
        return std::min(perTile, quads);
    }

    namespace
    {
        // A terrain's heights as its tiles read them.
        struct HeightGrid
        {
            const std::vector<float>& heights;
            int n;
            float dx, dz;
            float H(int x, int z) const
            {
                x = std::clamp(x, 0, n - 1);
                z = std::clamp(z, 0, n - 1);
                return heights[size_t(z) * size_t(n) + size_t(x)];
            }
            // The normal at a sample, from its neighbours on the whole terrain (so tiles agree at
            // their edges); one-sided at the terrain's own edges.
            float3 Normal(int x, int z) const
            {
                const int xl = std::max(x - 1, 0), xr = std::min(x + 1, n - 1);
                const int zn = std::max(z - 1, 0), zf = std::min(z + 1, n - 1);
                const float slopeX = (H(xr, z) - H(xl, z)) / (float(xr - xl) * dx);
                const float slopeZ = (H(x, zf) - H(x, zn)) / (float(zf - zn) * dz);
                return normalize(float3(-slopeX, 1.f, -slopeZ));
            }
            // +U is +X, laid onto the surface; the image's top is -Z, so the bitangent (sign x
            // cross(normal, tangent)) must point that way: sign +1.
            static float4 Tangent(const float3& normal)
            {
                float3 tangent = float3(1.f, 0.f, 0.f) - normal * normal.x;
                tangent = dot(tangent, tangent) > 1e-12f ? normalize(tangent) : float3(1.f, 0.f, 0.f);
                return float4(tangent, 1.f);
            }
        };
    }

    TerrainTileLayout TerrainTiling(int resolution)
    {
        TerrainTileLayout layout;
        layout.quads = std::max(resolution, 2) - 1;
        layout.perTile = TerrainTileQuads(std::max(resolution, 2));
        layout.perSide = (layout.quads + layout.perTile - 1) / layout.perTile;
        return layout;
    }

    std::vector<TerrainTile> MakeTerrainTiles(const TerrainShape& shape, const std::vector<float>& heights)
    {
        std::vector<TerrainTile> tiles;
        const int n = std::max(shape.resolution, 2);
        if (heights.size() != size_t(n) * size_t(n))
            return tiles;
        const TerrainTileLayout layout = TerrainTiling(n);
        const int quads = layout.quads;
        const int perTile = layout.perTile;
        const HeightGrid grid{ heights, n, shape.width / float(quads), shape.length / float(quads) };
        for (int tz = 0; tz < quads; tz += perTile)
            for (int tx = 0; tx < quads; tx += perTile)
            {
                const int qx = std::min(perTile, quads - tx), qz = std::min(perTile, quads - tz);
                TerrainTile tile;
                tile.corner = float2(float(tx) * grid.dx, float(tz) * grid.dz);
                tile.firstX = tx;
                tile.firstZ = tz;
                tile.quadsX = qx;
                tile.quadsZ = qz;
                MeshData& mesh = tile.mesh;
                const size_t vertices = size_t(qx + 1) * size_t(qz + 1);
                mesh.positions.reserve(vertices);
                mesh.normals.reserve(vertices);
                mesh.uvs.reserve(vertices);
                mesh.tangents.reserve(vertices);
                for (int z = 0; z <= qz; ++z)
                    for (int x = 0; x <= qx; ++x)
                    {
                        const int gx = tx + x, gz = tz + z;
                        mesh.positions.push_back(float3(float(x) * grid.dx, grid.H(gx, gz), float(z) * grid.dz));
                        const float3 normal = grid.Normal(gx, gz);
                        mesh.normals.push_back(normal);
                        mesh.uvs.push_back(float2(float(gx) / float(quads), float(gz) / float(quads)));
                        mesh.tangents.push_back(HeightGrid::Tangent(normal));
                    }
                mesh.indices.reserve(size_t(qx) * size_t(qz) * 6);
                for (int z = 0; z < qz; ++z)
                    for (int x = 0; x < qx; ++x)
                    {
                        const uint32_t a = uint32_t(z * (qx + 1) + x), b = a + 1, c = a + uint32_t(qx) + 2, d = a + uint32_t(qx) + 1;
                        mesh.indices.insert(mesh.indices.end(), { a, c, b, a, d, c });   // (as the water's tiles)
                    }
                mesh.slots.push_back(SlotMaterial{ "Terrain" });
                mesh.parts.push_back({ 0, uint32_t(mesh.indices.size()), 0 });
                ComputeBounds(mesh);
                tiles.push_back(std::move(tile));
            }
        return tiles;
    }

    std::vector<int> UpdateTerrainTiles(const TerrainShape& shape, const std::vector<float>& heights, std::vector<TerrainTile>& tiles,
        int x0, int z0, int x1, int z1)
    {
        std::vector<int> touched;
        const int n = std::max(shape.resolution, 2);
        if (heights.size() != size_t(n) * size_t(n))
            return touched;
        const int quads = n - 1;
        const HeightGrid grid{ heights, n, shape.width / float(quads), shape.length / float(quads) };
        // A height changes the normals of its neighbours too: one sample more around.
        x0 = std::max(x0 - 1, 0);
        z0 = std::max(z0 - 1, 0);
        x1 = std::min(x1 + 1, n);
        z1 = std::min(z1 + 1, n);
        for (size_t t = 0; t < tiles.size(); ++t)
        {
            TerrainTile& tile = tiles[t];
            const int tx0 = std::max(x0, tile.firstX), tx1 = std::min(x1, tile.firstX + tile.quadsX + 1);
            const int tz0 = std::max(z0, tile.firstZ), tz1 = std::min(z1, tile.firstZ + tile.quadsZ + 1);
            if (tx0 >= tx1 || tz0 >= tz1)
                continue;
            MeshData& mesh = tile.mesh;
            const int row = tile.quadsX + 1;
            for (int gz = tz0; gz < tz1; ++gz)
                for (int gx = tx0; gx < tx1; ++gx)
                {
                    const size_t v = size_t(gz - tile.firstZ) * size_t(row) + size_t(gx - tile.firstX);
                    mesh.positions[v].y = grid.H(gx, gz);
                    mesh.normals[v] = grid.Normal(gx, gz);
                    mesh.tangents[v] = HeightGrid::Tangent(mesh.normals[v]);
                }
            ComputeBounds(mesh);
            touched.push_back(int(t));
        }
        return touched;
    }

    Json::Value TerrainLayerSettings(const Json::Value& layers, float width, float length, int* dropped)
    {
        Json::Value settings(Json::objectValue);
        const int count = layers.isArray() ? int(layers.size()) : 0;
        const int used = std::min(count, kTerrainLayers);
        if (dropped)
            *dropped = count - used;
        settings["LayerCount"] = used;
        settings["TerrainWidth"] = width;
        settings["TerrainLength"] = length;
        auto texture = [](const Json::Value& value) {
            return value.isString() && Guid::Parse(value.asString()) ? value.asString() : std::string();
        };
        auto number = [](const Json::Value& value, float fallback) { return value.isNumeric() ? value.asFloat() : fallback; };
        // A single-value map: the texture with the channel it's read from (a material's file form).
        auto channelMap = [&](const Json::Value& layer, const std::string& field) {
            const std::string guid = texture(layer[field]);
            const Json::Value& named = layer[field + "Channel"];
            const std::string channel = named.isString() ? named.asString() : std::string("Red");
            const char* letter = channel == "Green" ? "G" : channel == "Blue" ? "B" : channel == "Alpha" ? "A" : "R";
            const bool invert = layer[field + "Invert"].isBool() && layer[field + "Invert"].asBool();
            if (guid.empty() || (letter[0] == 'R' && !invert))
                return Json::Value(guid);
            Json::Value map(Json::objectValue);
            map["texture"] = guid;
            map["channel"] = letter;
            if (invert)
                map["invert"] = true;
            return map;
        };
        for (int i = 0; i < used; ++i)
        {
            const Json::Value& layer = layers[Json::ArrayIndex(i)];
            settings[TerrainLayerProperty(i, "ColorMap")] = texture(layer["color"]);
            settings[TerrainLayerProperty(i, "NormalMap")] = texture(layer["normal"]);
            settings[TerrainLayerProperty(i, "RoughnessMap")] = channelMap(layer, "roughness");
            settings[TerrainLayerProperty(i, "MetallicMap")] = channelMap(layer, "metallic");
            settings[TerrainLayerProperty(i, "HeightMap")] = channelMap(layer, "height");
            // (The Weight Map slot is the engine's: a texture it works out from the layer's Weight Map
            // and Rules, terrain T4, decision 0008; Viewer::UpdateTerrainWeights.)
            settings[TerrainLayerProperty(i, "WeightMap")] = std::string();
            settings[TerrainLayerProperty(i, "Tiling")] = std::max(number(layer["tiling"], 4.f), 0.05f);
            settings[TerrainLayerProperty(i, "HeightBlend")] = std::clamp(number(layer["heightBlend"], 0.5f), 0.f, 1.f);
            settings[TerrainLayerProperty(i, "ParallaxDepth")] = std::clamp(number(layer["parallaxDepth"], 0.f), 0.f, 0.5f);
        }
        return settings;
    }
}
