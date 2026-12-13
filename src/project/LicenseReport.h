// RayEngine - the license report and a game's credits (docs/plans/asset-import.md, "License report"):
// every source recorded in the project's sidecars (AssetSource.h), the files with the same record put
// together, with what's missing or unsure counted; and from it, the credits a game build writes (its
// assets' sources, the engine's third-party notices, NVIDIA's placeholders). For a game, only the
// assets it uses (FindGameAssets): a placeholder cut from the game isn't credited (2026-11-20).
// No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetDatabase.h"
#include "project/AssetSource.h"

#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace ray
{
    // Kinds of file that come from somewhere (bought, downloaded, recorded): the ones a source is
    // asked of (the Explorer's missing-source dot). Code, scenes, prefabs and materials are made in the
    // project (a pack's, made by the Import Assistant, carry its source but don't need one).
    bool WantsSource(AssetType type);

    // Files with the same source, together.
    struct LicenseGroup
    {
        AssetSource source;
        std::vector<std::string> paths;   // Assets-relative, sorted
    };

    struct LicenseReport
    {
        std::vector<LicenseGroup> groups;     // by name (then author)
        std::vector<std::string> unrecorded;  // files that should have a source and have none (WantsSource)
        // Files counted (each file once, in its group).
        size_t files = 0;           // with a source
        size_t notSure = 0;         // their license "Not sure"
        size_t attribution = 0;     // attribution required
        size_t madeWithAi = 0;      // generative AI: Yes
        size_t aiUnknown = 0;       // generative AI: Unknown
        size_t aiUnanswered = 0;    // generative AI not answered
        size_t ownWork = 0;         // made by the team
    };

    // The report for every asset (`only` null), or only those (a game's: FindGameAssets). An object of a
    // split mesh file counts as its file. The engine's own assets aren't counted.
    LicenseReport MakeLicenseReport(const std::filesystem::path& assetsFolder, const AssetDatabase& assets,
        const std::unordered_set<Guid>* only = nullptr);

    struct CreditsOptions
    {
        // Only the assets whose license requires attribution (else every one with a license; the
        // default: 2026-11-20). The team's own work is never listed.
        bool attributionOnly = false;
        // What the game's denoiser plugin asks to be shown where software is credited, a line each (its maker's
        // notice: render/DenoiserPlugin.h). Empty: no plugin goes with the game.
        std::vector<std::string> pluginNotice;
    };

    // One group's credit line: its own attribution text when it has one, else its name, author, license
    // and link.
    std::string CreditLine(const AssetSource& source);

    // A game's credits, as text: its name, the assets' credits, NVIDIA's (its attribution as Help > About shows it:
    // the engine's proposal, not yet approved by NVIDIA), and the software the game is
    // built on (project/ThirdParty.h; each one's license text is in the game's licenses folder).
    std::string CreditsText(const std::string& gameName, const LicenseReport& report, const CreditsOptions& options);

    // The credits file a game build writes beside the game, and into its pack's Cache (the Credits component reads it).
    inline constexpr const char* kCreditsFileName = "Credits.txt";
}
