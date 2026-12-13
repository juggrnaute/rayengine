// RayEngine - textures compressed for the GPU (textures and lean packs, docs/plans/game-build.md):
// a picture (PNG, JPG, TGA, BMP, DDS) made into BC7, a quarter of the memory of the plain picture on the
// GPU (a byte a pixel against four), with its smaller copies (mips) made ahead, written as a DDS file
// in the project's Cache/Textures. The editor makes them in the background the first time a texture
// is drawn (it draws the plain picture meanwhile) and loads them from then on; a game's pack carries
// them instead of the pictures. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include "project/AssetMeta.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    // Bumped when what's written changes: older files are made again (2: normal maps' mips renormalized;
    // 3: blocks made to pack smaller).
    inline constexpr uint32_t kTextureCompressorVersion = 3;
    // Normal maps' own (so only they are made again): 4: their blocks no longer made alike.
    inline constexpr uint32_t kNormalMapCompressorVersion = 4;

    // How much picture quality may be traded for a smaller pack (bc7enc_rdo's entropy reduction: blocks
    // made more like their neighbours, so the pack's zstd finds repeats). 0: none. At 0.5, measured
    // 2026-10-27: a noisy photo packs 13% smaller (0.5 dB less close to the picture), game art and a
    // sky half to two thirds smaller (3 to 12 dB less, from 43 and 56 dB: still close); compressing
    // takes about 2.7 times as long. Normal maps take none of it (since 2026-11-25; they took half):
    // their errors show as light. On a smooth normal map (polished stone) half made the decoded normals
    // 0.75 degrees off on average and up to 2.6, against 0.14 and 1.0 plain, block by block: a grid of
    // dots in a light's reflection on a polished marble wall (2026-11-25: gone with View > Debug >
    // Compressed Textures off, and with every map but the normal map taken out still there).
    inline constexpr float kTextureSizeLambda = 0.5f;

    // What a texture holds, which decides how its mips are made: colour (averaged as light, read
    // decoded from sRGB), data (roughness, height: averaged as numbers) or a normal map (averaged as
    // directions and made unit length again, so far-off bumps don't turn flat and too shiny).
    enum class TextureUse { Color, Data, Normal };

    struct TextureImage
    {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> rgba;      // 8 bits a channel, rows from the top
    };

    // Whether a picture of this kind can be compressed (PNG, JPG, TGA, BMP, and DDS: decoded first, its
    // own blocks and mips made again, assets/DdsDecode; not HDR pictures).
    bool CanCompressTexture(const std::string& path);

    // Reads a picture file's bytes. False, with `error`, if it isn't one of those.
    bool DecodeTextureImage(const std::vector<uint8_t>& file, TextureImage& out, std::string& error);
    // A picture's size from its header, without decoding it. False if it isn't one that can be read.
    bool ReadTextureSize(const std::vector<uint8_t>& file, int& width, int& height);
    // Whether it holds 16 bits a channel (a PNG heightmap, say), and how many channels its file has (1 to 4).
    bool TextureIs16Bit(const std::vector<uint8_t>& file);
    int TextureChannelCount(const std::vector<uint8_t>& file);

    // The picture with all its mips, each in BC7, as a DDS file's bytes, its mips made for `use`
    // (Color is marked sRGB; the GPU may read it the other way too: Donut swaps the format's view).
    // `threads`: 0 for as many as the machine has. `sizeLambda`: quality traded for a smaller pack (0 none).
    // `oneChannel`: its red alone, in BC4 (half BC7's memory: a packed roughness map with nothing beside
    // it; read as (red, 0, 0, 1)); data mips.
    std::vector<uint8_t> CompressTexture(const TextureImage& image, TextureUse use, unsigned threads = 0,
        float sizeLambda = kTextureSizeLambda, bool oneChannel = false);

    // A texture's import settings applied to its picture (AssetMeta.h): green flipped, then halved
    // (averaged as `use` says) until its longer side is at most Max Size.
    void ApplyTextureImport(TextureImage& image, const TextureImportSettings& settings, TextureUse use);

    // The compressed file's name for a texture asset at a content hash (the asset database's), so an
    // edited picture is compressed again, made for a use: "<guid>-<hash>-<version>-<c|n|d>.dds". A
    // texture used two ways (a picture first set as Base Color by mistake, then as a Normal Map) has a
    // copy for each, each made right (2026-10-27: "what if the normal map isnt assigned to a
    // shader material yet": nothing is made until something draws it).
    std::string CompressedTextureName(const Guid& guid, uint64_t contentHash, TextureUse use);
    // Its place: <cache>/Textures/<name>.
    std::filesystem::path CompressedTexturePath(const std::filesystem::path& cacheFolder, const Guid& guid, uint64_t contentHash,
        TextureUse use);
    // The copy to load for `use`: its own if made, else one made for another use (only the mips differ:
    // better than the picture), else empty. `exists` says whether a file is there (on disk or in a pack).
    std::filesystem::path FindCompressedTexture(const std::filesystem::path& cacheFolder, const Guid& guid, uint64_t contentHash,
        TextureUse use, const std::function<bool(const std::filesystem::path&)>& exists);

    // Compresses `source` into `destination` (written to a temporary file first, then moved in place;
    // the same texture's older files for the same use in that folder removed). False, with `error`, if it couldn't.
    bool CompressTextureFile(const std::filesystem::path& source, TextureUse use, const std::filesystem::path& destination,
        std::string& error, unsigned threads = 0, const TextureImportSettings& settings = {});

    // What a DDS file holds (the tests; and checking a file): its size, mips, and whether it's BC7.
    struct DdsInfo
    {
        uint32_t width = 0, height = 0, mips = 0;
        bool bc7 = false, srgb = false;
        bool bc4 = false;               // one channel (a packed roughness map alone)
        size_t dataOffset = 0;          // where the first mip's blocks start
    };
    bool ReadDdsInfo(const std::vector<uint8_t>& file, DdsInfo& info);

    // Texture Quality (the game's graphics settings, 2026-11-16): 0 Full, 1 Half (each side halved, a
    // quarter of the memory), 2 Quarter (a sixteenth). A texture is never made smaller than
    // kTextureQualityFloor on its longer side (small pictures cost little, and lose the most).
    inline constexpr uint32_t kTextureQualityMost = 2;
    inline constexpr uint32_t kTextureQualityFloor = 256;
    // How many of its biggest mips a `width` x `height` texture with `mips` of them loses at `quality`.
    uint32_t TextureMipsToDrop(uint32_t width, uint32_t height, uint32_t mips, uint32_t quality);
    // A compressed texture's file (CompressTexture's: BC7, all its mips) without its `drop` biggest
    // mips: the next one becomes the picture. False, `file` untouched, if it isn't such a file or
    // hasn't that many to lose.
    bool DropDdsMips(std::vector<uint8_t>& file, uint32_t drop);
}
