// RayEngine - opacity micromaps (src/assets/OpacityMicromap, performance P4): the micro-triangle
// order the APIs define, and baking: solid only where the texture is solid wherever a ray's
// bilinear read can land, holes only where it is empty, identical maps kept once.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "assets/OpacityMicromap.h"

#include <bit>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>

using namespace ray;
using namespace donut::math;

namespace
{
    // An image whose alpha is f(x, y).
    template <typename F>
    AlphaImage MakeImage(uint32_t w, uint32_t h, F f)
    {
        AlphaImage image;
        image.width = w;
        image.height = h;
        image.alpha.resize(size_t(w) * h);
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x)
                image.alpha[size_t(y) * w + x] = f(x, y);
        return image;
    }

    // Bilinear and repeating, as the GPU's material sampler at the full texture.
    float Bilinear(const AlphaImage& image, float2 uv)
    {
        const float px = uv.x * float(image.width) - 0.5f, py = uv.y * float(image.height) - 0.5f;
        const float fx = std::floor(px), fy = std::floor(py);
        auto at = [&](int64_t x, int64_t y) {
            x = ((x % image.width) + image.width) % image.width;
            y = ((y % image.height) + image.height) % image.height;
            return float(image.alpha[size_t(y) * image.width + size_t(x)]) / 255.f;
        };
        const int64_t x = int64_t(fx), y = int64_t(fy);
        const float tx = px - fx, ty = py - fy;
        return (at(x, y) * (1 - tx) + at(x + 1, y) * tx) * (1 - ty) + (at(x, y + 1) * (1 - tx) + at(x + 1, y + 1) * tx) * ty;
    }

    // The state a ray hitting triangle `tri` at barycentrics (u, v) meets.
    MicroState StateAt(const MicromapBake& bake, size_t tri, float u, float v)
    {
        const int32_t index = bake.indices[tri];
        if (index == kMicromapFullyOpaque)
            return MicroState::Opaque;
        if (index == kMicromapFullyTransparent)
            return MicroState::Transparent;
        if (index == kMicromapFullyUnknownOpaque)
            return MicroState::UnknownOpaque;
        if (index == kMicromapFullyUnknownTransparent)
            return MicroState::UnknownTransparent;
        const MicromapBake::Map& map = bake.maps[size_t(index)];
        return MicroStateAt(bake, uint32_t(index), MicroTriangleIndex(u, v, map.level));
    }
}

TEST_CASE("Opacity micromaps: micro-triangles follow the specifications' curve")
{
    // Level 1, as the DirectX and Vulkan specifications draw it: the corner at the first vertex,
    // the middle one, the corner at the second vertex, the corner at the third.
    CHECK(MicroTriangleIndex(1.f / 6.f, 1.f / 6.f, 1) == 0);
    CHECK(MicroTriangleIndex(1.f / 3.f, 1.f / 3.f, 1) == 1);
    CHECK(MicroTriangleIndex(2.f / 3.f, 1.f / 6.f, 1) == 2);
    CHECK(MicroTriangleIndex(1.f / 6.f, 2.f / 3.f, 1) == 3);
    CHECK(MicroTriangleIndex(0.4f, 0.4f, 0) == 0);
    // Every level: each micro-triangle has its own place, all 4^level of them.
    for (uint32_t level = 0; level <= 7; ++level)
    {
        const uint32_t n = 1u << level;
        std::set<uint32_t> seen;
        for (uint32_t i = 0; i < n; ++i)
            for (uint32_t j = 0; i + j < n; ++j)
            {
                seen.insert(MicroTriangleIndex((i + 1.f / 3.f) / n, (j + 1.f / 3.f) / n, level));
                if (i + j + 1 < n)
                    seen.insert(MicroTriangleIndex((i + 2.f / 3.f) / n, (j + 2.f / 3.f) / n, level));
            }
        CHECK(seen.size() == size_t(n) * n);
        CHECK(*seen.rbegin() == n * n - 1);
    }
}

