// RayEngine - opacity micromaps: baking them from an opacity texture.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/OpacityMicromap.h"
#include "project/ContentFiles.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#include <unordered_map>

// Donut's copy of stb_image, private to this file (as TerrainContent's), so it never meets Donut's
// own at link time.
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
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

using namespace donut::math;

namespace ray
{
    AlphaImage DecodeAlpha(const void* bytes, size_t size, uint32_t channel, bool invert)
    {
        AlphaImage image;
        if (!bytes || size == 0 || size > size_t(INT32_MAX))
            return image;
        int width = 0, height = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes), int(size), &width, &height, &channels, 4);
        if (!pixels)
            return image;
        image.width = uint32_t(width);
        image.height = uint32_t(height);
        image.alpha.resize(size_t(width) * size_t(height));
        for (size_t i = 0; i < image.alpha.size(); ++i)
            image.alpha[i] = uint8_t(pixels[i * 4 + (channel & 3u)] ^ (invert ? 255 : 0));   // (alpha: 255 where the file has none)
        stbi_image_free(pixels);
        return image;
    }

    // The reference code of the Vulkan specification (VK_EXT_opacity_micromap, "Reference Code"),
    // which DirectX's curve is the same as: barycentrics to the micro-triangle's place on the curve.
    uint32_t MicroTriangleIndex(float u, float v, uint32_t level)
    {
        u = std::clamp(u, 0.f, 1.f);
        v = std::clamp(v, 0.f, 1.f);
        const uint32_t n = 1u << level;
        const float fu = u * float(n);
        const float fv = v * float(n);
        uint32_t iu = uint32_t(fu);
        uint32_t iv = uint32_t(fv);
        const float uf = fu - float(iu);
        const float vf = fv - float(iv);
        if (iu >= n)
            iu = n - 1u;
        if (iv >= n)
            iv = n - 1u;
        const uint32_t iuv = iu + iv;
        if (iuv >= n)
            iu -= iuv - n + 1u;
        uint32_t iw = ~(iu + iv);
        if (uf + vf >= 1.f && iuv < n - 1u)
            --iw;

        uint32_t b0 = ~(iu ^ iw);
        b0 &= n - 1u;
        const uint32_t t = (iu ^ iv) & b0;
        uint32_t f = t;
        f ^= f >> 1u;
        f ^= f >> 2u;
        f ^= f >> 4u;
        f ^= f >> 8u;
        uint32_t b1 = ((f ^ iu) & ~b0) | t;

        b0 = (b0 | (b0 << 8u)) & 0x00ff00ffu;
        b0 = (b0 | (b0 << 4u)) & 0x0f0f0f0fu;
        b0 = (b0 | (b0 << 2u)) & 0x33333333u;
        b0 = (b0 | (b0 << 1u)) & 0x55555555u;
        b1 = (b1 | (b1 << 8u)) & 0x00ff00ffu;
        b1 = (b1 | (b1 << 4u)) & 0x0f0f0f0fu;
        b1 = (b1 | (b1 << 2u)) & 0x33333333u;
        b1 = (b1 | (b1 << 1u)) & 0x55555555u;
        return b0 | (b1 << 1u);
    }

    MicroState MicroStateAt(const MicromapBake& bake, uint32_t map, uint32_t index)
    {
        const size_t bit = size_t(bake.maps[map].byteOffset) * 8 + size_t(index) * 2;
        return MicroState((bake.data[bit / 8] >> (bit % 8)) & 3u);
    }

    namespace
    {
        // The least and most alpha over blocks of 2^k texels a side, k = 0 the image itself, so the
        // range over any rectangle takes a few reads.
        class AlphaRange
        {
        public:
            explicit AlphaRange(const AlphaImage& image)
            {
                Level base{ image.width, image.height, image.alpha, image.alpha };
                m_levels.push_back(std::move(base));
                while (m_levels.back().width > 1 || m_levels.back().height > 1)
                {
                    const Level& below = m_levels.back();
                    Level up;
                    up.width = (below.width + 1) / 2;
                    up.height = (below.height + 1) / 2;
                    up.lo.resize(size_t(up.width) * up.height);
                    up.hi.resize(up.lo.size());
                    for (uint32_t y = 0; y < up.height; ++y)
                        for (uint32_t x = 0; x < up.width; ++x)
                        {
                            uint8_t lo = 255, hi = 0;
                            for (uint32_t dy = 0; dy < 2; ++dy)
                                for (uint32_t dx = 0; dx < 2; ++dx)
                                {
                                    const uint32_t sx = std::min(x * 2 + dx, below.width - 1);
                                    const uint32_t sy = std::min(y * 2 + dy, below.height - 1);
                                    lo = std::min(lo, below.lo[size_t(sy) * below.width + sx]);
                                    hi = std::max(hi, below.hi[size_t(sy) * below.width + sx]);
                                }
                            up.lo[size_t(y) * up.width + x] = lo;
                            up.hi[size_t(y) * up.width + x] = hi;
                        }
                    m_levels.push_back(std::move(up));
                }
            }

            [[nodiscard]] uint32_t Width() const { return m_levels[0].width; }
            [[nodiscard]] uint32_t Height() const { return m_levels[0].height; }

            // The range over texels [x0, x1] x [y0, y1] (inside the image), or over a little more: read
            // from the level where it spans at most 8 x 8 blocks.
            void Inside(uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1, uint8_t& lo, uint8_t& hi) const
            {
                size_t k = 0;
                while (k + 1 < m_levels.size() && ((x1 >> k) - (x0 >> k) > 7 || (y1 >> k) - (y0 >> k) > 7))
                    ++k;
                const Level& level = m_levels[k];
                for (uint32_t cy = y0 >> k; cy <= std::min(y1 >> k, level.height - 1); ++cy)
                    for (uint32_t cx = x0 >> k; cx <= std::min(x1 >> k, level.width - 1); ++cx)
                    {
                        lo = std::min(lo, level.lo[size_t(cy) * level.width + cx]);
                        hi = std::max(hi, level.hi[size_t(cy) * level.width + cx]);
                    }
            }

            // The range over texels [x0, x1] x [y0, y1], anywhere: the image repeats.
            void Wrapped(int64_t x0, int64_t x1, int64_t y0, int64_t y1, uint8_t& lo, uint8_t& hi) const
            {
                auto split = [](int64_t a, int64_t b, int64_t size, int64_t out[4]) {
                    if (b - a + 1 >= size)
                    {
                        out[0] = 0; out[1] = size - 1; out[2] = 1; out[3] = 0;   // (second range empty)
                        return;
                    }
                    const int64_t start = ((a % size) + size) % size;
                    const int64_t end = start + (b - a);
                    if (end < size)
                    {
                        out[0] = start; out[1] = end; out[2] = 1; out[3] = 0;
                        return;
                    }
                    out[0] = start; out[1] = size - 1; out[2] = 0; out[3] = end - size;
                };
                int64_t xs[4], ys[4];
                split(x0, x1, Width(), xs);
                split(y0, y1, Height(), ys);
                for (int i = 0; i < 2; ++i)
                    for (int j = 0; j < 2; ++j)
                        if (xs[i * 2] <= xs[i * 2 + 1] && ys[j * 2] <= ys[j * 2 + 1])
                            Inside(uint32_t(xs[i * 2]), uint32_t(xs[i * 2 + 1]), uint32_t(ys[j * 2]), uint32_t(ys[j * 2 + 1]), lo, hi);
            }

            // One texel, repeating.
            [[nodiscard]] uint8_t At(int64_t x, int64_t y) const
            {
                const Level& level = m_levels[0];
                x = ((x % level.width) + level.width) % level.width;
                y = ((y % level.height) + level.height) % level.height;
                return level.lo[size_t(y) * level.width + size_t(x)];
            }

            // Bilinear, repeating (the unsure parts' lean, for a 2-state reading).
            [[nodiscard]] float Sample(float2 uv) const
            {
                const Level& level = m_levels[0];
                const float px = uv.x * float(level.width) - 0.5f;
                const float py = uv.y * float(level.height) - 0.5f;
                const float fx = std::floor(px), fy = std::floor(py);
                const float tx = px - fx, ty = py - fy;
                auto at = [&](int64_t x, int64_t y) {
                    x = ((x % level.width) + level.width) % level.width;
                    y = ((y % level.height) + level.height) % level.height;
                    return float(level.lo[size_t(y) * level.width + size_t(x)]) / 255.f;
                };
                const int64_t x = int64_t(fx), y = int64_t(fy);
                return (at(x, y) * (1 - tx) + at(x + 1, y) * tx) * (1 - ty) + (at(x, y + 1) * (1 - tx) + at(x + 1, y + 1) * tx) * ty;
            }

        private:
            struct Level
            {
                uint32_t width = 0, height = 0;
                std::vector<uint8_t> lo, hi;
            };
            std::vector<Level> m_levels;
        };
    }

    MicromapBake BakeMicromaps(const std::vector<float2>& uvs, const uint32_t* indices, size_t triangleCount,
        const AlphaImage& image, float alphaClip, const MicromapSettings& settings)
    {
        MicromapBake bake;
        if (image.Empty() || !indices || triangleCount == 0 || image.alpha.size() < size_t(image.width) * image.height)
            return bake;
        const AlphaRange range(image);
        const float W = float(image.width), H = float(image.height);
        const uint32_t maxLevel = std::min(settings.maxLevel, kMicromapMaxLevel);
        bake.mapsPerLevel.assign(maxLevel + 1, 0);
        bake.usesPerLevel.assign(maxLevel + 1, 0);
        bake.indices.resize(triangleCount, kMicromapFullyUnknownOpaque);
        // (A small margin either side of the Alpha Clip: the hardware's filtering isn't exact.)
        const float solidFrom = alphaClip + 1.f / 512.f;
        const float holeBelow = alphaClip - 1.f / 512.f;

        // Each triangle on its own (in parallel: a tree's leaves take a second or two on one core),
        // then the maps gathered in order, identical ones once.
        struct Result
        {
            int32_t special = kMicromapFullyUnknownOpaque;   // or 0: a map, in `key`
            uint32_t level = 0;
            std::string key;                                // its level, then its bytes
            size_t micro = 0, unknown = 0;
        };
        std::vector<Result> results(triangleCount);
        auto bakeOne = [&](size_t tri, std::vector<MicroState>& states) {
            Result& result = results[tri];
            const uint32_t i0 = indices[tri * 3], i1 = indices[tri * 3 + 1], i2 = indices[tri * 3 + 2];
            if (i0 >= uvs.size() || i1 >= uvs.size() || i2 >= uvs.size())
                return;   // (left unknown: the shader decides)
            const float2 t0 = uvs[i0], t1 = uvs[i1], t2 = uvs[i2];
            const float2 e1 = (t1 - t0) * float2(W, H), e2 = (t2 - t0) * float2(W, H);
            const float texels = 0.5f * std::abs(e1.x * e2.y - e1.y * e2.x);
            // Fine enough for about texelsPerMicroTriangle each, and for no edge much longer than one of
            // that size (a long thin triangle has little area but crosses many texels).
            const float e3x = e2.x - e1.x, e3y = e2.y - e1.y;
            const float longest = std::sqrt(std::max({ e1.x * e1.x + e1.y * e1.y, e2.x * e2.x + e2.y * e2.y, e3x * e3x + e3y * e3y }));
            const float edge = std::sqrt(2.f * settings.texelsPerMicroTriangle);
            uint32_t level = 0;
            while (level < maxLevel && (texels / float(1u << (2 * level)) > settings.texelsPerMicroTriangle
                || longest / float(1u << level) > 2.f * edge))
                ++level;

            const uint32_t n = 1u << level;
            states.assign(size_t(1) << (2 * level), MicroState::UnknownOpaque);
            auto at = [&](float u, float v) { return t0 * (1.f - u - v) + t1 * u + t2 * v; };
            auto classify = [&](float2 a, float2 b, float2 c, float2 centre) {
                const float minX = std::min({ a.x, b.x, c.x }) * W - 0.5f, maxX = std::max({ a.x, b.x, c.x }) * W - 0.5f;
                const float minY = std::min({ a.y, b.y, c.y }) * H - 0.5f, maxY = std::max({ a.y, b.y, c.y }) * H - 0.5f;
                uint8_t lo = 255, hi = 0;
                range.Wrapped(int64_t(std::floor(minX)), int64_t(std::floor(maxX)) + 1,
                    int64_t(std::floor(minY)), int64_t(std::floor(maxY)) + 1, lo, hi);
                if (float(lo) / 255.f >= solidFrom)
                    return MicroState::Opaque;
                if (float(hi) / 255.f < holeBelow)
                    return MicroState::Transparent;
                // Mixed over the box around it: look at just the texels a read on the micro-triangle
                // itself can touch (each texel reaches reads up to one texel away, in a square: a
                // bilinear read mixes the four texels around it). A thin or slanted micro-triangle
                // covers much less than its box, so many more come out sure.
                const int64_t x0 = int64_t(std::floor(minX)), x1 = int64_t(std::floor(maxX)) + 1;
                const int64_t y0 = int64_t(std::floor(minY)), y1 = int64_t(std::floor(maxY)) + 1;
                if ((x1 - x0 + 1) * (y1 - y0 + 1) <= 1024)
                {
                    const float2 p[3] = { float2(a.x * W - 0.5f, a.y * H - 0.5f), float2(b.x * W - 0.5f, b.y * H - 0.5f),
                        float2(c.x * W - 0.5f, c.y * H - 0.5f) };
                    // The triangle's edges' normals, and its extent along each.
                    float2 normal[3];
                    float triLo[3], triHi[3];
                    for (int e = 0; e < 3; ++e)
                    {
                        const float2 d = p[(e + 1) % 3] - p[e];
                        normal[e] = float2(-d.y, d.x);
                        triLo[e] = triHi[e] = dot(normal[e], p[0]);
                        for (int k = 1; k < 3; ++k)
                        {
                            const float t = dot(normal[e], p[k]);
                            triLo[e] = std::min(triLo[e], t);
                            triHi[e] = std::max(triHi[e], t);
                        }
                    }
                    auto reaches = [&](int64_t x, int64_t y) {   // texel (x, y)'s square meets the triangle
                        const float eps = 1e-3f;
                        if (float(x) + 1.f <= minX - eps || float(x) - 1.f >= maxX + eps || float(y) + 1.f <= minY - eps || float(y) - 1.f >= maxY + eps)
                            return false;
                        for (int e = 0; e < 3; ++e)
                        {
                            const float cx = dot(normal[e], float2(float(x), float(y)));
                            const float r = std::abs(normal[e].x) + std::abs(normal[e].y);   // (the square's half-extent along it)
                            const float slack = eps * (1.f + r);
                            if (cx + r <= triLo[e] - slack || cx - r >= triHi[e] + slack)
                                return false;
                        }
                        return true;
                    };
                    bool allSolid = true, allEmpty = true;
                    for (int64_t y = y0; y <= y1 && (allSolid || allEmpty); ++y)
                        for (int64_t x = x0; x <= x1 && (allSolid || allEmpty); ++x)
                        {
                            const float alpha = float(range.At(x, y)) / 255.f;
                            if ((alpha < solidFrom || alpha >= holeBelow) && reaches(x, y))
                            {
                                allSolid = allSolid && alpha >= solidFrom;
                                allEmpty = allEmpty && alpha < holeBelow;
                            }
                        }
                    if (allSolid)
                        return MicroState::Opaque;
                    if (allEmpty)
                        return MicroState::Transparent;
                }
                return range.Sample(centre) >= alphaClip ? MicroState::UnknownOpaque : MicroState::UnknownTransparent;
            };
            const float step = 1.f / float(n);
            for (uint32_t i = 0; i < n; ++i)
                for (uint32_t j = 0; i + j < n; ++j)
                {
                    // The micro-triangle pointing like the triangle, then the one between it and the
                    // next row, upside down.
                    const float u = float(i) * step, v = float(j) * step;
                    MicroState s = classify(at(u, v), at(u + step, v), at(u, v + step), at(u + step / 3.f, v + step / 3.f));
                    states[MicroTriangleIndex(u + step / 3.f, v + step / 3.f, level)] = s;
                    if (i + j + 1 < n)
                    {
                        s = classify(at(u + step, v), at(u, v + step), at(u + step, v + step),
                            at(u + 2.f * step / 3.f, v + 2.f * step / 3.f));
                        states[MicroTriangleIndex(u + 2.f * step / 3.f, v + 2.f * step / 3.f, level)] = s;
                    }
                }
            size_t opaque = 0, transparent = 0;
            for (MicroState s : states)
            {
                opaque += s == MicroState::Opaque;
                transparent += s == MicroState::Transparent;
            }
            result.micro = states.size();
            result.unknown = states.size() - opaque - transparent;
            if (opaque == states.size())
            {
                result.special = kMicromapFullyOpaque;
                return;
            }
            if (transparent == states.size())
            {
                result.special = kMicromapFullyTransparent;
                return;
            }
            result.special = 0;
            result.level = level;
            result.key.assign(1 + std::max<size_t>(1, states.size() / 4), char(0));
            result.key[0] = char(level);
            for (size_t m = 0; m < states.size(); ++m)
                result.key[1 + m / 4] = char(uint8_t(result.key[1 + m / 4]) | uint8_t(uint8_t(states[m]) << ((m % 4) * 2)));
        };
        const size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 16);
        const size_t chunk = 256;
        std::atomic<size_t> next{ 0 };
        auto work = [&] {
            std::vector<MicroState> states;
            for (size_t first = next.fetch_add(chunk); first < triangleCount; first = next.fetch_add(chunk))
                for (size_t tri = first; tri < std::min(first + chunk, triangleCount); ++tri)
                    bakeOne(tri, states);
        };
        if (triangleCount <= chunk || threads == 1)
            work();
        else
        {
            std::vector<std::thread> pool;
            for (size_t t = 0; t < threads; ++t)
                pool.emplace_back(work);
            for (std::thread& thread : pool)
                thread.join();
        }

        std::unordered_map<std::string, uint32_t> known;   // a map's level and bytes: its number
        for (size_t tri = 0; tri < triangleCount; ++tri)
        {
            Result& result = results[tri];
            bake.microTriangles += result.micro;
            bake.unknownMicroTriangles += result.unknown;
            bake.opaqueTriangles += result.special == kMicromapFullyOpaque;
            bake.transparentTriangles += result.special == kMicromapFullyTransparent;
            if (result.special != 0)
            {
                bake.indices[tri] = result.special;
                continue;
            }
            auto [found, added] = known.emplace(std::move(result.key), uint32_t(bake.maps.size()));
            if (added)
            {
                MicromapBake::Map map;
                map.byteOffset = uint32_t(bake.data.size());
                map.level = uint16_t(result.level);
                bake.maps.push_back(map);
                bake.data.insert(bake.data.end(), found->first.begin() + 1, found->first.end());
                ++bake.mapsPerLevel[result.level];
            }
            bake.indices[tri] = int32_t(found->second);
            ++bake.usesPerLevel[result.level];
        }
        return bake;
    }

    namespace
    {
        uint64_t Fnv(uint64_t hash, const void* data, size_t size)
        {
            const uint8_t* bytes = static_cast<const uint8_t*>(data);
            for (size_t i = 0; i < size; ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
            return hash;
        }
    }

    namespace
    {
        constexpr char kBakeMagic[8] = { 'R', 'A', 'Y', 'O', 'M', 'M', '0', '1' };   // (the format's version: the last two)

        template <typename T>
        void Put(std::string& out, const T& value) { out.append(reinterpret_cast<const char*>(&value), sizeof(T)); }
        template <typename T>
        void PutAll(std::string& out, const std::vector<T>& values)
        {
            Put(out, uint64_t(values.size()));
            out.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
        }
        template <typename T>
        bool Take(const std::string& in, size_t& at, T& value)
        {
            if (at + sizeof(T) > in.size())
                return false;
            std::memcpy(&value, in.data() + at, sizeof(T));
            at += sizeof(T);
            return true;
        }
        template <typename T>
        bool TakeAll(const std::string& in, size_t& at, std::vector<T>& values)
        {
            uint64_t count = 0;
            if (!Take(in, at, count) || count > (in.size() - at) / sizeof(T))
                return false;
            values.resize(size_t(count));
            std::memcpy(values.data(), in.data() + at, size_t(count) * sizeof(T));
            at += size_t(count) * sizeof(T);
            return true;
        }
    }

    bool SaveMicromapBake(const std::filesystem::path& file, const MicromapBake& bake)
    {
        std::string out(kBakeMagic, sizeof(kBakeMagic));
        PutAll(out, bake.indices);
        PutAll(out, bake.maps);
        PutAll(out, bake.data);
        PutAll(out, bake.mapsPerLevel);
        PutAll(out, bake.usesPerLevel);
        for (size_t count : { bake.opaqueTriangles, bake.transparentTriangles, bake.microTriangles, bake.unknownMicroTriangles })
            Put(out, uint64_t(count));
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        // Written beside it, then put in place: a half-written file is never read.
        const std::filesystem::path partial = file.string() + ".partial";
        {
            std::ofstream stream(partial, std::ios::binary | std::ios::trunc);
            if (!stream.write(out.data(), std::streamsize(out.size())))
                return false;
        }
        std::filesystem::rename(partial, file, ec);
        return !ec;
    }

    MicromapBake LoadMicromapBake(const std::filesystem::path& file)
    {
        MicromapBake bake;
        std::string in;
        if (!ContentFiles::ReadText(file, in))   // (a built game's from its pack)
            return bake;
        size_t at = sizeof(kBakeMagic);
        uint64_t counts[4] = {};
        const bool ok = in.size() >= sizeof(kBakeMagic) && std::memcmp(in.data(), kBakeMagic, sizeof(kBakeMagic)) == 0
            && TakeAll(in, at, bake.indices) && TakeAll(in, at, bake.maps) && TakeAll(in, at, bake.data)
            && TakeAll(in, at, bake.mapsPerLevel) && TakeAll(in, at, bake.usesPerLevel)
            && Take(in, at, counts[0]) && Take(in, at, counts[1]) && Take(in, at, counts[2]) && Take(in, at, counts[3]) && at == in.size();
        // (And whole: every map inside the data, every index a map or a whole-triangle state.)
        bool sound = ok;
        for (const MicromapBake::Map& map : bake.maps)
            sound = sound && map.level <= kMicromapMaxLevel
                && uint64_t(map.byteOffset) + std::max<uint64_t>(1, (uint64_t(1) << (2 * map.level)) / 4) <= bake.data.size();
        for (int32_t index : bake.indices)
            sound = sound && index >= kMicromapFullyUnknownOpaque && (index < 0 || size_t(index) < bake.maps.size());
        if (!sound)
            return MicromapBake{};
        bake.opaqueTriangles = size_t(counts[0]);
        bake.transparentTriangles = size_t(counts[1]);
        bake.microTriangles = size_t(counts[2]);
        bake.unknownMicroTriangles = size_t(counts[3]);
        return bake;
    }

    std::shared_ptr<const MicromapBake> MicromapCache::Get(const std::vector<float2>& uvs, const uint32_t* indices,
        size_t triangleCount, const std::string& path, float alphaClip, uint32_t channel, bool invert)
    {
        const auto start = std::chrono::steady_clock::now();
        // What it's made from: the texture, the clip, the settings, and each triangle's texture
        // coordinates (not their positions: a micromap lives in the triangle's own coordinates).
        uint64_t shape = 14695981039346656037ull;
        for (size_t i = 0; i < triangleCount * 3; ++i)
        {
            const float2 uv = indices[i] < uvs.size() ? uvs[indices[i]] : float2(-1.f);
            shape = Fnv(shape, &uv, sizeof(uv));
        }
        auto keyOf = [&](const void* texture, size_t size) {
            uint64_t key = 14695981039346656037ull;
            key = Fnv(key, texture, size);
            key = Fnv(key, &alphaClip, sizeof(alphaClip));
            key = Fnv(key, &m_settings.texelsPerMicroTriangle, sizeof(m_settings.texelsPerMicroTriangle));
            key = Fnv(key, &m_settings.maxLevel, sizeof(m_settings.maxLevel));
            const uint8_t from[2] = { uint8_t(channel & 3u), uint8_t(invert ? 1 : 0) };
            if (from[0] != 3 || from[1] != 0)   // (an alpha's names as before there were opacity maps)
                key = Fnv(key, from, sizeof(from));
            return Fnv(key, &shape, sizeof(shape));
        };
        const std::string imageName = path + "|" + char('0' + (channel & 3u)) + (invert ? "i" : "");
        const uint64_t key = keyOf(path.data(), path.size());   // (in memory: by the texture's name)
        m_usedBakes.insert(key);
        m_usedImages.insert(imageName);
        std::shared_ptr<const MicromapBake> bake;
        if (auto found = m_bakes.find(key); found != m_bakes.end())
            bake = found->second;
        else
        {
            Image& image = m_images[imageName];
            const auto imageStart = std::chrono::steady_clock::now();
            if (!image.read)
            {
                image.read = true;
                // (Its content known: read only if a bake must be made.)
                const uint64_t known = m_content ? m_content(path) : 0;
                if (known != 0)
                    image.content = Fnv(14695981039346656037ull ^ 0x5a5a, &known, sizeof(known)) | 1u;
                else
                {
                    image.bytes = m_reader ? m_reader(path) : std::vector<uint8_t>();
                    image.content = image.bytes.empty() ? 0 : Fnv(14695981039346656037ull, image.bytes.data(), image.bytes.size()) | 1u;
                }
            }
            m_stats.imageMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - imageStart).count();
            if (image.content != 0)
            {
                // On disk: by the texture's bytes (a file changed while the editor was closed is baked again).
                std::filesystem::path file;
                if (!m_folder.empty())
                {
                    char name[32];
                    std::snprintf(name, sizeof(name), "%016llx.omm",
                        static_cast<unsigned long long>(keyOf(&image.content, sizeof(image.content)) ^ Fnv(0, kBakeMagic, sizeof(kBakeMagic))));
                    file = m_folder / name;
                    MicromapBake loaded = LoadMicromapBake(file);
                    if (!loaded.Empty() && loaded.indices.size() == triangleCount)
                    {
                        bake = std::make_shared<MicromapBake>(std::move(loaded));
                        ++m_stats.loaded;
                    }
                }
                if (!bake)
                {
                    if (!image.alpha)
                    {
                        if (image.bytes.empty() && m_reader)
                            image.bytes = m_reader(path);   // (read before, let go at an upload's end)
                        const auto decodeStart = std::chrono::steady_clock::now();
                        AlphaImage decoded = DecodeAlpha(image.bytes.data(), image.bytes.size(), channel, invert);
                        std::vector<uint8_t>().swap(image.bytes);
                        if (!decoded.Empty())
                            image.alpha = std::make_shared<AlphaImage>(std::move(decoded));
                        m_stats.imageMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - decodeStart).count();
                    }
                    if (image.alpha)
                    {
                        auto made = std::make_shared<MicromapBake>(BakeMicromaps(uvs, indices, triangleCount, *image.alpha, alphaClip, m_settings));
                        if (!made->Empty())
                        {
                            bake = made;
                            ++m_stats.baked;
                            if (!file.empty())
                                SaveMicromapBake(file, *made);
                        }
                    }
                }
            }
            m_bakes[key] = bake;
        }
        if (bake)
        {
            ++m_stats.parts;
            m_stats.triangles += bake->indices.size();
            m_stats.opaqueTriangles += bake->opaqueTriangles;
            m_stats.transparentTriangles += bake->transparentTriangles;
            m_stats.microTriangles += bake->microTriangles;
            m_stats.unknownMicroTriangles += bake->unknownMicroTriangles;
            m_stats.bytes += bake->Bytes();
        }
        m_stats.milliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return bake;
    }

    void MicromapCache::BeginUpload()
    {
        m_stats = Stats{};
        m_usedBakes.clear();
        m_usedImages.clear();
    }

    void MicromapCache::EndUpload()
    {
        for (auto it = m_bakes.begin(); it != m_bakes.end();)
            it = m_usedBakes.count(it->first) ? std::next(it) : m_bakes.erase(it);
        for (auto it = m_images.begin(); it != m_images.end();)
            it = m_usedImages.count(it->first) ? std::next(it) : m_images.erase(it);
        for (auto& [path, image] : m_images)
            std::vector<uint8_t>().swap(image.bytes);   // (its hash and decoded alpha stay)
    }

    void MicromapCache::Forget()
    {
        m_bakes.clear();
        m_images.clear();
    }
}
