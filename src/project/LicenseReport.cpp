// RayEngine - the license report and a game's credits (LicenseReport.h).
// Copyright (c) 2026 RayEngine contributors.

#include "project/LicenseReport.h"
#include "project/Addons.h"
#include "project/AssetMeta.h"
#include "project/ThirdParty.h"

#include <algorithm>
#include <map>

namespace fs = std::filesystem;

namespace ray
{
    bool WantsSource(AssetType type)
    {
        return type == AssetType::Mesh || type == AssetType::Texture || type == AssetType::Sound || type == AssetType::Font
            || type == AssetType::Lookup;
    }

    static AssetSource AddonSource(const AddonInfo& info)
    {
        AssetSource source;
        source.assetName = info.name;
        source.author = info.author;
        source.license = info.license;
        source.link = info.link;
        source.attribution = info.credit;
        return source;
    }

    LicenseReport MakeLicenseReport(const fs::path& assetsFolder, const AssetDatabase& assets, const std::unordered_set<Guid>* only)
    {
        // The files counted: an object of a split file is its file.
        std::unordered_set<Guid> wanted;
        if (only)
            for (const Guid& guid : *only)
            {
                const AssetRecord* record = assets.Find(guid);
                wanted.insert(record && !record->object.empty() ? record->parent : guid);
            }

        LicenseReport report;
        std::vector<LicenseGroup> groups;
        const std::vector<Addon> addons = ListAddons(assetsFolder, assets);
        for (const auto& [path, guid] : assets.Paths())
        {
            const AssetRecord* record = assets.Find(guid);
            if (!record || !record->object.empty() || IsEngineAssetPath(path) || (only && !wanted.count(guid)))
                continue;
            AssetSource source;
            bool known = ReadMetaSource(MetaPathFor(assetsFolder / FromUtf8(path)), source);
            // An add-on's file with no source of its own: the add-on's.
            if (const Addon* addon = known ? nullptr : AddonOf(addons, path); addon && record->type != AssetType::Other)
            {
                source = AddonSource(addon->info);
                known = true;
            }
            if (!known)
            {
                if (WantsSource(record->type))
                    report.unrecorded.push_back(path);
                continue;
            }
            ++report.files;
            if (source.license == "Not sure")
                ++report.notSure;
            if (source.attribution)
                ++report.attribution;
            if (source.madeByMe)
                ++report.ownWork;
            switch (source.generativeAi)
            {
            case GenerativeAi::Yes: ++report.madeWithAi; break;
            case GenerativeAi::Unknown: ++report.aiUnknown; break;
            case GenerativeAi::Unset: ++report.aiUnanswered; break;
            case GenerativeAi::No: break;
            }
            auto group = std::find_if(groups.begin(), groups.end(), [&](const LicenseGroup& g) { return g.source == source; });
            if (group == groups.end())
            {
                groups.push_back({ source, {} });
                group = groups.end() - 1;
            }
            group->paths.push_back(path);   // (Paths() is sorted)
        }
        // An add-on's code is in every game the project builds, whichever of its assets are used.
        for (const Addon& addon : addons)
            if (const AssetSource source = AddonSource(addon.info); addon.code
                && std::none_of(groups.begin(), groups.end(), [&](const LicenseGroup& g) { return g.source == source; }))
                groups.push_back({ source, { addon.folder + "/" + kAddonFileName } });
        std::sort(groups.begin(), groups.end(), [](const LicenseGroup& a, const LicenseGroup& b) {
            if (a.source.assetName != b.source.assetName)
                return a.source.assetName < b.source.assetName;
            return a.source.author < b.source.author;
        });
        report.groups = std::move(groups);
        return report;
    }

    std::string CreditLine(const AssetSource& s)
    {
        if (!s.attributionText.empty())
            return s.attributionText;
        std::string line = s.assetName.empty() ? "(unnamed)" : "\"" + s.assetName + "\"";
        if (!s.author.empty())
            line += " by " + s.author;
        if (!s.license.empty())
            line += " (" + s.license + ")";
        if (!s.link.empty())
            line += ", " + s.link;
        return line;
    }

    std::string CreditsText(const std::string& gameName, const LicenseReport& report, const CreditsOptions& options)
    {
        std::string out;
        out += gameName.empty() ? std::string("Credits") : gameName + "\n\nCredits";
        out += "\n";

        // The assets: one line per source (identical records already together), the team's own left out.
        std::vector<std::string> lines;
        for (const LicenseGroup& group : report.groups)
        {
            const AssetSource& s = group.source;
            if (s.madeByMe || (options.attributionOnly && !s.attribution))
                continue;
            const std::string line = CreditLine(s);
            if (std::find(lines.begin(), lines.end(), line) == lines.end())
                lines.push_back(line);
        }
        if (!lines.empty())
        {
            out += "\nAssets\n\n";
            for (const std::string& line : lines)
                out += line + "\n";
        }

        // The denoiser plugin's notice, in a game that ships one: its maker's words (a vendor's licence may ask for
        // them in the credits; where a game has no credits screen, this file is the credit).
        if (!options.pluginNotice.empty())
            out += "\nDenoiser plugin\n\n";
        for (const std::string& line : options.pluginNotice)
            out += line + "\n";
        out += std::string("\n") + FreeTypeAttribution() + "\n";

        // The software it's built on (not the editor's own: its connection for agents, its icons, its
        // windows, its shader compiler).
        out += "\nSoftware\n\nMade with RayEngine\n";
        for (const ThirdPartyComponent& c : ThirdPartyComponents())
        {
            const std::string name = c.name;
            if (name == "cpp-httplib" || name == "Lucide icons" || name == "ImGuizmo" || name == "Dear ImGui"
                || name == "DirectX Shader Compiler")
                continue;
#ifndef __APPLE__
            if (name == "NRI" || name == "metal-cpp" || name == "Metal Shader Converter")
                continue;   // (only a Mac's game has them in it)
#endif
            if (name == "NVIDIA Streamline SDK" && options.pluginNotice.empty())
                continue;   // (a game without a denoiser plugin has none of it)
            out += name + " (" + c.licence + ")\n";
        }
        out += "\nEach one's license is in the licenses folder beside the game.\n";
        return out;
    }
}
