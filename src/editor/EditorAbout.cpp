// RayEngine - Help > About RayEngine: what the editor is, NVIDIA's attribution (its licence asks for
// it in an application's about box where DLSS is used) and the software it's built on, with a button
// to the licences shipped beside it (2026-11-12: "should we add an About or credits menu item").
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "ProgramFolder.h"
#include "project/ThirdParty.h"
#include "render/DenoiserPlugin.h"
#include "LogFile.h"
#include "Version.h"
#include "project/AssetFiles.h"

#include <donut/app/ApplicationBase.h>
#include <donut/core/log.h>
#include <imgui.h>

namespace ray
{
    void Editor::DrawAbout()
    {
        if (!m_showAbout)
            return;
        const float width = 760.f * m_scale;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(width, 0.f), ImGuiCond_Appearing);
        if (!ImGui::Begin("About RayEngine", &m_showAbout, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking))
        {
            ImGui::End();
            return;
        }
        ImGui::TextUnformatted("RayEngine");
        // (Its version: what a picture or a report should say it came from. Release notes: Help > Documentation.)
        ImGui::Text("Version %s", EngineVersionText().c_str());
        ImGui::TextDisabled("Built " __DATE__);
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.f);
        // An installed denoiser plugin, by its name alone: not its maker's notice or marks. The editor owes none for
        // what its user installed under the maker's own terms, and showing a maker's marks needs that maker's leave
        // (2026-12-08). The notice goes where the duty is: a built game's credits and splash.
        if (const DenoiserPlugin* plugin = LoadedDenoiserPlugin())
            ImGui::TextDisabled(plugin->BuiltIn() ? "Denoiser: %s, part of macOS" : "Denoiser plugin installed: %s", plugin->Name().c_str());
        ImGui::Spacing();
        ImGui::TextUnformatted(FreeTypeAttribution());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::SeparatorText("Built with");
        if (ImGui::BeginTable("##thirdParty", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
        {
            // The names as wide as the longest of them; what each is for and its licence share the rest,
            // wrapping where they're long. (Shared evenly by all three, the long names and licences were
            // cut off: "NVIDIA Streamline S", "DirectX Shader Com"; 2026-11-26.)
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("use", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("licence", ImGuiTableColumnFlags_WidthStretch, 1.f);
            for (const ThirdPartyComponent& c : ThirdPartyComponents())
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(c.name);
                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", c.use);
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", c.licence);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        const std::filesystem::path licences = ResourceFolder() / "licenses";
        std::error_code ec;
        const bool haveLicences = std::filesystem::is_directory(licences, ec);
        ImGui::BeginDisabled(!haveLicences);
        if (ImGui::Button("Show Licence Files"))
        {
            std::string error;
            if (!RevealInFileBrowser(licences / "THIRD_PARTY.md", error))
                donut::log::error("Couldn't show the licence files: %s", error.c_str());
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip(haveLicences ? "Every licence's full text, in the licenses folder beside the editor. Games built with "
                                             "RayEngine carry the same folder."
                                           : "No licenses folder beside the editor: run CMake's configure again to make it.");
        ImGui::End();
    }
}
