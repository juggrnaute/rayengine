// RayEngine editor - add-ons (project/Addons.h, decision 0028): installing or updating one dropped on the editor (who
// made it, its license and whether it has code are shown before anything reaches the project), and what the
// Inspector says of a folder that is one.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "PluginInstall.h"
#include "SystemWords.h"
#include "Version.h"
#include "Viewer.h"
#include "editor/EditorIcons.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"

#include <donut/core/log.h>
#include <imgui.h>
#include <algorithm>
#include <chrono>

using namespace donut;

namespace ray
{
    namespace
    {
        std::string Megabytes(uint64_t bytes)
        {
            char text[32];
            std::snprintf(text, sizeof text, bytes < 1000000 ? "%.0f KB" : "%.1f MB", double(bytes) / (bytes < 1000000 ? 1e3 : 1e6));
            return text;
        }

        std::string Count(size_t n, const char* one, const char* many)
        {
            return std::to_string(n) + " " + (n == 1 ? one : many);
        }

        bool WebAddress(const std::string& link) { return link.rfind("https://", 0) == 0 || link.rfind("http://", 0) == 0; }
    }

    const std::vector<Addon>& Editor::Addons()
    {
        if (const AssetDatabase* assets = m_viewer.Assets(); assets && m_addonsVersion != m_viewer.AssetsVersion())
        {
            m_addonsVersion = m_viewer.AssetsVersion();
            m_addons = ListAddons(m_viewer.AssetsFolder(), *assets);
        }
        return m_addons;
    }

    void Editor::DrawAddonNote(const std::string& folder)
    {
        for (const Addon& addon : Addons())
        {
            if (addon.folder != folder)
                continue;
            const AddonInfo& info = addon.info;
            ImGui::PushTextWrapPos(0.f);
            ImGui::Text("An add-on: %s%s%s", info.name.c_str(), info.version.empty() ? "" : " ", info.version.c_str());
            if (!info.description.empty())
                ImGui::TextUnformatted(info.description.c_str());
            ImGui::TextDisabled("By %s. License: %s.", info.author.empty() ? "(not said)" : info.author.c_str(),
                info.license.empty() ? "(not said)" : info.license.c_str());
            if (WebAddress(info.link) && ImGui::TextLink(info.link.c_str()))
            {
                std::string error;
                if (!OpenWebPage(info.link, error))
                    log::warning("%s", error.c_str());
            }
            ImGui::TextDisabled("To update it, drop the newer one on the editor: what you changed here is kept where it can be.");
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
        }
    }

    // ---- Installing ------------------------------------------------------------------------------

    bool Editor::TakeDroppedAddon()
    {
        // One thing dropped anywhere on the window that is an add-on, or a .zip of one.
        if (m_droppedFiles.size() != 1 || m_viewer.ProjectFolder().empty() || !CouldBeAddon(m_droppedFiles[0]))
            return false;
        const std::filesystem::path source = m_droppedFiles[0];
        m_droppedFiles.clear();
        if (m_addonReading.valid())
        {
            log::warning("An add-on is being read already: wait for its window.");
            return true;
        }
        if (InPrefabMode() || m_playing)
        {
            log::warning("%s to install an add-on.", m_playing ? "Stop the game first" : "Leave prefab mode first");
            return true;
        }
        // What the project has now, taken along: the package is read on a thread of its own (a big one takes a while).
        std::unordered_map<Guid, std::string> owners;
        if (const AssetDatabase* assets = m_viewer.Assets())
            for (const auto& [path, guid] : assets->Paths())
                owners[guid] = path;
        ProjectNow now;
        now.root = m_viewer.ProjectFolder();
        now.addons = Addons();
        now.engineVersion = EngineVersionNumber();
        now.ownerOf = [owners = std::move(owners)](const Guid& guid) {
            const auto it = owners.find(guid);
            return it == owners.end() ? std::string() : it->second;
        };
        m_addonPackage = AddonPackage();
        m_addonSource = ToUtf8(source.filename());
        m_openAddonPrompt = true;
        m_addonReading = std::async(std::launch::async, [now = std::move(now), source]() {
            const AddonUnpack unpack = [](const std::filesystem::path& archive, const std::filesystem::path& folder, std::string& error) {
                return SystemInstallTools().unzip(archive, {}, folder, error);
            };
            bool isAddon = false;
            AddonPackage package = ReadAddonPackage(now, source, unpack, isAddon);
            if (!isAddon)
                package.error += ". (If it's a pack of assets: unpack it, then drop the folder in it on the Explorer)";
            return package;
        });
        return true;
    }

