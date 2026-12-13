// RayEngine - textures compressed for the GPU: BC7 with its mips in a DDS file, colour and data,
// edges of pictures that aren't a multiple of four, and how long a big one takes.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "TestFiles.h"
#include "assets/ReducedTextureFiles.h"
#include <donut/core/vfs/VFS.h>
#include <map>
#include <cstdlib>
#include <cstring>
#include "assets/TextureCompress.h"
#include "assets/TextureCompressQueue.h"

#include <bc7decomp.h>

#include <zstd.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>

using namespace ray;
using namespace ray::test;

namespace
{
    TextureImage Gradient(int width, int height)
    {
        TextureImage image;
        image.width = width;
        image.height = height;
        image.rgba.resize(size_t(width) * height * 4);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                uint8_t* p = &image.rgba[(size_t(y) * width + x) * 4];
                p[0] = uint8_t(x * 255 / std::max(1, width - 1));
                p[1] = uint8_t(y * 255 / std::max(1, height - 1));
                p[2] = 64;
                p[3] = 255;
            }
        return image;
    }

    // The block at (bx, by) of the first mip, decoded.
    void DecodeBlock(const std::vector<uint8_t>& dds, const DdsInfo& info, int bx, int by, uint8_t* rgba)
    {
        const int blocksX = int(info.width + 3) / 4;
        bc7decomp::unpack_bc7(&dds[info.dataOffset + (size_t(by) * blocksX + bx) * 16], reinterpret_cast<bc7decomp::color_rgba*>(rgba));
    }
}

TEST_CASE("Textures: a picture compressed to BC7 with every mip, in a DDS file the GPU reads")
{
    const TextureImage image = Gradient(64, 48);
    const std::vector<uint8_t> dds = CompressTexture(image, TextureUse::Color, 2);
    DdsInfo info;
    REQUIRE(ReadDdsInfo(dds, info));
    CHECK(info.width == 64);
    CHECK(info.height == 48);
    CHECK(info.mips == 7);   // 64, 32, 16, 8, 4, 2, 1 across
    CHECK(info.bc7);
    CHECK(info.srgb);
    // A byte a pixel for the first mip (a quarter of the plain picture), about a third more with the rest.
    size_t blocks = 0;
    for (int w = 64, h = 48, m = 0; m < 7; ++m, w = std::max(1, w / 2), h = std::max(1, h / 2))
        blocks += size_t((w + 3) / 4) * size_t((h + 3) / 4);
    CHECK(dds.size() == info.dataOffset + blocks * 16);
    // What the GPU reads back is close to the picture.
    uint8_t decoded[16 * 4];
    DecodeBlock(dds, info, 8, 6, decoded);
    const uint8_t* original = &image.rgba[(size_t(6 * 4) * 64 + 8 * 4) * 4];
    for (int c = 0; c < 3; ++c)
        CHECK(std::abs(int(decoded[c]) - int(original[c])) <= 6);
    CHECK(decoded[3] == 255);

    // Data (a normal map, roughness): its own format, read as numbers.
    DdsInfo data;
    REQUIRE(ReadDdsInfo(CompressTexture(image, TextureUse::Data, 1), data));
    CHECK_FALSE(data.srgb);
    CHECK(data.bc7);
}

