// RayEngine - mesh file import.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshImport.h"
#include "assets/MeshTangents.h"

#include <algorithm>
#include <cctype>

namespace ray
{
    static std::string LowerExtension(const std::filesystem::path& path)
    {
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return ext;
    }

    bool IsMeshFile(const std::filesystem::path& path)
    {
        const std::string ext = LowerExtension(path);
        return ext == ".gltf" || ext == ".glb" || ext == ".fbx" || ext == ".hair";
    }

    bool ImportMeshFile(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings)
    {
        mesh = MeshData();
        const std::string ext = LowerExtension(path);
        bool ok = false;
        if (ext == ".gltf" || ext == ".glb")
            ok = ImportGltf(path, mesh, error, warnings);
        else if (ext == ".fbx")
            ok = ImportFbx(path, mesh, error, warnings);
        else if (ext == ".hair")
            ok = ImportHair(path, mesh, error, warnings);
        else
            error = "not a mesh file (expected .fbx, .gltf, .glb or .hair)";
        if (!ok)
            return false;

        if (std::string problem = ValidateMesh(mesh); !problem.empty())
        {
            error = problem;
            mesh = MeshData();
            return false;
        }
        if (ext != ".hair")   // (a strand's run along it: ImportHair)
            ComputeTangents(mesh);   // (for normal maps; the file's own are ignored: MikkTSpace on ours is what bakers expect)
        return true;
    }
}
