// RayEngine - mesh file import: glTF (.gltf, .glb), FBX (.fbx) and strands of hair (.hair) into MeshData.
// Each file becomes one mesh in the engine's convention (see MeshData.h).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    // Bumped whenever an importer changes what it produces, so cached meshes are re-imported.
    // 2: MikkTSpace tangents (vertices split where they differ; 2026-10-15); 3: skeletons, skins and clips
    // (animation A1); 4: each triangle's object (Split objects, 2026-11-20); 5: blend shapes.
    inline constexpr uint32_t kMeshImporterVersion = 5;

    // True for the extensions ImportMeshFile handles (any letter case).
    bool IsMeshFile(const std::filesystem::path& path);

    // Imports a mesh file. Returns false with `error` (what went wrong, in plain words) if the
    // file can't be used; `warnings` lists parts that were skipped.
    bool ImportMeshFile(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings);

    // The format-specific importers, used by ImportMeshFile.
    bool ImportGltf(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings);
    bool ImportFbx(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings);
    // Hair as strands (Cem Yuksel's .hair files; decision 0029): each strand a thin tube of triangles.
    bool ImportHair(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings);
}