TEST_CASE("Textures: a normal map's mips are directions of unit length; a data texture's are plain averages")
{
    // Bumps pointing left and right in turn, a pixel each: averaged as numbers, the next mip points
    // straight out but half as long (far-off bumps would turn flat and too shiny); as directions, it's
    // made unit length again.
    TextureImage bumps;
    bumps.width = bumps.height = 8;
    bumps.rgba.resize(8 * 8 * 4);
    const uint8_t tilt = uint8_t((0.866f * 0.5f + 0.5f) * 255.f + 0.5f);   // (x = +-0.866, z = 0.5)
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
        {
            uint8_t* p = &bumps.rgba[(size_t(y) * 8 + x) * 4];
            p[0] = x % 2 ? uint8_t(255 - tilt) : tilt;
            p[1] = 128;
            p[2] = uint8_t((0.5f * 0.5f + 0.5f) * 255.f + 0.5f);
            p[3] = 255;
        }
    auto secondMipZ = [&](TextureUse use) {
        const std::vector<uint8_t> dds = CompressTexture(bumps, use, 1);
        DdsInfo info;
        REQUIRE(ReadDdsInfo(dds, info));
        uint8_t decoded[16 * 4];
        bc7decomp::unpack_bc7(&dds[info.dataOffset + 4 * 16], reinterpret_cast<bc7decomp::color_rgba*>(decoded));   // (the first mip is 2 x 2 blocks)
        return decoded[2] / 255.f * 2.f - 1.f;
    };
    CHECK(secondMipZ(TextureUse::Normal) > 0.95f);   // (straight out, unit length)
    CHECK(secondMipZ(TextureUse::Data) < 0.6f);      // (the plain average: z stays 0.5)
}

TEST_CASE("Textures: a picture whose size isn't a multiple of four, and a single pixel")
{
    DdsInfo info;
    const std::vector<uint8_t> odd = CompressTexture(Gradient(5, 3), TextureUse::Color, 1);
    REQUIRE(ReadDdsInfo(odd, info));
    CHECK(info.mips == 3);   // 5 x 3, 2 x 1, 1 x 1
    CHECK(odd.size() == info.dataOffset + (2 * 1 + 1 + 1) * 16);
    const std::vector<uint8_t> one = CompressTexture(Gradient(1, 1), TextureUse::Data, 1);
    REQUIRE(ReadDdsInfo(one, info));
    CHECK(info.mips == 1);
    CHECK(one.size() == info.dataOffset + 16);
}

TEST_CASE("Textures: a picture file compressed into the cache, its older files removed; names follow the content")
{
    TempFolder folder;
    std::string error;
    TextureImage image = Gradient(16, 16);
    // A PNG to read: through the decoder, a tiny uncompressed one isn't needed; a BMP is simplest to write.
    std::vector<uint8_t> bmp = { 'B', 'M' };
    auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) bmp.push_back(uint8_t(v >> (8 * i))); };
    auto put16 = [&](uint16_t v) { bmp.push_back(uint8_t(v)); bmp.push_back(uint8_t(v >> 8)); };
    put32(54 + 16 * 16 * 4); put32(0); put32(54);
    put32(40); put32(16); put32(uint32_t(-16)); put16(1); put16(32); put32(0); put32(16 * 16 * 4); put32(0); put32(0); put32(0); put32(0);
    for (size_t i = 0; i < image.rgba.size(); i += 4)
        bmp.insert(bmp.end(), { image.rgba[i + 2], image.rgba[i + 1], image.rgba[i], image.rgba[i + 3] });
    WriteFile(folder / "T_Ramp.bmp", std::string(bmp.begin(), bmp.end()));

    const Guid guid = Guid::Generate();
    const std::filesystem::path older = CompressedTexturePath(folder / "Cache", guid, 1, TextureUse::Color);
    const std::filesystem::path newer = CompressedTexturePath(folder / "Cache", guid, 2, TextureUse::Color);
    CHECK(older != newer);
    CHECK(newer.filename().string().rfind(guid.ToString(), 0) == 0);
    REQUIRE_MESSAGE(CompressTextureFile(folder / "T_Ramp.bmp", TextureUse::Color, older, error, 1), error);
    REQUIRE_MESSAGE(CompressTextureFile(folder / "T_Ramp.bmp", TextureUse::Color, newer, error, 1), error);
    CHECK_FALSE(std::filesystem::exists(older));   // (the picture changed: its old file goes)
    // The same picture used as a normal map too: a copy of its own, beside the colour one.
    const std::filesystem::path asNormal = CompressedTexturePath(folder / "Cache", guid, 2, TextureUse::Normal);
    CHECK(asNormal != newer);
    auto onDisk = [](const std::filesystem::path& file) { return std::filesystem::exists(file); };
    CHECK(FindCompressedTexture(folder / "Cache", guid, 2, TextureUse::Normal, onDisk) == newer);   // (meanwhile, the other use's)
    REQUIRE_MESSAGE(CompressTextureFile(folder / "T_Ramp.bmp", TextureUse::Normal, asNormal, error, 1), error);
    CHECK(std::filesystem::exists(newer));
    CHECK(FindCompressedTexture(folder / "Cache", guid, 2, TextureUse::Normal, onDisk) == asNormal);
    CHECK(FindCompressedTexture(folder / "Cache", guid, 2, TextureUse::Color, onDisk) == newer);
    CHECK(FindCompressedTexture(folder / "Cache", guid, 3, TextureUse::Color, onDisk).empty());
    const std::string file = ReadFile(newer);
    DdsInfo info;
    REQUIRE(ReadDdsInfo(std::vector<uint8_t>(file.begin(), file.end()), info));
    CHECK(info.width == 16);
    CHECK(info.mips == 5);

    CHECK(CanCompressTexture("Textures/T_Rock.PNG"));
    CHECK(CanCompressTexture("Textures/T_Rock.jpeg"));
    CHECK_FALSE(CanCompressTexture("Sky/HDRI.exr"));
    CHECK_FALSE(CompressTextureFile(folder / "Missing.png", TextureUse::Color, newer, error, 1));
}

