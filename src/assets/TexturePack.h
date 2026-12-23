// RayEngine - texture packing B (spec 05, decided 2026-11-18): a material's single-value maps (its
// `channel` texture properties: Roughness Map, Metallic Map, Height Map) baked by the engine into one
// texture, each into a channel of its own (height in alpha, where BC7 keeps it most apart), compressed
// (BC7) in the project's Cache/Textures. One texture instead of two or three: a third of the memory and
// one read. Packed only when they come from two textures or more (one ORM already is one texture). The
// source files never change; the material keeps its slots and channels; until the packed texture is
// made, the material reads its sources (as before). No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "assets/TextureCompress.h"
#include "project/AssetDatabase.h"

#include <cstdint>
#include <filesystem>
#include <json/json.h>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    // Bumped when what's packed changes: older files are made again.
    inline constexpr uint32_t kTexturePackVersion = 2;   // (2: one map alone in BC4; a uniform metallic dropped; import settings)

    // One map going into a packed texture.
    struct TexturePackSource
    {
        std::string property;           // "RoughnessMap"
        std::string path;               // the texture's path in Assets/
        std::filesystem::path file;     // an engine texture's file (empty: under Assets/)
        Guid guid;
        uint64_t contentHash = 0;       // its content's (the asset database's): an edited texture is packed again
        uint8_t channel = 0;            // the channel it's read from in its texture (0 red .. 3 alpha)
        bool invert = false;            // read inverted (baked in: the packed one isn't)
        uint8_t into = 0;               // the packed texture's channel it goes to
        TextureImportSettings import;   // its texture's import settings (applied before packing; in contentHash)
    };

    struct TexturePack
    {
        std::vector<TexturePackSource> sources;
        // A metallic map that is one value everywhere (an ORM's black metallic) is dropped from the
        // picture and the value used as the material's Metallic number; where the shader has no such
        // number (a terrain layer: none without a map), only when it's 0.
        bool metallicMustBeZero = false;
        // Its file's name in Cache/Textures: "packed-<hash of the sources>-<version>.dds" (materials that
        // pack the same maps the same way share it).
        [[nodiscard]] std::string FileName() const;
        // What to call it where people read it (Stats > Memory, 2026-11-18): what its sources'
        // paths share, and what's in it: "Packages/Rock/T_Rock (packed: Roughness, Metallic, Height)".
        [[nodiscard]] std::string Description() const;
    };

    using TextureRecordFor = std::function<const AssetRecord*(const Guid&)>;

    // The pack for a material with `values` on the shader `header`: its `channel` textures that are set
    // (and pictures the compressor reads), each given a channel: Height Map alpha (without one, Opacity Map), the others red, green,
    // blue in the header's order. False (no pack) when they come from fewer than two textures, or there
    // are more than four. `find` gives a texture's record by GUID.
    bool PlanTexturePack(const ShaderHeader& header, const MaterialValues& values, const TextureRecordFor& find, TexturePack& pack);

    // Every pack for `values` on `header`: the material's own (above), and a Terrain shader's one per
    // layer, from its Layer<n> Roughness, Metallic and Height Maps (texture packing C).
    std::vector<TexturePack> PlanTexturePacks(const ShaderHeader& header, const MaterialValues& values, const TextureRecordFor& find);

    // A terrain layer's pack from its saved fields (a Terrain component's `layers` entry: "roughness",
    // "roughnessChannel", "roughnessInvert", and the same for metallic and height): the same pack as
    // PlanTexturePacks gives for it, for a game's build, which reads the files and not the scene.
    bool PlanTerrainLayerPack(const Json::Value& layer, const TextureRecordFor& find, TexturePack& pack);
    // A terrain layer entry's fields that are packed (for what a game build leaves out).
    inline constexpr const char* kTerrainLayerPackedFields[] = { "roughness", "metallic", "height" };

    // A material's single-value maps are packed even from one texture (texture packing D, 2026-11-18):
    // an ORM used alone loses its occlusion and, with a uniform metallic, its metallic too (then BC4);
    // a plain roughness map alone goes to BC4.

    // The packed picture: each source image's channel (inverted if asked) in its `into` channel, at the
    // largest source's size (smaller ones stretched, smoothly); channels nothing goes into are white.
    struct TexturePackImage
    {
        const TextureImage* image = nullptr;
        uint8_t channel = 0;
        bool invert = false;
        uint8_t into = 0;
    };
    TextureImage PackTextureImages(const std::vector<TexturePackImage>& inputs);

    // What packing found, kept beside the packed texture (<name>.json) for drawing it: the packed
    // channel each source went to (-1: a uniform metallic dropped) and that metallic's value.
    struct TexturePackLayout
    {
        std::vector<int> channels;      // one a source, in the pack's order
        float metallic = -1.f;          // (-1: none dropped)
        bool oneChannel = false;        // BC4: one map alone, half BC7's memory
    };
    std::filesystem::path TexturePackLayoutPath(const std::filesystem::path& packedFile);
    std::string FormatTexturePackLayout(const TexturePackLayout& layout);
    bool ParseTexturePackLayout(const std::string& text, TexturePackLayout& layout);

    // Reads the sources (under `assetsFolder`), applies their import settings, packs them and compresses
    // the result into `destination` (BC7, mips made as data; one map alone, after a uniform metallic is
    // dropped, in BC4 at half the memory), its layout beside it, written to temporary files first.
    // False, with `error`, if it couldn't.
    bool PackTextureFile(const TexturePack& pack, const std::filesystem::path& assetsFolder, const std::filesystem::path& destination,
        std::string& error, unsigned threads = 0);
}
