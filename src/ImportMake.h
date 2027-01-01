// RayEngine - the Import Assistant's last step (docs/plans/asset-import.md): making what the user
// confirmed. Files Tidy offers go to the Recycle Bin; the rest are moved into the pack's layout
// (Meshes, Textures, Sounds, Other; license files at its top), keeping their sidecars and so their
// GUIDs; the pack's Source.json is written; then the materials, the meshes' slot assignments and
// Pivot, and the prefabs with their colliders. Nothing is made before this. No GPU: tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include "assets/ImportGuess.h"
#include "project/AssetSource.h"
#include "project/Guid.h"

#include <donut/core/math/math.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ray
{
    // What a file is, for the layout.
    // MeshBuffer: a .gltf's .bin, kept beside its mesh (the .gltf names it).
    enum class ImportFileKind { Mesh, MeshBuffer, Texture, Sound, License, Material, Prefab, Other };
    ImportFileKind ImportFileKindOf(const std::string& path);
    // Its folder in the layout ("Meshes", "Textures", ..., "" for the pack's top).
    const char* LayoutFolderOf(ImportFileKind kind);
    // The pack's folder: "Packages/<asset name> - <author>" (either alone if the other is empty),
    // made safe as a folder name.
    std::string PackFolderFor(const AssetSource& source);

    // Where each file goes in the layout (Assets-relative paths, `pack` the pack's folder): by what
    // it is, flat in its folder; two of the same name get " 2", " 3". Files already in place stay.
    std::map<std::string, std::string> PlanLayout(const std::string& pack, const std::vector<std::string>& files);

    // A pack's files, Assets-relative (`folder` and everything under it), sidecars left out, sorted.
    std::vector<std::string> ListPackFiles(const std::filesystem::path& assetsFolder, const std::string& folder);

    // How far a long step has got, read by the editor's progress bar while a worker runs it.
    struct ImportProgress
    {
        std::atomic<size_t> done{ 0 };
        std::atomic<size_t> total{ 0 };
        std::atomic<int> stage{ 0 };   // which step of the caller's (its own numbering)
    };

    // What the guesses need from a pack's files: its pictures looked at, its meshes measured. Slow (it
    // decodes pictures and reads every mesh, on every core): the editor runs it off the main thread.
    // Pictures the pack's own material files already place aren't decoded (their names and those
    // files say what they are).
    struct PackScan
    {
        std::vector<std::string> files;
        std::vector<TextureInput> textures;
        // Every object of each file holding several, measured (MeasureObjects): those of split files are in
        // `meshes` too; the rest wait for the Prefabs page's Split.
        std::vector<MeshFacts> objects;
        std::vector<MeshFacts> meshes;
        size_t sounds = 0, others = 0;
        std::vector<std::string> problems;
        PackFiles pack;              // the pack's own material files, if it came with any
        size_t unpacked = 0;         // pictures unpacked from its mesh files just now (UnpackTextures)
    };
    // Reading a pack unpacks the pictures inside its mesh files first (UnpackTextures).
    PackScan ScanPack(const std::filesystem::path& assetsFolder, const std::string& folder, ImportProgress* progress = nullptr);

    // Pictures packed inside the pack's mesh files (PackedTextures.h), written out as files the materials can
    // use: in "<mesh> Textures" beside each mesh. One the pack already has is used as it is: the same picture
    // under any name (unpacked before, or shipped loose as well), or one saved again as another kind under the
    // same name. Kinds the engine can't read are left inside, and `problems` says so.
    struct UnpackedTextures
    {
        std::map<std::string, std::map<std::string, std::string>> links;   // mesh file -> its materials' link -> the file
        std::vector<std::string> written;                                  // the new files
        std::vector<std::string> problems;
    };
    UnpackedTextures UnpackTextures(const std::filesystem::path& assetsFolder, const std::vector<std::string>& files);

    // Tidy's offers: files nothing will use, grouped by why. Files for other engines, maps not needed
    // and duplicates come ticked; "not sure" unticked. Never offered: meshes, sounds, license files and
    // textures a material uses. A pack's own material files and sidecars are other engines' files: read
    // into the guesses already, then offered.
    enum class TidyGroup { OtherEngines, NotNeeded, Duplicates, NotSure };
    const char* TidyGroupName(TidyGroup group);
    struct TidyItem
    {
        std::string path;
        TidyGroup group = TidyGroup::NotSure;
        std::string why;
        bool ticked = false;
    };
    // `sidecars`: the other engine's sidecars (PackFiles::sidecars), offered once they've been read.
    std::vector<TidyItem> TidyItems(const std::vector<std::string>& files, const std::vector<UnusedTexture>& unused,
        const std::vector<std::string>& usedTextures, const std::vector<std::string>& sidecars = {});

    struct MaterialPlan
    {
        std::string name;            // "M_Column_01"
        Guid shader;
        std::vector<SlotGuess> slots;   // texture paths as they are before the layout moves them
        bool emission = false;
        MaterialValues values;          // numbers and colours (from the pack's own material)
        bool cutout = false;
        float alphaClip = 0.5f;
    };

    struct PrefabPlan
    {
        std::string name;            // "Prop_Column_01"
        std::string mesh;            // its path before the layout
        std::vector<std::pair<std::string, std::string>> slots;   // slot name, MaterialPlan name ("" none)
        ColliderGuess collider = ColliderGuess::Convex;
        bool pivotBottomCentre = false;
        donut::math::box3 bounds = donut::math::box3::empty();   // the mesh's, as authored (a Box collider fits it)
        // Parts: an Empty with these as its parts, each one of the file's objects with its own mesh, Materials and
        // Collider (its `mesh` "<file>><object>"); `mesh` then is the file. Empty: one object, as above.
        std::vector<PrefabPlan> parts;
        // A part's place in its prefab: its object's pivot in the file (MeshFacts::origin).
        donut::math::float3 position = { 0.f, 0.f, 0.f };
    };

    struct ImportPlan
    {
        std::string pack;            // Assets-relative: the pack's folder
        AssetSource source;
        std::vector<std::string> files;     // every file of the pack, Assets-relative, as it is now
        std::vector<std::string> recycle;   // the ones Tidy ticked
        bool layout = true;                 // rebuild the folder's layout
        std::vector<MaterialPlan> materials;
        std::vector<PrefabPlan> prefabs;
        // The Textures page's sizes (longer side; textures kept as they are aren't listed), applied at
        // Finish: each texture's Max Size (the file kept), or with `resizeFiles` the files themselves.
        std::vector<std::pair<std::string, uint32_t>> textureSizes;
        bool resizeFiles = false;
        bool convertToPng = false;   // the pack's TGA and BMP textures rewritten as PNG at Finish (ConvertTexturesToPng)
        // Materials drafted already, by name: prefabs drafted again (a file split or joined) use them.
        std::map<std::string, Guid> knownMaterials;
    };

    enum class DraftKind { Material, Prefab };
    struct Draft
    {
        DraftKind kind = DraftKind::Material;
        std::string name;            // the plan's name (MaterialPlan::name, PrefabPlan::name)
        std::string path;            // Assets-relative, where it was written
        Guid guid;
        friend bool operator==(const Draft&, const Draft&) = default;
    };

    struct ImportResult
    {
        std::map<std::string, std::string> moved;   // old path to new
        std::vector<std::string> made;               // new materials and prefabs
        std::vector<Draft> drafts;                   // the same, with what each is
        std::map<std::string, std::string> sidecarsBefore;   // mesh sidecars the drafts changed: their text before
        std::vector<std::string> recycled;
        std::vector<std::string> problems;           // what couldn't be done (the rest still was)
    };

    // A made asset's name with the user's prefix ("M_"), not doubled when the name already has it.
    std::string WithPrefix(const std::string& prefix, const std::string& name);

    // Moves files and folders to the Recycle Bin, all at once (the editor's: the system's; tests: a
    // folder). False: they stay.
    using RecycleCallback = std::function<bool(const std::vector<std::filesystem::path>&)>;

    // A picture written smaller to `to`: its longer side `longSide`, its shape kept, in its own format (PNG,
    // JPG at quality 95, TGA, BMP) and channels; each channel resized on its own (a packed map's don't mix).
    // `written` false with true returned: it's no bigger already. False (with `error`) for a picture of 16
    // bits a channel (it would lose them) or one that can't be read.
    bool WriteSmallerTexture(const std::filesystem::path& file, uint32_t longSide, const std::filesystem::path& to, bool& written,
        std::string& error);
    // Textures made smaller in place (Resize the files, permanent): the smaller ones written beside them,
    // the full-size ones to the Recycle Bin together, the smaller in their places. Their sidecars, and so
    // their GUIDs, stay. What couldn't be done, said (the rest still is).
    std::vector<std::string> ResizeTextureFiles(const std::vector<std::pair<std::filesystem::path, uint32_t>>& files,
        const RecycleCallback& recycle, ImportProgress* progress = nullptr);

    // TGA and BMP textures rewritten as PNG (lossless: the same pixels and channels, usually a third to a
    // half of the size), for the project's storage: the PNGs written beside them ("<name>.png", numbered if
    // taken), the originals to the Recycle Bin together, each sidecar renamed with its file (so its GUID,
    // and every material using it, stay). Others (PNG, JPG: re-saving would only lose; EXR: more than 8 bits)
    // are left. `converted` maps each old path to its new one (as given). What couldn't be done, said.
    std::vector<std::string> ConvertTexturesToPng(const std::vector<std::filesystem::path>& files, const RecycleCallback& recycle,
        std::map<std::filesystem::path, std::filesystem::path>* converted = nullptr);
    // Whether a file is one ConvertTexturesToPng converts (TGA, BMP).
    bool ConvertsToPng(const std::string& path);

    // The Assistant in two steps (drafts to look at in the showroom, then Finish or Cancel):
    // MakeDrafts writes the materials, the prefabs and the meshes' slots and Pivot (the files stay where
    // they are). FinishImport does what can't be undone: Tidy's Recycle Bin (the plan's `recycle`: left-out
    // drafts and the showroom scene too), the layout, the source. CancelImport recycles what MakeDrafts
    // made and puts the meshes' sidecars back. Each runs on a worker, the asset watch held.
    ImportResult MakeDrafts(const std::filesystem::path& assetsFolder, const ImportPlan& plan, ImportProgress* progress = nullptr);
    // The materials set on prefab drafts, carried into the drafts made again of the same file (Split, Join, Parts:
    // 2026-11-22, "it really needs to be foolproof"). Read from the old drafts before they go: by each
    // object's mesh and slot name, and by slot name alone (for an object that was part of a joined mesh, or a
    // joined mesh that was objects: taken when every old draft agreed). Carry writes them into the new drafts'
    // Materials, by mesh and slot first, else by slot name; a slot with nothing carried keeps its guess.
    struct CarriedMaterials
    {
        std::map<std::pair<std::string, std::string>, std::string> byMeshAndSlot;   // (mesh GUID, slot): material GUID ("" none)
        std::map<std::string, std::set<std::string>> bySlot;
        [[nodiscard]] bool Empty() const { return byMeshAndSlot.empty(); }
    };
    void ReadCarriedMaterials(const std::filesystem::path& prefabFile, CarriedMaterials& into);
    void CarryMaterials(const std::filesystem::path& prefabFile, const CarriedMaterials& carried);

    ImportResult FinishImport(const std::filesystem::path& assetsFolder, const ImportPlan& plan, const RecycleCallback& recycle,
        ImportProgress* progress = nullptr);
    std::vector<std::string> CancelImport(const std::filesystem::path& assetsFolder, const std::vector<std::string>& made,
        const std::map<std::string, std::string>& sidecarsBefore, const RecycleCallback& recycle);

    // Both steps at once (drafts, then finish). Makes it all under `assetsFolder`. A step that fails is reported and the rest go on. With the
    // layout, folders left holding nothing but sidecars (the pack's old folders) go to the Recycle Bin
    // too. Runs on a worker in the editor, the asset watch held meanwhile.
    ImportResult MakeImport(const std::filesystem::path& assetsFolder, const ImportPlan& plan, const RecycleCallback& recycle,
        ImportProgress* progress = nullptr);
}
