// RayEngine - File > License Report (2026-11-20): where every asset came from, from the sources
// recorded in each file's sidecar (project/LicenseReport.h). The same source on many files is one row;
// the files with none, the licenses marked Not sure, and what's made with generative AI are counted, so a
// team knows what it can ship and credit. The game's credits come from the same report.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/EditorWidgets.h"
#include "project/AssetMeta.h"

#include <donut/core/log.h>
#include <imgui.h>

#include <cfloat>

namespace ray
{
    void Editor::DrawLicenseReport()
    {
        if (!m_showLicenseReport)
            return;
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(860.f * m_scale, 560.f * m_scale), ImGuiCond_Appearing);
        if (!ImGui::Begin("License Report", &m_showLicenseReport, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking))
        {
            ImGui::End();
            return;
        }
        // Read when opened, when what it covers changes, and on Refresh (it reads every sidecar, and the
        // game's scenes for what they use).
        if (!m_licenseReportRead)
        {
            m_licenseReport = m_viewer.MakeProjectLicenseReport(m_licenseReportGameOnly);
            m_licenseReportRead = true;
        }
        const LicenseReport& r = m_licenseReport;
        const ImVec4 amber(0.88f, 0.66f, 0.23f, 1.f);

        if (ImGui::Checkbox("Only what the game uses", &m_licenseReportGameOnly))
            m_licenseReportRead = false;
        ImGui::SetItemTooltip("The assets the game's scenes and always-loaded prefabs use, as a build packs them (File > Build "
                              "Settings): what its credits name. Off: every asset in the project, placeholders cut from the game "
                              "included.");
        ImGui::SameLine();
        if (ImGui::Button("Refresh"))
            m_licenseReportRead = false;
        ImGui::SameLine();
        if (ImGui::Button("Copy Credits"))
        {
            ImGui::SetClipboardText(m_viewer.ProjectCreditsText().c_str());
            donut::log::info("Copied the game's credits (as a build writes them into Credits.txt).");
        }
        ImGui::SetItemTooltip("The game's credits as a build will write them (Credits.txt beside the game), to paste anywhere. "
                              "Which assets they name: File > Build Settings, Credits.");

        // What's counted.
        ImGui::Spacing();
        ImGui::Text("%zu %s from %zu %s.", r.files, r.files == 1 ? "file" : "files", r.groups.size(),
            r.groups.size() == 1 ? "source" : "sources");
        auto count = [&](size_t n, const char* text, bool warn, const char* tooltip) {
            if (n == 0)
                return;
            if (warn)
                ImGui::TextColored(amber, "%zu %s", n, text);
            else
                ImGui::TextDisabled("%zu %s", n, text);
            ImGui::SetItemTooltip("%s", tooltip);
        };
        count(r.unrecorded.size(), "with no source recorded (listed below)", true,
            "Meshes, textures, sounds, fonts and colour lookups with nowhere recorded that they came from: the credits can't "
            "name them. The Explorer marks them with an amber dot.");
        count(r.notSure, "with the license \"Not sure\"", true, "Find out what these may be used for before the game ships.");
        count(r.attribution, "asking for attribution", false, "Their credit lines are in the credits whichever way Credits is set.");
        count(r.madeWithAi, "made with generative AI", false, "Recorded as made with generative AI (Yes).");
        count(r.aiUnknown, "not known whether made with generative AI", true, "Recorded as Unknown.");
        count(r.aiUnanswered, "with generative AI not answered", false, "Their source doesn't say either way.");

        // The sources.
        ImGui::Spacing();
        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable
            | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
        const float tableHeight = std::max(ImGui::GetContentRegionAvail().y - (r.unrecorded.empty() ? 0.f : 140.f * m_scale), 120.f * m_scale);
        if (ImGui::BeginTable("sources", 6, flags, ImVec2(0.f, tableHeight)))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Source", 0, 2.2f);
            ImGui::TableSetupColumn("Author", 0, 1.4f);
            ImGui::TableSetupColumn("License", 0, 1.f);
            ImGui::TableSetupColumn("Attribution", 0, 0.8f);
            ImGui::TableSetupColumn("Generative AI", 0, 0.9f);
            ImGui::TableSetupColumn("Files", 0, 0.6f);
            ImGui::TableHeadersRow();
            int row = 0;
            for (const LicenseGroup& group : r.groups)
            {
                const AssetSource& s = group.source;
                ImGui::PushID(row++);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                // Its files, under it: a click shows one in the Explorer.
                const bool open = ImGui::TreeNodeEx("##files", ImGuiTreeNodeFlags_SpanAvailWidth, "%s",
                    s.assetName.empty() ? "(no name)" : s.assetName.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s.madeByMe ? "Own work" : s.author.c_str());
                ImGui::TableNextColumn();
                if (s.license == "Not sure")
                    ImGui::TextColored(amber, "%s", s.license.c_str());
                else
                    ImGui::TextUnformatted(s.license.empty() ? "-" : s.license.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s.attribution ? "Required" : "-");
                if (s.attribution && !s.attributionText.empty())
                    ImGui::SetItemTooltip("%s", s.attributionText.c_str());
                ImGui::TableNextColumn();
                switch (s.generativeAi)
                {
                case GenerativeAi::Yes: ImGui::Text("Yes%s%s", s.generativeAiTool.empty() ? "" : ": ", s.generativeAiTool.c_str()); break;
                case GenerativeAi::No: ImGui::TextUnformatted("No"); break;
                case GenerativeAi::Unknown: ImGui::TextColored(amber, "Unknown"); break;
                case GenerativeAi::Unset: ImGui::TextDisabled("-"); break;
                }
                ImGui::TableNextColumn();
                ImGui::Text("%zu", group.paths.size());
                if (open)
                {
                    if (!s.link.empty())
                    {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::Indent();
                        ImGui::TextLinkOpenURL(s.link.c_str(), s.link.c_str());
                        ImGui::Unindent();
                    }
                    for (const std::string& path : group.paths)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::Indent();
                        if (ImGui::TextLink(path.c_str()))
                        {
                            SelectAsset(path);
                            m_explorerReveal = path;
                            InspectAsset(path);
                        }
                        ImGui::Unindent();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        // The files with none: a click shows one (Record Source... in the Inspector).
        if (!r.unrecorded.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(amber, "No source recorded");
            ImGui::SameLine();
            ImGui::TextDisabled("(select one, or its folder, and Record Source... in the Inspector)");
            if (ImGui::BeginChild("unrecorded", ImVec2(0.f, 0.f), ImGuiChildFlags_Borders))
            {
                for (const std::string& path : r.unrecorded)
                    if (ImGui::TextLink(path.c_str()))
                    {
                        SelectAsset(path);
                        m_explorerReveal = path;
                        InspectAsset(path);
                    }
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }
}