TEST_CASE("Textures: compressed in the background, each asked for once, failures reported, a failed one asked again")
{
    TempFolder folder;
    WriteFile(folder / "Broken.png", "not a picture");
    TextureCompressQueue queue;
    CHECK(queue.Pending() == 0);
    queue.Request(folder / "Broken.png", TextureUse::Color, folder / "Cache/Textures/a.dds");
    queue.Request(folder / "Broken.png", TextureUse::Color, folder / "Cache/Textures/a.dds");   // (asked again: once)
    queue.Request(folder / "Missing.png", TextureUse::Data, folder / "Cache/Textures/b.dds");
    queue.WaitAll();
    CHECK(queue.Pending() == 0);
    std::vector<std::string> failures;
    std::vector<std::filesystem::path> sources;
    CHECK(queue.TakeFinished(failures, &sources) == 2);
    CHECK(failures.size() == 1);   // the broken picture; a file that's gone isn't warned about (moved: asked again where it is)
    CHECK(sources.size() == 2);
    CHECK(queue.TakeFinished(failures) == 0);
    // A failed one can be asked for again (a file moved while it waited keeps its copy's name).
    queue.Request(folder / "Broken.png", TextureUse::Color, folder / "Cache/Textures/a.dds");
    queue.WaitAll();
    CHECK(queue.TakeFinished(failures) == 1);
}

namespace
{
    // Something like painted game art: soft shapes in a few colours, a little grain.
    TextureImage Ground(int size)
    {
        TextureImage image;
        image.width = image.height = size;
        image.rgba.resize(size_t(size) * size * 4);
        uint32_t seed = 7;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                seed = seed * 1664525u + 1013904223u;
                const float shape = 0.5f + 0.25f * std::sin(x * 0.05f) * std::cos(y * 0.07f) + 0.2f * std::sin((x + y) * 0.013f);
                const float grain = float(seed >> 24) / 255.f * 0.02f;
                uint8_t* p = &image.rgba[(size_t(y) * size + x) * 4];
                p[0] = uint8_t(std::clamp((shape + grain) * 200.f, 0.f, 255.f));
                p[1] = uint8_t(std::clamp((shape * 0.8f + grain) * 180.f, 0.f, 255.f));
                p[2] = uint8_t(std::clamp((shape * 0.5f + grain) * 120.f, 0.f, 255.f));
                p[3] = 255;
            }
        return image;
    }

    // How close the first mip is to the picture (peak signal to noise, in dB: higher is closer).
    double FirstMipPsnr(const std::vector<uint8_t>& dds, const TextureImage& image)
    {
        DdsInfo info;
        REQUIRE(ReadDdsInfo(dds, info));
        double error = 0;
        for (int by = 0; by < image.height / 4; ++by)
            for (int bx = 0; bx < image.width / 4; ++bx)
            {
                uint8_t block[64];
                DecodeBlock(dds, info, bx, by, block);
                for (int i = 0; i < 16; ++i)
                    for (int c = 0; c < 3; ++c)
                    {
                        const double d = double(block[i * 4 + c]) -
                            image.rgba[((size_t(by) * 4 + i / 4) * image.width + bx * 4 + i % 4) * 4 + c];
                        error += d * d;
                    }
            }
        const double mean = error / (double(image.width) * image.height * 3);
        return 10.0 * std::log10(255.0 * 255.0 / std::max(mean, 1e-9));
    }

    size_t ZstdSize(const std::vector<uint8_t>& bytes)
    {
        std::vector<uint8_t> out(ZSTD_compressBound(bytes.size()));
        return ZSTD_compress(out.data(), out.size(), bytes.data(), bytes.size(), 9);
    }
}

