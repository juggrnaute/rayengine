// RayEngine - the project's code in the editor's Explorer (2026-10-20): the Code folder
// beside Assets and Engine, its .cpp and .h files as a tree. Double-click opens one; right-click
// makes a new component (a file with a component and its system), renames or deletes. Code isn't
// an asset (no .meta sidecars, nothing points at its files; it is all built into one library), so
// it lives beside Assets rather than inside it (docs/code.md).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "editor/EditorWidgets.h"

#include "Viewer.h"
#include "editor/EditorIcons.h"
#include "editor/EditorTheme.h"
#include "project/AssetFiles.h"
#include "play/CodeBuild.h"
#include "play/GameCode.h"

#include <donut/core/log.h>

#include <algorithm>

using namespace donut;

namespace ray
{
    namespace
    {
        bool ShownInCode(const std::filesystem::path& path, bool folder)
        {
            const std::string name = path.filename().string();
            if (name.empty() || name[0] == '.')
                return false;
            if (folder)
                return true;
            const std::string ext = path.extension().string();
            return ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".inl" || name == "CMakeLists.txt";
        }

        void ReadCodeTree(const std::filesystem::path& folder, Editor::CodeNode& node)
        {
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
            {
                const bool isFolder = entry.is_directory(ec);
                if (!ShownInCode(entry.path(), isFolder))
                    continue;
                Editor::CodeNode child{ entry.path().filename().string(), entry.path(), isFolder, {} };
                if (isFolder)
                    ReadCodeTree(entry.path(), child);
                node.children.push_back(std::move(child));
            }
            // Folders first, then files, each by name.
            std::sort(node.children.begin(), node.children.end(), [](const Editor::CodeNode& a, const Editor::CodeNode& b) {
                if (a.folder != b.folder)
                    return a.folder;
                return a.name < b.name;
            });
        }
    }

