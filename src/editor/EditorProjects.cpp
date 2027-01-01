// RayEngine - projects in the editor: File > New Project, Open Project, Open Recent, and the start
// screen when none is open. Another project opens in a new copy of the engine, as Unity reopens on
// a project switch: everything (assets, caches, shaders, history) starts clean, and this window
// closes the usual way (asking about unsaved changes first).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "editor/Menus.h"

#include "Viewer.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "editor/FolderDialog.h"
#include "project/AssetMeta.h"
#include "project/Project.h"

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <GLFW/glfw3.h>

#include <cstdio>
#include <cstdlib>

using namespace donut;

namespace ray
{
    namespace
    {
        // Where a new project goes by default: beside the open one, else Documents (or home).
        std::filesystem::path DefaultProjectLocation(const std::filesystem::path& current)
        {
            if (!current.empty())
                return current.parent_path();
#ifdef _WIN32
            if (const wchar_t* profile = _wgetenv(L"USERPROFILE"); profile && *profile)
                return std::filesystem::path(profile) / "Documents";
#else
            if (const char* home = std::getenv("HOME"); home && *home)
                return home;
#endif
            return std::filesystem::current_path();
        }

        // A folder name Windows accepts.
        bool ValidProjectName(const std::string& name, std::string& error)
        {
            if (name.empty() || name.find_first_not_of(' ') == std::string::npos)
                error = "Give the project a name.";
            else if (name.find_first_of("<>:\"/\\|?*") != std::string::npos)
                error = "A project's name can't have any of < > : \" / \\ | ? *";
            else if (name.back() == '.' || name.back() == ' ')
                error = "A project's name can't end with a dot or a space.";
            else
                return true;
            return false;
        }

        void CopyText(char* buffer, size_t size, const std::string& text)
        {
            std::snprintf(buffer, size, "%s", text.c_str());
        }
    }

    void Editor::DrawProjectMenuItems()
    {
        if (menu::Item("New Project..."))
            BeginNewProject();
        if (menu::Item("Open Project..."))
            BeginOpenProject();
        const std::filesystem::path current = m_viewer.ProjectFolder();
        if (menu::Begin("Open Recent", !m_recentProjects.List().empty()))
        {
            for (const std::filesystem::path& folder : m_recentProjects.List())
            {
                const bool open = !current.empty() && folder.lexically_normal() == current.lexically_normal();
                if (menu::Item(ToUtf8(folder).c_str(), nullptr, open, !open))
                    SwitchProject(folder, false);
            }
            menu::End();
        }
    }

    void Editor::BeginOpenProject()
    {
        m_projectDialogError.clear();
        const std::filesystem::path start = DefaultProjectLocation(m_viewer.ProjectFolder());
        if (HasFolderDialog())
        {
            if (const std::optional<std::filesystem::path> chosen = PickFolder("Open Project: choose the project's folder", start))
                SwitchProject(*chosen, false);
            return;
        }
        // No system picker here: the path as text.
        CopyText(m_projectLocation, sizeof(m_projectLocation), ToUtf8(start));
        m_projectDialog = ProjectDialog::Open;
        m_openProjectDialog = true;
    }

    void Editor::BeginNewProject()
    {
        m_projectDialogError.clear();
        CopyText(m_projectLocation, sizeof(m_projectLocation), ToUtf8(DefaultProjectLocation(m_viewer.ProjectFolder())));
        m_projectDialog = ProjectDialog::New;
        m_openProjectDialog = true;
    }

    bool Editor::SwitchProject(const std::filesystem::path& folder, bool create)
    {
        std::error_code ec;
        if (create)
        {
            if (std::filesystem::exists(folder, ec) && !std::filesystem::is_empty(folder, ec))
            {
                m_projectDialogError = ToUtf8(folder) + " already has files in it: choose another name or place.";
                return false;
            }
        }
        else
        {
            std::string error;
            if (!Project::Open(folder, error))
            {
                m_projectDialogError = error;
                log::error("Couldn't open the project: %s", error.c_str());
                m_recentProjects.Remove(folder);   // (gone, or moved)
                return false;
            }
            const std::filesystem::path current = m_viewer.ProjectFolder();
            if (!current.empty() && std::filesystem::equivalent(folder, current, ec))
                return true;   // already open
        }
        // Closes the window the usual way: the unsaved-changes prompt asks first, and Cancel keeps
        // this project open (and forgets the switch).
        m_launchOnExit = { create ? "--new-project" : "--project", ToUtf8(folder) };
        log::info("Opening %s: the editor restarts on it.", ToUtf8(folder).c_str());
        glfwSetWindowShouldClose(GetDeviceManager()->GetWindow(), GLFW_TRUE);
        return true;
    }

