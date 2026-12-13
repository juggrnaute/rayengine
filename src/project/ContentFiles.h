// RayEngine - where a game's files are read from (game builds GB4): a project's folder on disk, or a
// pack file standing in for it. A built game's pack is "mounted" at a folder that doesn't exist on
// disk (its root); every read of a file under that folder then comes from the pack, so the code that
// loads projects (Project, the asset files, scenes, prefabs, materials, meshes, terrain, shaders,
// textures) reads a built game the same way it reads a project. Writes under it are refused: a built
// game is read-only. Elsewhere, everything is the disk as usual. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/PackFile.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace donut::vfs { class IFileSystem; }

namespace ray::ContentFiles
{
    // Serves `pack`'s files as if they were in the folder `root` (its paths relative to it).
    void Mount(const std::filesystem::path& root, std::shared_ptr<const PackReader> pack);
    void Unmount();
    // The pack mounted, if any (null: everything is the disk).
    [[nodiscard]] std::shared_ptr<const PackReader> Mounted();
    // Whether `path` is under the mounted root (so in the pack, or nowhere).
    [[nodiscard]] bool InPack(const std::filesystem::path& path);

    bool ReadBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes);
    bool ReadText(const std::filesystem::path& path, std::string& text);
    [[nodiscard]] bool Exists(const std::filesystem::path& path);
    // Where a file's bytes are, to read a part at a time (a streamed sound): the file on disk, or the
    // pack and the part of it the file is (only a file stored there uncompressed). False if neither.
    bool Locate(const std::filesystem::path& path, std::filesystem::path& file, uint64_t& offset, uint64_t& size);
    [[nodiscard]] bool IsFolder(const std::filesystem::path& path);
    // Every file under `folder`, at any depth, relative to it ('/' separators).
    [[nodiscard]] std::vector<std::string> ListFiles(const std::filesystem::path& folder);

    // A file system for Donut's (textures, compiled shaders): `folder` inside the mounted pack.
    std::shared_ptr<donut::vfs::IFileSystem> PackFileSystem(const std::filesystem::path& folder);
}