    void Editor::DrawCodeFolder()
    {
        const std::filesystem::path project = m_viewer.ProjectFolder();
        if (project.empty())
            return;
        const std::filesystem::path code = project / "Code";
        const bool hasCode = m_viewer.HasCode();
        // The folder read again once a second (files made in Visual Studio show up on their own).
        if (ImGui::GetTime() - m_codeTreeAt > 1.0)
        {
            m_codeTreeAt = ImGui::GetTime();
            m_codeTree = CodeNode{ "Code", code, true, {} };
            if (hasCode)
                ReadCodeTree(code, m_codeTree);
        }

        RowShade(m_explorerShadeRow++);
        const bool open = ImGui::TreeNodeEx("##codeRoot", ImGuiTreeNodeFlags_SpanAvailWidth | (hasCode ? 0 : ImGuiTreeNodeFlags_Leaf), "%sCode",
            IconPadding());
        DrawIconInTreeNode(hasCode && !m_codeTree.children.empty() ? Icon::FolderFull : Icon::Folder);
        // (The Code menu went, 2026-10-20: the code builds by itself; what it held is here.)
        if (ImGui::BeginItemTooltip())
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
            if (!hasCode)
                ImGui::TextUnformatted("This project has no code yet: right-click > Create Code Folder.");
            else
            {
                ImGui::TextUnformatted("The project's code: built when the project opens and whenever a file in it is saved. Right-click "
                                       "for Create > Component, Open in Visual Studio, Build. The guide is docs/code.md.");
                if (m_viewer.CodeBuilding())
                    ImGui::TextDisabled("Building...");
                else if (const GameCode* loaded = m_viewer.Code(); loaded && loaded->Loaded())
                    ImGui::TextDisabled("Loaded: %zu components, %zu systems", loaded->Components().size(), loaded->Systems().size());
                else
                    ImGui::TextDisabled("Not loaded (see the Console)");
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        if (ImGui::BeginPopupContextItem("codeRoot"))
        {
            if (!hasCode)
            {
                if (ImGui::MenuItem("Create Code Folder"))
                {
                    std::string error;
                    if (!m_viewer.CreateCodeFolder(error))
                        log::error("Couldn't make the Code folder: %s.", error.c_str());
                    m_codeTreeAt = -100.0;
                }
            }
            else
                DrawCodeFolderMenu(code);
            ImGui::EndPopup();
        }
        if (open)
        {
            for (const CodeNode& child : m_codeTree.children)
                DrawCodeNode(child);
            ImGui::TreePop();
        }
        DrawCodePrompt();
    }

    void Editor::DrawCodeFolderMenu(const std::filesystem::path& folder)
    {
        if (ImGui::BeginMenu("Create"))
        {
            if (ImGui::MenuItem("Component"))
                StartCodeAction(CodeAction::Create, folder);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Open in Visual Studio", nullptr, false, !m_viewer.CodeSolution().empty()))
        {
            std::string error;
            if (!OpenWithDefaultProgram(m_viewer.CodeSolution(), error))
                log::warning("Couldn't open the code's solution: %s.", error.c_str());
        }
        if (ImGui::MenuItem("Build", nullptr, false, !m_viewer.CodeBuilding()))
            m_viewer.BuildCode();
        if (ImGui::MenuItem("Show in Explorer"))
        {
            std::string error;
            if (!RevealInFileBrowser(folder, error))
                log::warning("Couldn't show %s: %s.", ToUtf8(folder).c_str(), error.c_str());
        }
    }

    void Editor::DrawCodeNode(const CodeNode& node)
    {
        ImGui::PushID(node.path.string().c_str());
        RowShade(m_explorerShadeRow++);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
        const std::string key = kCodeFileSelection + ToUtf8(node.path);
        if (!node.folder)
            flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | (IsAssetSelected(key) ? ImGuiTreeNodeFlags_Selected : 0);
        bool open;
        {
            widgets::SelectedStaysBlue blue((flags & ImGuiTreeNodeFlags_Selected) != 0);
            open = ImGui::TreeNodeEx("##code", flags, "%s%s", IconPadding(), node.name.c_str());
        }
        // A file: selected and shown in the Inspector (the author's housekeeping list, 2026-11-19).
        if (!node.folder && (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)))
        {
            SelectAsset(key);
            InspectAsset(key);
        }
        DrawIconInTreeNode(node.folder ? (node.children.empty() ? Icon::Folder : Icon::FolderFull) : IconFor(AssetType::Other, node.path.string()));
        if (!node.folder && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            std::string error;
            if (!OpenInTextEditor(node.path, error))
                log::warning("Couldn't open %s: %s", ToUtf8(node.path).c_str(), error.c_str());
        }
        if (!node.folder)
            ImGui::SetItemTooltip("%s. Double-click to open it.", node.name.c_str());
        if (ImGui::BeginPopupContextItem("codeItem"))
        {
            if (node.folder)
                DrawCodeFolderMenu(node.path);
            else
            {
                if (ImGui::MenuItem("Open"))
                {
                    std::string error;
                    if (!OpenInTextEditor(node.path, error))
                        log::warning("Couldn't open %s: %s", ToUtf8(node.path).c_str(), error.c_str());
                }
                if (ImGui::MenuItem("Show in Explorer"))
                {
                    std::string error;
                    if (!RevealInFileBrowser(node.path, error))
                        log::warning("Couldn't show %s: %s.", ToUtf8(node.path).c_str(), error.c_str());
                }
            }
            const bool cmake = node.name == "CMakeLists.txt";
            ImGui::Separator();
            if (ImGui::MenuItem("Rename", nullptr, false, !cmake))
                StartCodeAction(CodeAction::Rename, node.path);
            if (ImGui::MenuItem("Delete", nullptr, false, !cmake))
                StartCodeAction(CodeAction::Delete, node.path);
            ImGui::EndPopup();
        }
        if (!node.folder)
        {
            const char* kind = node.path.extension() == ".cpp" ? "code" : node.path.extension() == ".h" ? "header" : "";
            if (*kind)
            {
                ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(kind).x, ImGui::GetCursorPosX() + 20.f));
                ImGui::TextDisabled("%s", kind);
            }
        }
        if (node.folder && open)
        {
            for (const CodeNode& child : node.children)
                DrawCodeNode(child);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    void Editor::StartCodeAction(CodeAction action, const std::filesystem::path& path)
    {
        m_codeAction = action;
        m_codeActionPath = path;
        m_codeError.clear();
        const std::string start = action == CodeAction::Rename ? path.filename().string() : std::string();
        std::snprintf(m_codeName, sizeof(m_codeName), "%s", start.c_str());
        m_openCodePrompt = true;
    }

    void Editor::DrawCodePrompt()
    {
        if (m_codeAction == CodeAction::None)
            return;
        const char* title = m_codeAction == CodeAction::Create ? "New Component###codePrompt"
            : m_codeAction == CodeAction::Rename                ? "Rename###codePrompt"
                                                                : "Delete###codePrompt";
        if (std::exchange(m_openCodePrompt, false))
            ImGui::OpenPopup(title);
        bool keepOpen = true;
        if (!ImGui::BeginPopupModal(title, &keepOpen, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (!keepOpen || !ImGui::IsPopupOpen(title))
                m_codeAction = CodeAction::None;
            return;
        }
        bool done = false;
        if (m_codeAction == CodeAction::Delete)
        {
            ImGui::Text("Delete %s? This can't be undone.", ToUtf8(m_codeActionPath.filename()).c_str());
            if (ImGui::Button("Delete"))
            {
                std::error_code ec;
                std::filesystem::remove_all(m_codeActionPath, ec);
                if (ec)
                    log::error("Couldn't delete %s: %s.", ToUtf8(m_codeActionPath).c_str(), ec.message().c_str());
                else
                    log::info("Deleted %s. The code builds again by itself.",
                        ToUtf8(m_codeActionPath.filename()).c_str());
                done = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                done = true;
        }
        else
        {
            if (m_codeAction == CodeAction::Create)
                ImGui::TextUnformatted("The component's name (its file, struct and system are named after it):");
            else
                ImGui::TextUnformatted("New name:");
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            const bool enter = ImGui::InputText("##codeName", m_codeName, sizeof(m_codeName), ImGuiInputTextFlags_EnterReturnsTrue);
            if (!m_codeError.empty())
                ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.35f, 1.f), "%s", m_codeError.c_str());
            if (enter || ImGui::Button(m_codeAction == CodeAction::Create ? "Create" : "Rename"))
            {
                std::string error;
                if (m_codeAction == CodeAction::Create)
                {
                    const std::filesystem::path file = CodeBuild::CreateComponentFile(m_codeActionPath, m_codeName, error);
                    if (!file.empty())
                    {
                        log::info("Made %s. Fill it in and save: the code builds and loads by itself.",
                            ToUtf8(file.filename()).c_str());
                        std::string why;
                        OpenInTextEditor(file, why);
                        done = true;
                    }
                }
                else
                {
                    const std::string name = m_codeName;
                    std::error_code ec;
                    const std::filesystem::path to = m_codeActionPath.parent_path() / name;
                    if (name.empty() || name.find_first_of("/\\:*?\"<>|") != std::string::npos)
                        error = "not a file name";
                    else if (std::filesystem::exists(to, ec))
                        error = name + " exists already";
                    else
                    {
                        std::filesystem::rename(m_codeActionPath, to, ec);
                        if (ec)
                            error = ec.message();
                        else
                        {
                            log::info("Renamed %s to %s. (Renaming the file doesn't rename what's in it.)",
                                ToUtf8(m_codeActionPath.filename()).c_str(), name.c_str());
                            done = true;
                        }
                    }
                }
                m_codeError = error;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                done = true;
        }
        if (done)
        {
            m_codeAction = CodeAction::None;
            m_codeTreeAt = -100.0;   // (read the folder again now)
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