TEST_CASE("Opacity micromaps: solid, empty and mixed triangles")
{
    // Solid on the left half, empty on the right.
    const AlphaImage image = MakeImage(64, 64, [](uint32_t x, uint32_t) { return uint8_t(x < 32 ? 255 : 0); });
    const std::vector<float2> uvs = {
        { 0.05f, 0.1f }, { 0.4f, 0.1f }, { 0.05f, 0.9f },      // all solid
        { 0.6f, 0.1f }, { 0.95f, 0.1f }, { 0.6f, 0.9f },       // all holes
        { 0.1f, 0.1f }, { 0.9f, 0.1f }, { 0.1f, 0.9f },        // across the edge
        { 1.05f, 0.1f }, { 1.4f, 0.1f }, { 1.05f, 0.9f },      // the first again, a repeat over
    };
    const std::vector<uint32_t> indices = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
    const MicromapBake bake = BakeMicromaps(uvs, indices.data(), 4, image, 0.5f);
    REQUIRE(bake.indices.size() == 4);
    CHECK(bake.indices[0] == kMicromapFullyOpaque);
    CHECK(bake.indices[1] == kMicromapFullyTransparent);
    CHECK(bake.indices[3] == kMicromapFullyOpaque);
    REQUIRE(bake.indices[2] >= 0);
    CHECK(bake.maps.size() == 1);
    CHECK(bake.opaqueTriangles == 2);
    CHECK(bake.transparentTriangles == 1);

    // The mixed one: solid well left of the edge, empty well right of it, unsure only near it.
    const MicromapBake::Map& map = bake.maps[0];
    const uint32_t n = 1u << map.level;
    CHECK(map.level >= 4);
    size_t opaque = 0, transparent = 0, unknown = 0;
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t j = 0; i + j < n; ++j)
        {
            const float u = (i + 1.f / 3.f) / n, v = (j + 1.f / 3.f) / n;
            const float x = 0.1f * (1 - u - v) + 0.9f * u + 0.1f * v;
            const MicroState s = StateAt(bake, 2, u, v);
            if (x < 0.4f)
                CHECK(s == MicroState::Opaque);
            if (x > 0.6f)
                CHECK(s == MicroState::Transparent);
            opaque += s == MicroState::Opaque;
            transparent += s == MicroState::Transparent;
            unknown += s == MicroState::UnknownOpaque || s == MicroState::UnknownTransparent;
        }
    CHECK(opaque > 0);
    CHECK(transparent > 0);
    CHECK(unknown > 0);
    CHECK(unknown < opaque + transparent);
    CHECK(bake.usesPerLevel[map.level] == 1);
    CHECK(bake.mapsPerLevel[map.level] == 1);
}

TEST_CASE("Opacity micromaps: never wrong where they decide, on noisy alpha")
{
    // Blotchy alpha, triangles of every size and place: wherever a micromap says solid or empty, the
    // texture read at that point (as the shader reads it at full detail) agrees.
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    const AlphaImage image = MakeImage(97, 61, [&](uint32_t x, uint32_t y) {
        const float blob = std::sin(float(x) * 0.31f) * std::cos(float(y) * 0.23f) + 0.3f * std::sin(float(x + 2 * y) * 0.15f);
        return uint8_t(blob > 0.1f ? 230 : (blob > -0.2f ? 128 : 10));
    });
    std::vector<float2> uvs;
    std::vector<uint32_t> indices;
    for (uint32_t t = 0; t < 60; ++t)
    {
        const float2 base(unit(rng) * 3.f - 1.f, unit(rng) * 3.f - 1.f);
        const float size = 0.02f + unit(rng) * (t % 3 == 0 ? 1.5f : 0.3f);
        for (int k = 0; k < 3; ++k)
        {
            indices.push_back(uint32_t(uvs.size()));
            uvs.push_back(base + float2(unit(rng), unit(rng)) * size);
        }
    }
    const float clip = 0.5f;
    const MicromapBake bake = BakeMicromaps(uvs, indices.data(), indices.size() / 3, image, clip);
    size_t checked = 0, decided = 0;
    for (size_t tri = 0; tri < indices.size() / 3; ++tri)
        for (int s = 0; s < 400; ++s)
        {
            float u = unit(rng), v = unit(rng);
            if (u + v > 1.f) { u = 1.f - u; v = 1.f - v; }
            const float2 uv = uvs[indices[tri * 3]] * (1 - u - v) + uvs[indices[tri * 3 + 1]] * u + uvs[indices[tri * 3 + 2]] * v;
            const float alpha = Bilinear(image, uv);
            const MicroState state = StateAt(bake, tri, u, v);
            if (state == MicroState::Opaque)
            {
                CHECK(alpha >= clip);
                ++decided;
            }
            if (state == MicroState::Transparent)
            {
                CHECK(alpha < clip);
                ++decided;
            }
            ++checked;
        }
    CHECK(decided > checked / 4);   // (blotches 10 to 20 texels across: much of it near an edge)
}