TEST_CASE("Textures: blocks made alike so the pack shrinks them, the picture nearly the same")
{
    const TextureImage image = Ground(512);
    const std::vector<uint8_t> plain = CompressTexture(image, TextureUse::Data, 0, 0.f);
    const std::vector<uint8_t> smaller = CompressTexture(image, TextureUse::Data);
    CHECK(smaller.size() == plain.size());   // (the same on the GPU: only what the pack stores shrinks)
    const size_t plainPacked = ZstdSize(plain), smallerPacked = ZstdSize(smaller);
    const double plainPsnr = FirstMipPsnr(plain, image), smallerPsnr = FirstMipPsnr(smaller, image);
    MESSAGE("512 x 512 in a pack: " << plainPacked / 1024 << " KB plain, " << smallerPacked / 1024 << " KB made alike (of "
                                    << plain.size() / 1024 << " KB); " << plainPsnr << " dB against " << smallerPsnr << " dB");
    CHECK(smallerPacked < plainPacked * 60 / 100);
    // (Smooth pictures give up the most closeness, from very close; 40 dB is still too close to see.)
    CHECK(smallerPsnr < plainPsnr);
    CHECK(smallerPsnr > 40.0);
}

TEST_CASE("Textures: a smooth normal map's blocks aren't made alike (a polished wall's highlight showed them as a grid)")
{
    // Polished stone: nearly flat, slopes of a few hundredths rolling over tens of texels.
    const int size = 256;
    TextureImage image;
    image.width = image.height = size;
    image.rgba.resize(size_t(size) * size * 4);
    auto normalAt = [&](int x, int y) {
        const float u = float(x) / float(size), v = float(y) / float(size);
        const float sx = 0.03f * std::sin(u * 19.f + v * 7.f) + 0.015f * std::sin(u * 53.f - v * 31.f);
        const float sy = 0.03f * std::cos(v * 23.f - u * 5.f) + 0.015f * std::sin(u * 41.f + v * 47.f);
        const float l = std::sqrt(sx * sx + sy * sy + 1.f);
        return donut::math::float3(-sx / l, -sy / l, 1.f / l);
    };
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const donut::math::float3 n = normalAt(x, y);
            uint8_t* p = &image.rgba[(size_t(y) * size + x) * 4];
            p[0] = uint8_t(std::lround((n.x * 0.5f + 0.5f) * 255.f));
            p[1] = uint8_t(std::lround((n.y * 0.5f + 0.5f) * 255.f));
            p[2] = uint8_t(std::lround((n.z * 0.5f + 0.5f) * 255.f));
            p[3] = 255;
        }
    // How far the decoded normals turn from the picture's own (degrees: the worst, and the average),
    // and how much of that is a step at the blocks' edges rather than within them.
    struct Error { double worst = 0.0, mean = 0.0, edgeStep = 0.0; };
    auto measure = [&](const std::vector<uint8_t>& dds) {
        DdsInfo info;
        REQUIRE(ReadDdsInfo(dds, info));
        std::vector<donut::math::float3> decoded(size_t(size) * size);
        for (int by = 0; by < size / 4; ++by)
            for (int bx = 0; bx < size / 4; ++bx)
            {
                uint8_t block[64];
                DecodeBlock(dds, info, bx, by, block);
                for (int i = 0; i < 16; ++i)
                {
                    donut::math::float3 n(block[i * 4] / 255.f * 2.f - 1.f, block[i * 4 + 1] / 255.f * 2.f - 1.f, block[i * 4 + 2] / 255.f * 2.f - 1.f);
                    decoded[size_t(by * 4 + i / 4) * size + size_t(bx * 4 + i % 4)] = normalize(n);
                }
            }
        Error e;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                const uint8_t* p = &image.rgba[(size_t(y) * size + x) * 4];
                const donut::math::float3 source = normalize(donut::math::float3(p[0] / 255.f * 2.f - 1.f, p[1] / 255.f * 2.f - 1.f, p[2] / 255.f * 2.f - 1.f));
                const double degrees = std::acos(std::min(1.f, dot(source, decoded[size_t(y) * size + x]))) * 57.29578;
                e.worst = std::max(e.worst, degrees);
                e.mean += degrees / double(size * size);
            }
        // The step across each block edge beyond the picture's own step there.
        int edges = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 4; x < size; x += 4)
            {
                const auto step = [&](const donut::math::float3& a, const donut::math::float3& b) { return std::acos(std::min(1.f, dot(a, b))) * 57.29578; };
                const double got = step(decoded[size_t(y) * size + x - 1], decoded[size_t(y) * size + x]);
                const double own = step(normalAt(x - 1, y), normalAt(x, y));
                e.edgeStep += std::max(got - own, 0.0);
                ++edges;
            }
        e.edgeStep /= double(edges);
        return e;
    };
    const Error plain = measure(CompressTexture(image, TextureUse::Normal, 0, 0.f));
    const Error asShipped = measure(CompressTexture(image, TextureUse::Normal));
    const Error asData = measure(CompressTexture(image, TextureUse::Data));   // (blocks made alike, at the full amount)
    MESSAGE("a smooth normal map, degrees off (worst, average, extra step at block edges): plain " << plain.worst << ", " << plain.mean << ", "
            << plain.edgeStep << "; as normal maps are made " << asShipped.worst << ", " << asShipped.mean << ", " << asShipped.edgeStep
            << "; with blocks made alike " << asData.worst << ", " << asData.mean << ", " << asData.edgeStep);
    // Normal maps are compressed plain: exactly as with no entropy reduction asked for.
    CHECK(asShipped.worst == plain.worst);
    CHECK(asShipped.mean == plain.mean);
    CHECK(plain.worst < 1.2);        // (about a degree at the worst, a seventh of one on average: the picture's own 8 bits are a third)
    CHECK(plain.mean < 0.2);
    CHECK(asData.mean > plain.mean); // (what making blocks alike costs, which a highlight shows)
}