    void Editor::DrawAddonPrompt()
    {
        static const char* kTitle = "Install Add-on";
        if (m_openAddonPrompt)
        {
            ImGui::OpenPopup(kTitle);
            m_openAddonPrompt = false;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(520.f * m_scale, 0.f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        const float width = 130.f * m_scale;
        if (m_addonReading.valid())
        {
            if (m_addonReading.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            {
                ImGui::Text("Reading %s...", m_addonSource.c_str());
                ImGui::EndPopup();
                return;
            }
            m_addonPackage = m_addonReading.get();
        }
        const AddonPackage& p = m_addonPackage;
        const AddonInfo& info = p.info;
        ImGui::PushTextWrapPos(0.f);
        if (!info.name.empty())
        {
            if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
                ImGui::PushFont(bold, bold->LegacySize * 1.15f);
            else
                ImGui::PushFont(nullptr, 0.f);
            ImGui::TextUnformatted((info.name + (info.version.empty() ? "" : " " + info.version)).c_str());
            ImGui::PopFont();
            if (!info.description.empty())
                ImGui::TextUnformatted(info.description.c_str());
            ImGui::Spacing();
            ImGui::Text("By: %s", info.author.empty() ? "not said" : info.author.c_str());
            ImGui::Text("License: %s", info.license.empty() ? "not said (ask its author before shipping a game with it)" : info.license.c_str());
            if (!info.link.empty())
                ImGui::Text("From: %s", info.link.c_str());
        }
        if (!p.error.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.f, 0.55f, 0.45f, 1.f), "Can't be installed: %s.", p.error.c_str());
        }
        else
        {
            ImGui::Text("In it: %s%s, %s", Count(p.files, "file", "files").c_str(),
                p.codeFiles ? (" and " + Count(p.codeFiles, "code file", "code files")).c_str() : ", no code", Megabytes(p.bytes).c_str());
            if (!p.replaces.empty())
            {
                ImGui::Text("The project has it already%s, in %s: this one takes its place. The old one goes to the " RAY_BIN ".",
                    p.replacesVersion.empty() ? "" : (" (" + p.replacesVersion + ")").c_str(), p.replaces.c_str());
                auto list = [](const char* what, const std::vector<std::string>& files) {
                    if (files.empty())
                        return;
                    ImGui::Spacing();
                    ImGui::TextUnformatted(what);
                    for (size_t i = 0; i < std::min<size_t>(files.size(), 6); ++i)
                        ImGui::BulletText("%s", files[i].c_str());
                    if (files.size() > 6)
                        ImGui::BulletText("and %zu more", files.size() - 6);
                };
                list("Changed by you, and in this version too. The new version's is used; yours is in the " RAY_BIN ":", p.overwritten);
                list("Changed by you only, kept as you have them:", p.kept);
            }
            else
                ImGui::Text("It goes into Assets/%s.", info.name.c_str());
            for (const std::string& note : p.notes)
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1.f), "%s", note.c_str());
            if (p.codeFiles)
            {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1.f),
                    "It has code, which runs on your computer as any program does: it can read and change your files. "
                    "Install it only if you trust its author.");
                if (!p.replaces.empty())
                {
                    ImGui::TextUnformatted(p.newCode.empty() ? "Its code is the same as the installed one's." : "Code that is new or changed:");
                    for (size_t i = 0; i < std::min<size_t>(p.newCode.size(), 6); ++i)
                        ImGui::BulletText("%s", p.newCode[i].c_str());
                    if (p.newCode.size() > 6)
                        ImGui::BulletText("and %zu more", p.newCode.size() - 6);
                }
            }
        }
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        bool close = false;
        if (p.error.empty())
        {
            // (Enter doesn't install: with code in it, it should be a choice.)
            if (widgets::AccentButton(p.replaces.empty() ? "Install" : "Update", ImVec2(width, 0.f)))
            {
                std::string folder, error;
                if (InstallAddon(m_viewer.ProjectFolder(), p, folder, error))
                {
                    log::info("Installed the add-on %s%s%s.", info.name.c_str(), info.version.empty() ? "" : " ", info.version.c_str());
                    if (!error.empty())
                        log::warning("%s: %s.", info.name.c_str(), error.c_str());
                    m_touchedAssets.push_back(folder);   // (its code builds by itself, as any added)
                    SelectAsset(folder);
                    InspectAsset(folder);
                    m_explorerReveal = folder + "/" + kAddonFileName;
                }
                else
                    log::error("Couldn't install %s: %s.", info.name.c_str(), error.c_str());
                close = true;
            }
            ImGui::SameLine();
        }
        if (ImGui::Button(p.error.empty() ? "Cancel" : "Close", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            close = true;
        if (close)
        {
            DiscardAddonPackage(m_viewer.ProjectFolder());
            m_addonPackage = AddonPackage();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