    void Editor::DrawProjectDialogs()
    {
        static const char* kNewTitle = "New Project";
        static const char* kOpenTitle = "Open Project";
        const char* title = m_projectDialog == ProjectDialog::New ? kNewTitle : kOpenTitle;
        if (m_openProjectDialog)
        {
            ImGui::OpenPopup(title);
            m_openProjectDialog = false;
        }
        if (m_projectDialog == ProjectDialog::None)
            return;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        {
            m_projectDialog = ProjectDialog::None;
            return;
        }
        widgets::ModalBackdrop();
        const float width = 420.f * m_scale;
        bool confirm = false;
        if (m_projectDialog == ProjectDialog::New)
        {
            ImGui::TextUnformatted("Name");
            ImGui::SetNextItemWidth(width);
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            confirm |= ImGui::InputText("##name", m_newProjectName, sizeof(m_newProjectName), ImGuiInputTextFlags_EnterReturnsTrue);
        }
        ImGui::TextUnformatted(m_projectDialog == ProjectDialog::New ? "Location" : "Project folder");
        ImGui::SetNextItemWidth(HasFolderDialog() ? width - 90.f * m_scale : width);
        confirm |= ImGui::InputText("##location", m_projectLocation, sizeof(m_projectLocation), ImGuiInputTextFlags_EnterReturnsTrue);
        if (HasFolderDialog())
        {
            ImGui::SameLine();
            if (ImGui::Button("Browse...", ImVec2(84.f * m_scale, 0.f)))
                if (const std::optional<std::filesystem::path> chosen = PickFolder("Where the new project goes", FromUtf8(m_projectLocation)))
                    CopyText(m_projectLocation, sizeof(m_projectLocation), ToUtf8(*chosen));
        }
        std::filesystem::path target = FromUtf8(m_projectLocation);
        if (m_projectDialog == ProjectDialog::New)
        {
            target /= FromUtf8(m_newProjectName);
            ImGui::TextDisabled("Makes %s", ToUtf8(target).c_str());
            ImGui::TextDisabled("with a sample scene: a cube, a material, and Settings (the fog).");
        }
        if (!m_projectDialogError.empty())
        {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
            ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "%s", m_projectDialogError.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
        confirm |= ImGui::Button(m_projectDialog == ProjectDialog::New ? "Create" : "Open", ImVec2(110.f * m_scale, 0.f));
        ImGui::PopStyleColor();
        ImGui::SameLine();
        const bool cancel = ImGui::Button("Cancel", ImVec2(110.f * m_scale, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (confirm)
        {
            m_projectDialogError.clear();
            std::string error;
            if (m_projectDialog == ProjectDialog::New && !ValidProjectName(m_newProjectName, error))
                m_projectDialogError = error;
            else if (SwitchProject(target, m_projectDialog == ProjectDialog::New))
            {
                m_projectDialog = ProjectDialog::None;
                ImGui::CloseCurrentPopup();
            }
        }
        else if (cancel)
        {
            m_projectDialog = ProjectDialog::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void Editor::DrawStartScreen()
    {
        // No project open (the engine started without one): what to do first, over the empty view.
        if (!m_viewer.ProjectFolder().empty())
            return;
        if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
            return;   // (a menu, or a dialog it opened, is in front)
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(460.f * m_scale, 0.f));
        ImGui::SetNextWindowFocus();
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize
            | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
        if (ImGui::Begin("RayEngine##start", nullptr, flags))
        {
            ImGui::TextUnformatted("No project is open.");
            ImGui::Spacing();
            const ImVec2 button(200.f * m_scale, 0.f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
            if (ImGui::Button("New Project...", button))
                BeginNewProject();
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Open Project...", button))
                BeginOpenProject();
            if (!m_recentProjects.List().empty())
            {
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::TextDisabled("Recent");
                for (const std::filesystem::path& folder : m_recentProjects.List())
                {
                    const std::string name = ToUtf8(folder.filename());
                    if (ImGui::Selectable((name + "##" + ToUtf8(folder)).c_str()))
                        SwitchProject(folder, false);
                    ImGui::SetItemTooltip("%s", ToUtf8(folder).c_str());
                }
            }
            if (!m_projectDialogError.empty() && m_projectDialog == ProjectDialog::None)
            {
                ImGui::Spacing();
                ImGui::PushTextWrapPos(0.f);
                ImGui::TextColored(ImVec4(1.f, 0.45f, 0.4f, 1.f), "%s", m_projectDialogError.c_str());
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::End();
    }
}