// Measuring the trade on real pictures: RAY_MEASURE_TEXTURES="a.png;b.jpg" (skipped otherwise).
TEST_CASE("Textures: the pack size against quality, measured on pictures named in RAY_MEASURE_TEXTURES")
{
    const char* list = std::getenv("RAY_MEASURE_TEXTURES");
    if (!list)
        return;
    std::string paths = list;
    for (size_t start = 0; start < paths.size();)
    {
        const size_t end = std::min(paths.find(';', start), paths.size());
        const std::string path = paths.substr(start, end - start);
        start = end + 1;
        std::vector<uint8_t> file;
        std::ifstream in(path, std::ios::binary);
        file.assign(std::istreambuf_iterator<char>(in), {});
        TextureImage image;
        std::string error;
        if (!DecodeTextureImage(file, image, error))
            continue;
        MESSAGE(path << ": " << file.size() / 1024 << " KB file");
        for (float lambda : { 0.f, 0.25f, 0.5f, 1.f, 2.f })
        {
            const auto t = std::chrono::steady_clock::now();
            const std::vector<uint8_t> dds = CompressTexture(image, TextureUse::Color, 0, lambda);
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
            MESSAGE("  lambda " << lambda << ": " << ZstdSize(dds) / 1024 << " KB packed of " << dds.size() / 1024 << " KB, "
                                << FirstMipPsnr(dds, image) << " dB, " << seconds << " s");
        }
    }
}

