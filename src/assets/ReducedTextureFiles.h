// RayEngine - Texture Quality's files (the game's graphics settings, 2026-11-16): a folder of
// compressed textures seen with each one's biggest mips left out, so the GPU never gets them (a
// quarter of a texture's memory at Half, a sixteenth at Quarter). The files on disk and in a game's
// pack stay whole: one set serves every quality, and the setting can change while the game runs.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace donut::vfs { class IFileSystem; }

namespace ray
{
    // `folder` of `files` (a mounted path, "/cache"), read-only, every compressed texture in it without
    // the mips `quality` (1 Half, 2 Quarter: TextureMipsToDrop) takes; any other file as it is.
    // `files` must outlive it (it is the root this is mounted in).
    std::shared_ptr<donut::vfs::IFileSystem> ReducedTextureFiles(donut::vfs::IFileSystem* files, std::filesystem::path folder,
        uint32_t quality);

    // Where the compressed textures are read from at a quality: "/cache" (Full), "/cache-half", "/cache-quarter".
    const char* TextureQualityFolder(uint32_t quality);
}
