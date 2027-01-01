// RayEngine - pictures packed inside a mesh file: many FBX files, and nearly every .glb, carry their
// textures in themselves rather than beside them. The Import Assistant unpacks them into the project
// first (ImportMake's UnpackTextures), then makes materials from them as it does from loose ones.
// No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // One picture inside a mesh file. (Not PackedTexture: that is the renderer's, several maps packed into one, SceneUpload.h.
    // Two types of one name crashed the first import of a file with pictures inside: 2026-12-30; TypeNameTests.)
    struct EmbeddedTexture
    {
        std::string name;                 // a file name to give it, its extension by what it really is
        std::vector<std::string> links;   // how the file's materials name it (SlotMaterial::textures' second)
        std::vector<uint8_t> bytes;
        bool readable = true;             // false: a kind this engine can't read (WebP, PSD)
    };

    // The pictures packed inside a mesh file, with nothing else of it read. False (with `error`) when the
    // file can't be read at all; a file without any gives none.
    bool ReadPackedTextures(const std::filesystem::path& path, std::vector<EmbeddedTexture>& textures, std::string& error);

    // A material's link to a packed picture the file gives no name: "*3", its fourth picture.
    inline constexpr char kPackedLink = '*';

    // What a picture is, from its first bytes: ".png", ".jpg", ".dds", ".bmp", ".webp", ".psd", ".exr", ".hdr",
    // ".tif" or ".ktx2"; "" when they don't say (a TGA has no mark).
    std::string PictureExtension(const std::vector<uint8_t>& bytes);
    // A name to give one: `wanted`'s last part (a maker's path has their folders in it; none of them are used)
    // made safe as a file name, its extension what the picture really is.
    std::string PackedTextureName(const std::string& wanted, const std::vector<uint8_t>& bytes);

    // What to say when a mesh file is imported with `names` packed inside and none of them unpacked near it
    // ("" when there are none, or one is).
    std::string PackedTexturesNote(const std::filesystem::path& meshFile, const std::vector<std::string>& names);

    // The two formats' own, used by the above.
    bool ReadPackedTexturesFbx(const std::filesystem::path& path, std::vector<EmbeddedTexture>& textures, std::string& error);
    bool ReadPackedTexturesGltf(const std::filesystem::path& path, std::vector<EmbeddedTexture>& textures, std::string& error);
}