TEST_CASE("Textures: how long a 2048 x 2048 picture takes to compress")
{
    TextureImage image = Gradient(2048, 2048);
    uint32_t seed = 1;
    for (size_t i = 0; i < image.rgba.size(); i += 4)   // (detail, as a real texture has)
    {
        seed = seed * 1664525u + 1013904223u;
        image.rgba[i + 2] = uint8_t(seed >> 24);
    }
    auto start = std::chrono::steady_clock::now();
    CompressTexture(image, TextureUse::Color, 0, 0.f);
    const double plainSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    start = std::chrono::steady_clock::now();
    const std::vector<uint8_t> dds = CompressTexture(image, TextureUse::Color);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    MESSAGE("2048 x 2048 with mips: " << seconds << " s (" << plainSeconds << " s without making blocks alike) on " << std::thread::hardware_concurrency() << " threads, "
                                      << dds.size() / 1024 << " KB (the picture: " << image.rgba.size() / 1024 << " KB)");
    CHECK(dds.size() < image.rgba.size() * 34 / 100);   // (a quarter, and a third more for the mips)
}

// ---- Texture Quality (2026-11-16) ----

TEST_CASE("Texture Quality: how many mips a texture loses, none below 256 pixels")
{
    CHECK(TextureMipsToDrop(4096, 4096, 13, 0) == 0);      // Full
    CHECK(TextureMipsToDrop(4096, 4096, 13, 1) == 1);      // Half: 2048
    CHECK(TextureMipsToDrop(4096, 4096, 13, 2) == 2);      // Quarter: 1024
    CHECK(TextureMipsToDrop(4096, 4096, 13, 9) == 2);      // (no setting past Quarter)
    CHECK(TextureMipsToDrop(512, 512, 10, 2) == 1);        // 256 and no smaller
    CHECK(TextureMipsToDrop(256, 256, 9, 2) == 0);         // small pictures left alone
    CHECK(TextureMipsToDrop(64, 64, 7, 2) == 0);
    CHECK(TextureMipsToDrop(2048, 256, 12, 2) == 2);       // (by its longer side: 512 x 64)
    CHECK(TextureMipsToDrop(4096, 4096, 1, 2) == 0);       // a file with one mip keeps it
}

TEST_CASE("Texture Quality: a compressed texture without its biggest mips is the same picture, smaller")
{
    TextureImage image;
    image.width = 64;
    image.height = 32;
    image.rgba.resize(size_t(image.width) * image.height * 4);
    for (size_t i = 0; i < image.rgba.size(); ++i)
        image.rgba[i] = uint8_t((i * 37) % 251);
    const std::vector<uint8_t> whole = CompressTexture(image, TextureUse::Color, 1);
    DdsInfo before;
    REQUIRE(ReadDdsInfo(whole, before));
    REQUIRE(before.mips == 7);

    std::vector<uint8_t> half = whole;
    REQUIRE(DropDdsMips(half, 1));
    DdsInfo after;
    REQUIRE(ReadDdsInfo(half, after));
    CHECK(after.width == 32);
    CHECK(after.height == 16);
    CHECK(after.mips == 6);
    CHECK(after.bc7);
    CHECK(after.srgb == before.srgb);
    // Exactly the first mip's blocks gone (16 x 8 of them), and what's left is the old file's rest.
    const size_t top = size_t(16) * 8 * 16;
    REQUIRE(half.size() == whole.size() - top);
    CHECK(std::equal(half.begin() + std::ptrdiff_t(after.dataOffset), half.end(), whole.begin() + std::ptrdiff_t(before.dataOffset + top)));

    // Two at once is one after the other.
    std::vector<uint8_t> quarter = whole, twice = half;
    REQUIRE(DropDdsMips(quarter, 2));
    REQUIRE(DropDdsMips(twice, 1));
    CHECK(quarter == twice);

    // Nothing to do, or nothing it can do: the file untouched.
    std::vector<uint8_t> same = whole;
    CHECK_FALSE(DropDdsMips(same, 0));
    CHECK_FALSE(DropDdsMips(same, 7));     // (every mip: none left)
    CHECK(same == whole);
    std::vector<uint8_t> notDds = { 'P', 'N', 'G', 0, 1, 2, 3 };
    CHECK_FALSE(DropDdsMips(notDds, 1));
}

