// RayEngine - an Import Assistant run left half way (docs/plans/asset-import.md, "Resuming"): what it
// had made and what the user had decided, kept in the pack's folder as `Import.json~` (the `~` keeps it
// out of the asset database) from the copy or the drafts until Finish or Cancel. On opening the project
// the editor offers Resume (the pack read again, the drafts taken up as they are) or Cancel. No GPU: tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include "ImportMake.h"
#include "project/AssetSource.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ray
{
    inline constexpr const char* kImportStateFileName = "Import.json~";

    struct ImportState
    {
        AssetSource source;
        bool inherited = false;
        bool copiedIn = false;            // the Assistant copied the folder in: Cancel removes it all
        std::string materialPrefix, prefabPrefix;
        bool layout = true;
        std::vector<Draft> drafts;        // none: left before the drafts were made
        std::map<std::string, std::string> sidecarsBefore;
        std::string showroom;             // the preview scene, Assets-relative
        std::string previousScene;        // the scene to go back to
        std::set<std::string> reviewed, leftOut;   // drafts' GUID text
        std::map<std::string, bool> pivots;        // a prefab draft's name -> bottom centre
        std::map<std::string, bool> tidy;          // a Tidy offer's path -> ticked
        bool setTexelDensity = false;              // the Textures page's
        float texelTarget = 1024.f;
        bool resizeFiles = false;
        bool convertToPng = false;
        std::set<std::string> splitChosen, joinChosen;   // files split or joined on the Prefabs page
        std::set<std::string> partsChosen;               // files made one prefab with a part per object
        std::set<std::string> edited;                    // drafts changed by hand (their materials carried into a remake)
        std::map<std::string, uint32_t> textureSizes;   // a texture's path -> its longer side chosen (none: as it is)

        friend bool operator==(const ImportState&, const ImportState&) = default;
    };

    // Into `<Assets>/<folder>/Import.json~`. False (with `error`) when it can't be written.
    bool WriteImportState(const std::filesystem::path& assetsFolder, const std::string& folder, const ImportState& state,
        std::string& error);
    // False when there is none or it can't be read.
    bool ReadImportState(const std::filesystem::path& assetsFolder, const std::string& folder, ImportState& state,
        std::string& error);
    void RemoveImportState(const std::filesystem::path& assetsFolder, const std::string& folder);
    // The folders (Assets-relative, sorted) holding one: imports left half way.
    std::vector<std::string> FindImportStates(const std::filesystem::path& assetsFolder);
}