TEST_CASE("Opacity micromaps: identical triangles share a map; the level follows the texels")
{
    const AlphaImage image = MakeImage(256, 256, [](uint32_t x, uint32_t y) { return uint8_t((x / 16 + y / 16) % 2 ? 255 : 0); });
    const std::vector<float2> uvs = { { 0.f, 0.f }, { 1.f, 0.f }, { 0.f, 1.f }, { 0.f, 0.f }, { 0.05f, 0.f }, { 0.f, 0.05f } };
    const std::vector<uint32_t> indices = { 0, 1, 2, 0, 1, 2, 3, 4, 5 };
    MicromapSettings settings;
    settings.texelsPerMicroTriangle = 8.f;
    settings.maxLevel = 7;
    const MicromapBake bake = BakeMicromaps(uvs, indices.data(), 3, image, 0.5f, settings);
    REQUIRE(bake.indices[0] >= 0);
    CHECK(bake.indices[1] == bake.indices[0]);
    // 32,768 texels at 8 a micro-triangle: 4,096 of them, level 6.
    CHECK(bake.maps[size_t(bake.indices[0])].level == 6);
    CHECK(bake.usesPerLevel[6] == 2);
    CHECK(bake.mapsPerLevel[6] == 1);
    // The small one (82 texels) is cut much less finely, if at all.
    if (bake.indices[2] >= 0)
        CHECK(bake.maps[size_t(bake.indices[2])].level <= 3);
    CHECK(bake.data.size() >= 4096 / 4);   // (two bits a micro-triangle)
}

TEST_CASE("Opacity micromaps: an image's alpha is read; no alpha reads as solid")
{
    // A 2 x 1 uncompressed TGA, 32 bits, top row first: alpha 40 then 200.
    std::vector<uint8_t> tga = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 32, 0x28,
        10, 20, 30, 40, 50, 60, 70, 200 };
    AlphaImage image = DecodeAlpha(tga.data(), tga.size());
    REQUIRE(image.width == 2);
    REQUIRE(image.height == 1);
    CHECK(image.alpha[0] == 40);
    CHECK(image.alpha[1] == 200);
    // An opacity map's: the channel asked for (a TGA is blue, green, red), inverted if asked.
    CHECK(DecodeAlpha(tga.data(), tga.size(), 0).alpha[0] == 30);
    CHECK(DecodeAlpha(tga.data(), tga.size(), 1, true).alpha[1] == 255 - 60);
    // 24 bits: no alpha, all solid.
    std::vector<uint8_t> rgb = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 24, 0x20, 1, 2, 3 };
    image = DecodeAlpha(rgb.data(), rgb.size());
    REQUIRE(image.width == 1);
    CHECK(image.alpha[0] == 255);
    CHECK(DecodeAlpha("not an image", 12).Empty());
}

TEST_CASE("Opacity micromaps: kept between uploads, baked again only when something changes")
{
    int reads = 0;
    MicromapCache cache([&](const std::string& path) {
        ++reads;
        if (path != "Leaf.tga")
            return std::vector<uint8_t>();
        // 2 x 2, 32 bits: solid left column, empty right.
        return std::vector<uint8_t>{ 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 0x28,
            0, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0 };
    });
    const std::vector<float2> uvs = { { 0.f, 0.f }, { 1.f, 0.f }, { 0.f, 1.f } };
    const std::vector<uint32_t> indices = { 0, 1, 2 };

    cache.BeginUpload();
    const auto first = cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f);
    REQUIRE(first);
    CHECK(cache.Get(uvs, indices.data(), 1, "Missing.png", 0.5f) == nullptr);
    cache.EndUpload();
    CHECK(cache.LastUpload().parts == 1);
    CHECK(cache.LastUpload().baked == 1);
    CHECK(reads == 2);

    cache.BeginUpload();   // the same again: nothing read or baked
    CHECK(cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f) == first);
    cache.EndUpload();
    CHECK(cache.LastUpload().baked == 0);
    CHECK(reads == 2);

    cache.BeginUpload();   // another Alpha Clip: baked again from the image already read
    CHECK(cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.3f) != first);
    cache.EndUpload();
    CHECK(cache.LastUpload().baked == 1);
    CHECK(reads == 2);

    cache.BeginUpload();   // not asked for in an upload: gone
    cache.EndUpload();
    cache.BeginUpload();
    CHECK(cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f) != first);
    cache.EndUpload();
    CHECK(reads == 3);

    cache.Forget();        // the files changed: read again
    cache.BeginUpload();
    cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f);
    cache.EndUpload();
    CHECK(reads == 4);
}

