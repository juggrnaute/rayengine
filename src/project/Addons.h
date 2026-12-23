// RayEngine - add-ons (decision 0028): a folder of shaders, materials, prefabs and code someone else made,
// with an Addon.json in it saying what it is. Installed into Assets/, where it's an ordinary folder: moved,
// changed or deleted like any other.
//
//   Assets/
//     Living Mist/
//       Addon.json            what it is: name, author, version, license (AddonInfo)
//       Living Mist.prefab    ... and whatever else, each with its .meta file; code too (.cpp, .h)
//       .addon-files.json     what was installed (each file's hash), so an update can tell what was changed
//
// What installing adds to copying a folder in: its files keep their GUIDs (its prefabs name its materials by
// them), who made it and whether it has code is known before anything reaches the project, and a newer
// version goes over an older one without losing what was changed. No GPU; tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    class AssetDatabase;

    inline constexpr const char* kAddonFileName = "Addon.json";
    inline constexpr const char* kAddonFilesName = ".addon-files.json";

    // Addon.json.
    struct AddonInfo
    {
        Guid id;                    // the add-on itself, the same in every version (an update is told by it)
        std::string name;           // also the folder it's installed to
        std::string author;
        std::string version;        // as its author writes it
        std::string license;        // "MIT", "CC0", "Store license"...
        std::string link;           // where it comes from
        std::string description;    // a line about it
        bool credit = true;         // its author goes in a game's credits even where only required credits do
        std::string engine;         // the oldest engine it works with ("0.1.1240"; empty: any)
    };
    bool ParseAddonInfo(const std::string& text, AddonInfo& info, std::string& error);
    std::string FormatAddonInfo(const AddonInfo& info);

    // One in the project: a folder of Assets/ with an Addon.json that can be read.
    struct Addon
    {
        std::string folder;         // Assets-relative
        AddonInfo info;
        bool code = false;          // it has a .cpp
    };
    std::vector<Addon> ListAddons(const std::filesystem::path& assetsFolder, const AssetDatabase& assets);
    // The one `path` (an asset's) is in; null: none.
    const Addon* AddonOf(const std::vector<Addon>& addons, const std::string& path);

    // Whether "0.1.1234" is older than `needed`.
    bool OlderEngine(const std::string& engine, const std::string& needed);

    // ---- Installing ----
    // A package, read and checked in a scratch folder in the project's Cache: a folder or a .zip of one, its
    // Addon.json at the top or one folder down.
    struct AddonPackage
    {
        std::filesystem::path staged;           // the add-on's folder, in the scratch folder
        AddonInfo info;
        size_t files = 0;                       // without .meta files, Addon.json and code
        size_t codeFiles = 0;
        uint64_t bytes = 0;
        // An update: the folder it's in now (Assets-relative), and what the update means there.
        std::string replaces;
        std::string replacesVersion;
        std::vector<std::string> newCode;       // code files it adds or changes
        std::vector<std::string> overwritten;   // changed in the project and in the update: the update's is used
        std::vector<std::string> kept;          // changed in the project only: kept as they are
        std::vector<std::string> notes;         // worth knowing (made for a newer engine)
        std::string error;                      // why it can't be installed; empty: it can
    };
    // Whether something dropped on the editor could be an add-on: a folder with an Addon.json, or a .zip.
    bool CouldBeAddon(const std::filesystem::path& dropped);
    // Unpacks a .zip into a folder.
    using AddonUnpack = std::function<bool(const std::filesystem::path& archive, const std::filesystem::path& folder, std::string& error)>;
    // What the project has, taken along so a package can be read on a thread of its own.
    struct ProjectNow
    {
        std::filesystem::path root;
        std::vector<Addon> addons;                              // (ListAddons)
        std::function<std::string(const Guid&)> ownerOf;        // the asset with a GUID ("": none)
        std::string engineVersion;
    };
    // Reads and checks `source`. `isAddon` false: it isn't one (a .zip of something else). Its other faults are in
    // the package's `error`. Touches nothing but the scratch folder.
    AddonPackage ReadAddonPackage(const ProjectNow& project, const std::filesystem::path& source, const AddonUnpack& unpack, bool& isAddon);
    // Puts a checked package into Assets/<its name>, or over the one it updates (which goes to the Recycle Bin).
    // `folder`: where it is, Assets-relative.
    bool InstallAddon(const std::filesystem::path& projectRoot, const AddonPackage& package, std::string& folder, std::string& error);
    // Forgets a package that isn't installed after all.
    void DiscardAddonPackage(const std::filesystem::path& projectRoot);
}
