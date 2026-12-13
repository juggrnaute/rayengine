// RayEngine - where assets came from (docs/plans/asset-import.md; the license report builds on it):
// the Import Assistant's Source page, kept as "source" in each asset's own sidecar, so it goes wherever
// the file goes, and a folder of mixed sources is no problem (2026-11-20: no Source.json, which
// handed its license to anything dropped into its folder later). A record of what the user said, not a
// judgement of what a license allows. Plain data, tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Json { class Value; }

namespace ray
{
    // The old way's file (a folder's source for everything under it): read only to be converted.
    inline constexpr const char* kSourceFileName = "Source.json";

    // Made with generative AI: no default (Unset), so nothing is marked No by accident.
    enum class GenerativeAi { Unset, No, Yes, Unknown };
    const char* GenerativeAiName(GenerativeAi ai);   // "", "No", "Yes", "Unknown"

    struct AssetSource
    {
        std::string assetName;       // "Ruins Kit"
        std::string author;          // "Moss & Stone", or "Own work"
        bool madeByMe = false;
        std::string link;            // where it came from
        std::string license;         // a kind: "Store license", "CC0", "CC BY", "Own work", "Other"
        bool attribution = false;    // the license asks for credit
        std::string attributionText;
        GenerativeAi generativeAi = GenerativeAi::Unset;
        std::string generativeAiTool;   // which, when Yes

        [[nodiscard]] bool Empty() const { return assetName.empty() && author.empty() && link.empty() && license.empty(); }
        friend bool operator==(const AssetSource&, const AssetSource&) = default;
    };
    // "Own work": what Made by me fills Author and License with (never the user's name).
    inline constexpr const char* kOwnWork = "Own work";
    // The License kinds offered (2026-11-19: kinds, not stores).
    // "Not sure": a source that can't be told (2026-11-20: "allows tallying up stuff that might be from
    // ambiguous sources"); the license report counts them.
    inline constexpr const char* kLicenseKinds[] = { "Store license", "CC0", "CC BY", "Own work", "Other", "Not sure" };
    // Made by me: Author and License set to Own work, no link or attribution.
    void MakeOwnWork(AssetSource& source);

    Json::Value AssetSourceJson(const AssetSource& source);
    AssetSource AssetSourceFromJson(const Json::Value& json);

    // A folder's Source.json (the old way, for ConvertSourceFiles). False if there is none or it can't be read.
    bool ReadFolderSource(const std::filesystem::path& folder, AssetSource& source, std::string& error);
    // An asset's own, in its sidecar ("source"): false if it has none.
    bool ReadMetaSource(const std::filesystem::path& metaPath, AssetSource& source);
    // Writes it into an existing sidecar, keeping its other fields (an empty one removes it).
    bool WriteMetaSource(const std::filesystem::path& metaPath, const AssetSource& source, std::string& error);

    // Where an asset came from: its sidecar's "source". False: none recorded.
    bool FindAssetSource(const std::filesystem::path& assetsFolder, const std::filesystem::path& asset, AssetSource& source);

    // The files under a folder (or the file itself) that are assets: not sidecars, hidden or temporary
    // files; `sidecarsOnly` those with a sidecar. Sorted.
    std::vector<std::filesystem::path> AssetFilesUnder(const std::filesystem::path& folder, bool sidecarsOnly, bool recursive = true);
    std::vector<std::filesystem::path> FilesWithSidecars(const std::filesystem::path& folder, bool recursive = true);
    // A folder's files' sources: how many files, how many have one, how many different ones; `shared` the one
    // when they all agree (offered for files dropped in, never applied without asking).
    struct FolderSources
    {
        size_t files = 0, recorded = 0, kinds = 0;
        std::optional<AssetSource> shared;
    };
    // `recursive` false: only the files directly in it (the neighbours of files dropped in).
    FolderSources ReadFolderSources(const std::filesystem::path& assetsFolder, const std::filesystem::path& folder, bool recursive = true);
    // The source written into each file's sidecar (an empty one removes it), made with a new GUID for a file
    // that has none yet. How many were; what couldn't be.
    size_t WriteFilesSource(const std::vector<std::filesystem::path>& files, const AssetSource& source, std::vector<std::string>& problems);
    // The old way (a folder's Source.json covering every file under it) converted: each written into the
    // sidecars of the files under its folder that have none, then removed. How many were.
    size_t ConvertSourceFiles(const std::filesystem::path& assetsFolder, std::vector<std::string>& problems);
}
