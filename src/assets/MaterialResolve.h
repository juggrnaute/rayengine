// RayEngine - works out what each material slot of a mesh renders with: the material asset
// assigned in the mesh's sidecar (with its textures), or else the mesh file's own colours.
// Plain data in, plain data out; problems become warnings, never a broken render.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MaterialAsset.h"
#include "assets/MeshData.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    struct ResolvedMaterial
    {
        Guid shader = kStandardShader;
        SurfaceType surface = SurfaceType::Opaque;
        float alphaClip = 0.5f;
        int copies = kDefaultDeformCopies;  // Deform D3
        bool perInstance = false;           // Deform D5
        bool ignoreSurfaceEffect = false;    // the scene's Surface Effect leaves it alone
        MaterialValues values;  // by property name; textures by GUID
        std::map<std::string, std::string> textures;    // texture property name: its Assets-relative path
        std::string name;       // the material asset's path, or the mesh file's own slot name
        std::string material;   // the material asset's path, or "" when the mesh file's colours are used
    };

    // A mesh file's own colours, as the Standard shader's values.
    ResolvedMaterial FromSlotMaterial(const SlotMaterial& slot);

    // One entry per slot of `mesh`, in slot order. `materials` holds every readable material
    // asset by GUID. Warnings name the mesh, the slot and what to fix.
    std::vector<ResolvedMaterial> ResolveMaterials(const std::string& meshPath, const MeshData& mesh,
        const MetaMaterials& assignments, const AssetDatabase& assets,
        const std::unordered_map<Guid, MaterialAsset>& materials, std::vector<std::string>& warnings);

    // A component's shader and the settings it holds (decision 0006: the Water's), as a material:
    // `settings` by property name ({"WaveHeight": 0.05}), textures found by GUID. `owner` names it
    // in warnings and as the material's name.
    ResolvedMaterial ResolveShaderSettings(const std::string& owner, const Guid& shader, const Json::Value& settings,
        const AssetDatabase& assets, std::vector<std::string>& warnings);
}
