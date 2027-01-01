#pragma once
// RayEngine - reading a pack's own material files: packs bought for another engine come with that
// engine's materials (".mat"), prefabs (".prefab") and sidecars (".meta", set aside as ".meta~" by the
// asset database). They say for sure which textures make each material and which material goes in each
// slot of each mesh, which names alone can't (a pack's slots are often "Material #27"). The Import
// Assistant reads them first and guesses from names only where they say nothing
// (docs/plans/asset-import.md, phase 1). Text only, no GPU.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/core/math/math.h>

#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ray
{
    // One material file as written: its texture slots by key ("_BaseColorMap" -> a texture's guid),
    // its numbers and its colours.
    struct PackMaterialText
    {
        std::string name;                                            // m_Name
        std::vector<std::pair<std::string, std::string>> textures;   // key, guid (only slots with a texture)
        std::map<std::string, float> floats;
        std::map<std::string, donut::math::float4> colors;
    };
    PackMaterialText ParsePackMaterial(const std::string& text);

    // One mesh drawn by a prefab: the mesh's guid and the materials in its slots, in order ("" where
    // a slot has none or the engine's built-in default).
    struct PackRendererText
    {
        std::string meshGuid;
        std::string meshFileId;   // which mesh inside that file (a file of several: its sidecar names them)
        std::vector<std::string> materialGuids;
    };
    struct PackPrefabText
    {
        std::vector<PackRendererText> renderers;
        bool nested = false;     // made of other prefabs (not rebuilt yet)
    };
    PackPrefabText ParsePackPrefab(const std::string& text);

    // A sidecar: the file's guid and a mesh's material remaps (slot name -> material guid). (Not
    // how many meshes a file holds: a pack's sidecars can be older than its files, edited since.)
    struct PackSidecarText
    {
        std::string guid;
        std::vector<std::pair<std::string, std::string>> materialRemaps;
        // A mesh file's meshes by their file IDs (internalIDToNameTable, or the older fileIDToRecycleName):
        // the names its objects have. Empty when the file doesn't list them.
        std::map<std::string, std::string> meshNames;
    };
    PackSidecarText ParsePackSidecar(const std::string& text);

    // What a pack's own files say, with guids turned into the pack's paths (as the Assistant names
    // files: relative to the Assets folder, '/' separated).
    struct PackMaterial
    {
        std::string path;        // the .mat
        std::string name;
        std::vector<std::pair<std::string, std::string>> textures;   // key, texture path
        std::vector<std::string> missing;    // keys naming a texture the pack doesn't have (deleted, or re-saved under a new id)
        std::map<std::string, float> floats;
        std::map<std::string, donut::math::float4> colors;
        bool fromModel = false;  // a mesh file's own material (AddModelMaterials), not a material file
    };
    struct PackMeshSlots
    {
        std::string mesh;                     // the mesh file
        std::string prefab;                   // the prefab that says so ("" a sidecar's remap)
        std::vector<std::string> materials;   // in slot order: a .mat's path, "" none
        // A file holding several meshes, each drawn by the prefab with its own list: the lists, in no
        // known order (the guesses line them up against the slots' names). Empty for one list.
        std::vector<std::vector<std::string>> parts;
        std::map<std::string, std::string> bySlotName;   // a sidecar's remaps: slot name -> .mat path
    };
    // One mesh a pack's prefab draws, by which object of its file: several of one file's, drawn by
    // different prefabs, say the pack treats them as separate props (Split objects).
    struct PackObject
    {
        std::string mesh;       // the mesh file
        std::string prefab;     // the prefab drawing it
        std::string objectId;   // the file ID the prefab names it by
        std::string object;     // its name, from the file's sidecar; "" when the sidecar doesn't list them
        std::vector<std::string> materials;   // in slot order
    };
    struct PackFiles
    {
        std::vector<PackObject> objects;
        std::vector<PackMaterial> materials;
        std::vector<PackMeshSlots> meshes;
        std::vector<std::string> sidecars;    // the other engine's sidecars (Tidy offers them)
        int nestedPrefabs = 0;
        bool Empty() const { return materials.empty() && meshes.empty(); }
    };
    // Reads every material, prefab and sidecar of the other engine under `folder` (relative to
    // `assetsFolder`). Files it can't read are skipped.
    PackFiles ReadPackFiles(const std::filesystem::path& assetsFolder, const std::string& folder);

    // A mesh file's own materials, by the pictures it links to them (a model's materials say which
    // texture is which map as surely as a material file does): one PackMaterial each (path
    // "<mesh file>|<name>", keys as SlotMaterial::textures names them; one material of one name and
    // the same pictures in several files is one), and the mesh's slot names to them. A link names its
    // picture as the maker's computer had it, so it's found among `packFiles` (the pack's files,
    // relative to the Assets folder): beside the mesh file as written, else by its file name, else by
    // its name with another extension. A file none of whose links are found adds nothing (names decide);
    // one with any adds all its materials, those without pictures by their colours. Links not found, or
    // to pictures this engine can't read (inside the file, or only in a compressed format), are reported
    // in `problems`, one line per mesh file. `unpacked`: the pictures that were inside this file, link to the
    // file each became (ImportMake's UnpackTextures); these win over anything found by name.
    struct SlotMaterial;
    void AddModelMaterials(PackFiles& pack, const std::string& meshFile, const std::vector<SlotMaterial>& slots,
        const std::vector<std::string>& packFiles, std::vector<std::string>* problems = nullptr,
        const std::map<std::string, std::string>* unpacked = nullptr);
    // Where a link's picture is among `packFiles` ("" not found).
    std::string FindLinkedTexture(const std::string& meshFile, const std::string& written, const std::vector<std::string>& packFiles);

    // A pack material's base colour picture ("" none), and whether its file asks for it cut out by that
    // picture's alpha (alpha clipping on, or the cutout mode). Packs often leave clipping on for opaque
    // pictures: the scan looks at those pictures, and only one with clear pixels is cut out.
    std::string PackBaseColorTexture(const PackMaterial& material);
    bool PackMaterialAsksCutout(const PackMaterial& material);
}
