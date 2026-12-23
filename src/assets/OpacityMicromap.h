// RayEngine - opacity micromaps (performance P4): for each triangle of a Cutout material, which
// parts of it are solid, which are holes and which are unsure, worked out once from its opacity
// texture, so the ray tracing hardware skips the holes and accepts the solid parts by itself and asks
// the material's Opacity only on the unsure ones (a leaf's edge). Plain data on the CPU, no GPU:
// the tests cover it; MeshLibrary hands it to the GPU.
//
// Each triangle is cut into 4^level equal micro-triangles (the level from how many texels it
// covers), stored along the space-filling curve DirectX and Vulkan define, two bits each (4-state:
// transparent, opaque, unknown-transparent, unknown-opaque). A micro-triangle is opaque only if every
// texel a bilinear read anywhere on it can touch is at or above the Alpha Clip, transparent only if
// every one is below: exact at the full texture, whatever the ray. Far away the shader's Opacity
// reads a smaller mip, raised to keep its coverage; the solid and empty parts are then the full
// texture's, which is what that raise imitates.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    // An image's alpha, 8 bits a texel, row 0 at the top (as the shaders' texture coordinates).
    struct AlphaImage
    {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> alpha;
        [[nodiscard]] bool Empty() const { return width == 0 || height == 0; }
    };
    // The alpha of a PNG, TGA, JPG or BMP file's bytes (as the texture loader reads them); empty if
    // it can't be read. A file without alpha reads as fully solid.
    // `channel` (0 red .. 3 alpha), inverted if asked: an opacity map's, held in the same way.
    AlphaImage DecodeAlpha(const void* bytes, size_t size, uint32_t channel = 3, bool invert = false);

    // The states of a 4-state micromap's micro-triangles.
    enum class MicroState : uint8_t { Transparent = 0, Opaque = 1, UnknownTransparent = 2, UnknownOpaque = 3 };
    // Special per-triangle indices: the whole triangle in one state, no micromap.
    inline constexpr int32_t kMicromapFullyTransparent = -1;
    inline constexpr int32_t kMicromapFullyOpaque = -2;
    inline constexpr int32_t kMicromapFullyUnknownTransparent = -3;
    inline constexpr int32_t kMicromapFullyUnknownOpaque = -4;
    inline constexpr uint32_t kMicromapMaxLevel = 12;     // the APIs' limit

    // Where micro-triangle (u, v) of `level` is stored: the reference mapping of the DirectX and
    // Vulkan specifications (u, v: barycentrics of the triangle's second and third vertices).
    uint32_t MicroTriangleIndex(float u, float v, uint32_t level);

    struct MicromapSettings
    {
        // About this many texels each: finer leaves fewer unsure, and is bigger and slower to bake
        // (8 at first: the author's forest had 31% unsure in 0.4 MB, 2026-10-19; 2 now, about four times
        // the memory, kept on disk so it bakes once).
        float texelsPerMicroTriangle = 2.f;
        uint32_t maxLevel = 8;                // 65,536 micro-triangles a triangle at most (16 KB)
    };

    // One triangle list's micromaps, ready for the GPU.
    struct MicromapBake
    {
        struct Map
        {
            uint32_t byteOffset = 0;          // into `data`
            uint16_t level = 0;
            uint16_t format = 2;              // 4-state (OC1_4_State)
        };
        std::vector<int32_t> indices;         // per triangle: its map, or a kMicromapFully* value
        std::vector<Map> maps;                // identical maps are kept once
        std::vector<uint8_t> data;            // the maps' states, two bits each, micro-triangle i at bits 2i
        // How many maps there are at each level (the micromap array's), and how many triangles use one
        // (the ray tracing structure's).
        std::vector<uint32_t> mapsPerLevel;
        std::vector<uint32_t> usesPerLevel;
        // What it found, for the log: triangles wholly solid, wholly holes, and micro-triangles in all.
        size_t opaqueTriangles = 0;
        size_t transparentTriangles = 0;
        size_t microTriangles = 0;
        size_t unknownMicroTriangles = 0;
        [[nodiscard]] bool Empty() const { return indices.empty(); }
        [[nodiscard]] size_t Bytes() const { return data.size() + maps.size() * 8 + indices.size() * 4; }
    };

    // The micromaps of `triangleCount` triangles (three entries of `indices` each, into `uvs`), with
    // `image`'s alpha against `alphaClip`, the texture repeating as the material sampler repeats it.
    MicromapBake BakeMicromaps(const std::vector<donut::math::float2>& uvs, const uint32_t* indices, size_t triangleCount,
        const AlphaImage& image, float alphaClip, const MicromapSettings& settings = {});

    // The state of micro-triangle `index` in map `map` of `bake` (tests, and the bake itself).
    MicroState MicroStateAt(const MicromapBake& bake, uint32_t map, uint32_t index);

    // A bake in a file (the project's Cache/Micromaps): written whole, read back exactly; false or
    // empty if the file is missing, damaged or from another version of the format.
    bool SaveMicromapBake(const std::filesystem::path& file, const MicromapBake& bake);
    MicromapBake LoadMicromapBake(const std::filesystem::path& file);

    // The bakes of the meshes being drawn, kept between uploads (the scene is uploaded again after
    // every edit; baking a tree again each time would take a second), and the opacity images they
    // came from. What an upload doesn't ask for again is dropped at its end.
    class MicromapCache
    {
    public:
        // Reads a texture file's bytes by its Assets path (empty: not found).
        using Reader = std::function<std::vector<uint8_t>(const std::string& path)>;
        // A texture's content, known without reading it (the asset database's hash of its bytes; 0:
        // unknown, then it's read and hashed). A built game's pack holds compressed copies of its
        // textures, not the pictures: its bakes are found by this, with nothing to read (the author,
        // 2026-10-27: a game's leaves lost their micromaps when the pictures left the pack, 55 fps to 44).
        using ContentOf = std::function<uint64_t(const std::string& path)>;
        explicit MicromapCache(Reader reader, MicromapSettings settings = {}, ContentOf content = {})
            : m_reader(std::move(reader)), m_content(std::move(content)), m_settings(settings) {}

        // The micromaps of `triangleCount` triangles of `indices` (into `uvs`) with texture `path`'s
        // alpha (or an opacity map's `channel`, inverted if asked) against `alphaClip`: from the cache, or baked now. Null if the
        // image can't be read.
        std::shared_ptr<const MicromapBake> Get(const std::vector<donut::math::float2>& uvs, const uint32_t* indices,
            size_t triangleCount, const std::string& path, float alphaClip, uint32_t channel = 3, bool invert = false);

        // Where bakes are kept on disk (a project's Cache/Micromaps), so a scene bakes once, not every
        // time it opens; named by what they're made from (the texture file's bytes, not its name).
        // Empty: memory only.
        void SetFolder(const std::filesystem::path& folder) { m_folder = folder; }

        // An upload starts and ends: at its end, what it didn't ask for goes.
        void BeginUpload();
        void EndUpload();
        // Texture files changed on disk: everything is read and baked again.
        void Forget();

        // What the last upload asked for (for the log).
        struct Stats
        {
            size_t parts = 0;           // mesh parts with micromaps
            size_t baked = 0;           // of them, baked this upload
            size_t loaded = 0;          // read from the folder (the rest were in memory)
            size_t triangles = 0;
            size_t opaqueTriangles = 0;
            size_t transparentTriangles = 0;
            size_t microTriangles = 0;
            size_t unknownMicroTriangles = 0;
            size_t bytes = 0;
            double milliseconds = 0.0;  // baking (and reading images) this upload
            double imageMilliseconds = 0.0;   // of it, reading and decoding the textures
        };
        [[nodiscard]] const Stats& LastUpload() const { return m_stats; }

    private:
        struct Image
        {
            bool read = false;                          // the file has been read (this upload or before)
            uint64_t content = 0;                       // a hash of its bytes; 0: unreadable
            std::vector<uint8_t> bytes;                 // until decoded, or the upload ends
            std::shared_ptr<const AlphaImage> alpha;    // decoded when a bake needs it
        };
        Reader m_reader;
        ContentOf m_content;
        MicromapSettings m_settings;
        std::filesystem::path m_folder;
        std::unordered_map<std::string, Image> m_images;
        std::unordered_map<uint64_t, std::shared_ptr<const MicromapBake>> m_bakes;
        std::unordered_set<std::string> m_usedImages;
        std::unordered_set<uint64_t> m_usedBakes;
        Stats m_stats;
    };
}
