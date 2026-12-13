// RayEngine - the mesh cache: imported meshes saved in the project's Cache/ folder, so an
// unchanged FBX or glTF isn't parsed again on every start. One file per mesh asset:
// Cache/Meshes/<guid>.mesh. Derived data: deleting it is always safe.
//
// A cached mesh is used only if it was made from the same source bytes (size and content hash
// from the asset database) by the same importer version; otherwise the source is imported again.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"
#include "project/Guid.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    struct MeshCacheKey
    {
        uint64_t sourceHash = 0;
        uint64_t sourceSize = 0;
        uint32_t importerVersion = 0;

        friend bool operator==(const MeshCacheKey&, const MeshCacheKey&) = default;
    };

    std::filesystem::path MeshCachePath(const std::filesystem::path& cacheFolder, const Guid& guid);

    bool WriteMeshCache(const std::filesystem::path& file, const MeshData& mesh, const MeshCacheKey& key);

    // Reads a cached mesh. False if the file is missing, made from a different source or importer,
    // or damaged; the caller then imports the source again.
    bool ReadMeshCache(const std::filesystem::path& file, const MeshCacheKey& key, MeshData& mesh);

    // Loads a mesh asset: from the cache when it is current, else by importing the source file
    // (and refreshing the cache). `fromCache` says which happened.
    bool LoadMeshAsset(const std::filesystem::path& source, const std::filesystem::path& cacheFile, const MeshCacheKey& key,
        MeshData& mesh, std::string& error, std::vector<std::string>& warnings, bool& fromCache);
}
