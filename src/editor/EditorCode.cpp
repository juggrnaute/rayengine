// RayEngine - the project's code in the editor's Explorer: its .cpp and .h files are assets like the rest
// (2026-12-22, decision 0028; a Code folder of their own before). What's particular to them is here: Create >
// Component (a file with a component and its system, ready to fill in), their menu and their Inspector.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "editor/EditorWidgets.h"

#include "Viewer.h"
#include "play/CodeBuild.h"
#include "play/GameCode.h"
#include "project/AssetFiles.h"

#include <donut/core/log.h>

using namespace donut;

namespace ray
{
    void Editor::DrawCodeMenu()
    {
        if (ImGui::MenuItem("Open in Visual Studio", nullptr, false, !m_viewer.CodeSolution().empty()))
        {
            std::string error;
            if (!OpenWithDefaultProgram(m_viewer.CodeSolution(), error))
                log::warning("Couldn't open the code's solution: %s.", error.c_str());
        }
        ImGui::SetItemTooltip("All the project's code. (New files: make them here, in the Explorer.)");
        if (ImGui::MenuItem("Build Code", nullptr, false, m_viewer.HasCode() && !m_viewer.CodeBuilding()))
            m_viewer.BuildCode();
        ImGui::SetItemTooltip("The code builds by itself when the project opens and whenever a file of it is saved.");
    }

    void Editor::DrawCodeInspector(const AssetRecord& record)
    {
        const std::filesystem::path file = AssetFile(m_viewer.AssetsFolder(), record);
        if (ImGui::Button("Open"))
        {
            std::string error;
            if (!OpenInTextEditor(file, error))
                log::warning("Couldn't open %s: %s", record.path.c_str(), error.c_str());
        }
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextUnformatted("The project's code: every .cpp and .h file in Assets is built together, when the project opens and "
                               "whenever one is saved.");
        if (m_viewer.CodeBuilding())
            ImGui::TextDisabled("Building...");
        else if (const GameCode* loaded = m_viewer.Code(); loaded && loaded->Loaded())
            ImGui::TextDisabled("Loaded: %zu components, %zu systems%s", loaded->Components().size(), loaded->Systems().size(),
                m_viewer.CodeBroken() ? " (the last build had errors: see the Console)" : "");
        else
            ImGui::TextDisabled("Not loaded (see the Console)");
        ImGui::PopTextWrapPos();
    }

    void Editor::CreateComponentIn(const std::string& parent)
    {
        m_componentFolder = parent;
        m_componentError.clear();
        m_componentName[0] = 0;
        m_openComponentPrompt = true;
    }

    void Editor::DrawComponentPrompt()
    {
        // (Named before it's made, unlike the other Create items: the file, its struct and its system are all named after it.)
        static const char* kTitle = "New Component";
        if (std::exchange(m_openComponentPrompt, false))
            ImGui::OpenPopup(kTitle);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        ImGui::TextUnformatted("The component's name (its file, struct and system are named after it):");
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool enter = ImGui::InputText("##name", m_componentName, sizeof(m_componentName), ImGuiInputTextFlags_EnterReturnsTrue);
        if (!m_componentError.empty())
            ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.35f, 1.f), "%s", m_componentError.c_str());
        bool done = false;
        const float width = 110.f * m_scale;
        if (widgets::AccentButton("Create", ImVec2(width, 0.f)) || enter)
        {
            const std::filesystem::path file = CodeBuild::CreateComponentFile(
                m_componentFolder.empty() ? m_viewer.AssetsFolder() : m_viewer.AssetsFolder() / FromUtf8(m_componentFolder), m_componentName, m_componentError);
            if (!file.empty())
            {
                const std::string path = (m_componentFolder.empty() ? "" : m_componentFolder + "/") + ToUtf8(file.filename());
                log::info("Made %s. Fill it in and save: the code builds and loads by itself.", path.c_str());
                m_touchedAssets.push_back(path);
                m_explorerReveal = path;
                SelectAsset(path);
                std::string why;
                OpenInTextEditor(file, why);
                done = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            done = true;
        if (done)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
