// RayEngine editor - installing a denoiser plugin's files (PluginInstall.h): the offer under Edit > Graphics
// Settings' Denoiser, and the window that shows what its maker asks, downloads, and says to restart.
// Everything it says of the plugin is the plugin's own words (its name, its prompt, its licence's address): the
// editor has none of its own about any maker's denoiser.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "project/AssetFiles.h"
#include "render/DenoiserPlugin.h"

#include <donut/core/log.h>
#include <imgui.h>

namespace ray
{
    void Editor::DrawPluginInstallOffer()
    {
        // An installed plugin whose files were downloaded: it can be uninstalled (at the next start: its files are in
        // use until then).
        if (const DenoiserPlugin* installed = LoadedDenoiserPlugin(); installed && !installed->Downloads().empty())
        {
            if (PluginUninstallRequested(installed->Folder()))
            {
                // (Short, and wrapped: the column is narrow, and a long line was cut off. 2026-12-08.)
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextDisabled("Removed when the editor restarts.");
                ImGui::PopTextWrapPos();
                if (ImGui::SmallButton("Keep it"))
                    RequestPluginUninstall(installed->Folder(), false);
            }
            else
            {
                if (ImGui::SmallButton(("Uninstall " + installed->Name()).c_str()))
                    RequestPluginUninstall(installed->Folder(), true);
                ImGui::SetItemTooltip("Removes %s files that Install downloaded, when the editor next starts (they are in use until "
                                      "then). It can be installed again afterwards. Games already built keep their copy.",
                                      installed->MakersPossessive().c_str());
            }
            return;
        }
        const DenoiserPlugin* plugin = OfferedDenoiserPlugin();
        if (!plugin)
            return;
        // (Once installed, until the restart: said in place of the button.)
        if (m_pluginInstall.Started() && !m_pluginInstall.Running() && m_pluginInstall.Succeeded())
        {
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextDisabled("Installed: restart the editor to use it.");
            ImGui::PopTextWrapPos();
            return;
        }
        if (ImGui::Button(("Install " + plugin->Name() + "...").c_str()))
            m_showPluginInstall = true;
        // (What it is, in the plugin's own first line: it may name its maker, which the editor's own text doesn't.)
        const std::string what = plugin->InstallPrompt().empty() ? plugin->Name() + "." : plugin->InstallPrompt().front();
        ImGui::SetItemTooltip("%s\nYou are shown its licence first; nothing is downloaded until you accept it.", what.c_str());
    }

    void Editor::DrawPluginInstall()
    {
        if (!m_showPluginInstall)
            return;
        DenoiserPlugin* plugin = OfferedDenoiserPlugin();
        if (!plugin)
        {
            m_showPluginInstall = false;
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(620.f * m_scale, 0.f), ImGuiCond_Appearing);
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::Begin(("Install " + plugin->Name() + "###pluginInstall").c_str(), &m_showPluginInstall,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::End();
            return;
        }
        ImGui::PushTextWrapPos(0.f);
        // What its maker asks to be said first, in its own words.
        for (const std::string& line : plugin->InstallPrompt())
        {
            if (line.empty())
                ImGui::Spacing();
            else
                ImGui::TextUnformatted(line.c_str());
        }
        ImGui::Spacing();
        uint32_t megabytes = 0;
        for (const PluginDownload& download : plugin->Downloads())
        {
            megabytes += download.megabytes;
            ImGui::TextDisabled("From %s", download.url.c_str());
        }
        ImGui::TextDisabled("About %u MB to download, into %s", megabytes, ToUtf8(plugin->Folder()).c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();

        const bool running = m_pluginInstall.Running();
        const bool finished = m_pluginInstall.Started() && !running;
        if (finished && m_pluginInstall.Succeeded())
        {
            ImGui::TextUnformatted("Installed. Restart the editor to use it: a plugin starts before the graphics device does.");
            if (ImGui::Button("Close"))
                m_showPluginInstall = false;
        }
        else if (running)
        {
            ImGui::Text("%s  (%u MB so far)", m_pluginInstall.Status().c_str(), m_pluginInstall.DownloadedMegabytes());
            ImGui::TextDisabled("You can close this window: the download goes on.");
        }
        else
        {
            if (!plugin->LicenceUrl().empty())
            {
                if (ImGui::Button(("Read " + plugin->MakersPossessive() + " licence...").c_str()))
                {
                    std::string error;
                    if (!OpenWebPage(plugin->LicenceUrl(), error))
                        donut::log::warning("%s", error.c_str());
                }
                ImGui::SetItemTooltip("%s", plugin->LicenceUrl().c_str());
            }
            ImGui::Checkbox(("I have read " + plugin->MakersPossessive() + " licence and accept its terms").c_str(), &m_pluginTermsAccepted);
            ImGui::BeginDisabled(!m_pluginTermsAccepted);
            if (ImGui::Button("Download and install"))
                m_pluginInstall.Start(plugin->Downloads(), plugin->Folder(), SystemInstallTools(), plugin->InstallStep());
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                m_showPluginInstall = false;
            // (A try that failed: why, and the buttons above to try again.)
            if (finished)
            {
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextColored(ImVec4(1.f, 0.55f, 0.45f, 1.f), "%s", m_pluginInstall.Status().c_str());
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::End();
    }
}