TEST_CASE("Opacity micromaps: kept on disk, so a scene bakes once; a changed texture bakes again")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ray-micromaps-" + std::to_string(std::random_device()()));
    std::vector<uint8_t> leaf = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 0x28,
        0, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0 };
    auto reader = [&](const std::string&) { return leaf; };
    const std::vector<float2> uvs = { { 0.f, 0.f }, { 1.f, 0.f }, { 0.f, 1.f } };
    const std::vector<uint32_t> indices = { 0, 1, 2 };

    std::shared_ptr<const MicromapBake> first;
    {
        MicromapCache cache(reader);
        cache.SetFolder(folder);
        cache.BeginUpload();
        first = cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f);
        cache.EndUpload();
        REQUIRE(first);
        CHECK(cache.LastUpload().baked == 1);
        CHECK(cache.LastUpload().loaded == 0);
    }
    {   // The editor opened again: read from the folder, the same micromaps.
        MicromapCache cache(reader);
        cache.SetFolder(folder);
        cache.BeginUpload();
        const auto again = cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f);
        cache.EndUpload();
        REQUIRE(again);
        CHECK(cache.LastUpload().baked == 0);
        CHECK(cache.LastUpload().loaded == 1);
        CHECK(again->indices == first->indices);
        CHECK(again->data == first->data);
        CHECK(again->maps.size() == first->maps.size());
        CHECK(again->usesPerLevel == first->usesPerLevel);
        CHECK(again->unknownMicroTriangles == first->unknownMicroTriangles);
    }
    {   // The texture changed while the editor was closed (same name): baked again.
        leaf[21] = 0;   // (the solid column's top texel now empty)
        MicromapCache cache(reader);
        cache.SetFolder(folder);
        cache.BeginUpload();
        cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f);
        cache.EndUpload();
        CHECK(cache.LastUpload().baked == 1);
        CHECK(cache.LastUpload().loaded == 0);
    }
    {   // Known by the asset's content hash: baked once, then found with nothing to read (a built
        // game's pack holds the bakes and the textures' compressed copies, not the pictures; the author,
        // 2026-10-27: without this its leaves lost their micromaps, 55 fps to 44).
        auto content = [](const std::string&) -> uint64_t { return 0x1234; };
        {
            MicromapCache cache(reader, {}, content);
            cache.SetFolder(folder);
            cache.BeginUpload();
            REQUIRE(cache.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f));
            cache.EndUpload();
            CHECK(cache.LastUpload().baked == 1);
        }
        int reads = 0;
        MicromapCache game([&](const std::string&) { ++reads; return std::vector<uint8_t>(); }, {}, content);
        game.SetFolder(folder);
        game.BeginUpload();
        CHECK(game.Get(uvs, indices.data(), 1, "Leaf.tga", 0.5f));
        game.EndUpload();
        CHECK(game.LastUpload().loaded == 1);
        CHECK(reads == 0);
    }
    // A damaged file reads as nothing (and is baked again over).
    const std::filesystem::path broken = folder / "broken.omm";
    std::ofstream(broken, std::ios::binary) << "RAYOMM01 and then nonsense";
    CHECK(LoadMicromapBake(broken).Empty());
    CHECK(LoadMicromapBake(folder / "missing.omm").Empty());

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
}

#include "LightingParameters.h"

TEST_CASE("Opacity micromaps: the test switches are bits of their own")
{
    // (View > Test sets these in LightingConstants::testFlags; a shared bit would turn two on at once.)
    const uint32_t flags[] = { LIGHTING_TEST_NO_MIRROR_PATHS, LIGHTING_TEST_PLAIN_BOUNCES, LIGHTING_TEST_NO_PATH_STOPPING,
        LIGHTING_TEST_SOLID_CUTOUT_BOUNCES, LIGHTING_TEST_EXACT_CUTOUT_BOUNCES, LIGHTING_TEST_EXACT_CUTOUT_REUSE,
        LIGHTING_TEST_NO_GLASS_REFLECTION, LIGHTING_TEST_NO_WATER_LIGHT, LIGHTING_TEST_PLAIN_UNDER_GLASS, LIGHTING_TEST_CAMERA_AS_LIGHT,
        LIGHTING_TEST_WATER_NO_SHORE, LIGHTING_TEST_WATER_NO_FOAM, LIGHTING_TEST_WATER_FLAT,   // (these four: water R7)
        LIGHTING_TEST_WATER_SHOW_FOAM, LIGHTING_TEST_GLITTER_NO_SHADOW };
    uint32_t seen = 0;
    for (uint32_t flag : flags)
    {
        CHECK((flag & (flag - 1)) == 0);
        CHECK((seen & flag) == 0);
        seen |= flag;
    }
}

TEST_CASE("Glass: the switches that leave lamps out of its reflections are bits no other switch has")
{
    const uint32_t lamps = LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS | LIGHTING_TEST2_NO_LAMPS_LATER_GLASS | LIGHTING_TEST2_NO_LAMPS_TURNED_BACK;
    CHECK(std::popcount(lamps) == 3);
    for (uint32_t other : { LIGHTING_TEST2_HAIR_FEW, LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS, LIGHTING_TEST2_FROST_READS_EDGES, LIGHTING_TEST2_FROST_EACH_FRAME,
             LIGHTING_TEST2_SKY_STILL, LIGHTING_TEST2_CAMERA_NO_REORDER, LIGHTING_TEST2_NOTHING_PAST_GLASS, LIGHTING_TEST2_FIRST_GLASS_ENDS, LIGHTING_TEST2_LATER_LAMPS_IN_LAYER })
        CHECK((lamps & other) == 0u);
}