namespace
{
    // A folder of files in memory, for the file system that reduces them.
    class MemoryFiles : public donut::vfs::IFileSystem
    {
    public:
        std::map<std::string, std::vector<uint8_t>> files;
        bool folderExists(const std::filesystem::path&) override { return true; }
        bool fileExists(const std::filesystem::path& name) override { return files.count(name.generic_string()) != 0; }
        std::shared_ptr<donut::vfs::IBlob> readFile(const std::filesystem::path& name) override
        {
            const auto found = files.find(name.generic_string());
            if (found == files.end())
                return nullptr;
            void* data = std::malloc(std::max<size_t>(found->second.size(), 1));
            std::memcpy(data, found->second.data(), found->second.size());
            return std::make_shared<donut::vfs::Blob>(data, found->second.size());
        }
        bool writeFile(const std::filesystem::path&, const void*, size_t) override { return false; }
        int enumerateFiles(const std::filesystem::path&, const std::vector<std::string>&, donut::vfs::enumerate_callback_t, bool) override { return 0; }
        int enumerateDirectories(const std::filesystem::path&, donut::vfs::enumerate_callback_t, bool) override { return 0; }
    };
}

TEST_CASE("Texture Quality: the reduced folders serve each compressed texture smaller, and everything else as it is")
{
    TextureImage image;
    image.width = image.height = 1024;
    image.rgba.assign(size_t(1024) * 1024 * 4, 128);
    MemoryFiles files;
    files.files["/cache/Textures/big.dds"] = CompressTexture(image, TextureUse::Data, 0);
    image.width = image.height = 128;
    image.rgba.assign(size_t(128) * 128 * 4, 128);
    files.files["/cache/Textures/small.dds"] = CompressTexture(image, TextureUse::Data, 1);
    files.files["/cache/Bakes/thing.bin"] = { 1, 2, 3, 4 };

    CHECK(std::string(TextureQualityFolder(0)) == "/cache");
    CHECK(std::string(TextureQualityFolder(1)) == "/cache-half");
    CHECK(std::string(TextureQualityFolder(2)) == "/cache-quarter");
    auto sizeOf = [](const std::shared_ptr<donut::vfs::IBlob>& blob, DdsInfo& info) {
        REQUIRE(blob);
        const uint8_t* bytes = static_cast<const uint8_t*>(blob->data());
        return ReadDdsInfo(std::vector<uint8_t>(bytes, bytes + blob->size()), info);
    };
    const std::shared_ptr<donut::vfs::IFileSystem> half = ReducedTextureFiles(&files, "/cache", 1);
    const std::shared_ptr<donut::vfs::IFileSystem> quarter = ReducedTextureFiles(&files, "/cache", 2);
    DdsInfo info;
    CHECK(half->fileExists("/Textures/big.dds"));
    CHECK_FALSE(half->fileExists("/Textures/none.dds"));
    REQUIRE(sizeOf(half->readFile("/Textures/big.dds"), info));
    CHECK(info.width == 512);
    CHECK(info.mips == 10);
    REQUIRE(sizeOf(quarter->readFile("Textures/big.dds"), info));
    CHECK(info.width == 256);
    // About a quarter and a sixteenth of the bytes (what the GPU holds).
    const size_t whole = files.files["/cache/Textures/big.dds"].size();
    CHECK(half->readFile("/Textures/big.dds")->size() < whole * 26 / 100);
    CHECK(quarter->readFile("/Textures/big.dds")->size() < whole * 7 / 100);
    // A small texture and a file that isn't one: as they are.
    REQUIRE(sizeOf(quarter->readFile("/Textures/small.dds"), info));
    CHECK(info.width == 128);
    CHECK(quarter->readFile("/Bakes/thing.bin")->size() == 4);
    CHECK(quarter->readFile("/Textures/none.dds") == nullptr);
}
