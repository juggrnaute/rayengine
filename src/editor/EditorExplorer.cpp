// RayEngine - the editor's Explorer: everything in the project's Assets folder, as a tree. Double-
// click a scene to open it; right-click a mesh to make a prefab from it; delete assets (Delete key
// or right-click, after a confirmation) and show them in Windows Explorer; drag a prefab into the
// Hierarchy or Scene (placing comes in step 6c). A mesh can't go into a scene directly: everything
// in a scene is a prefab instance (docs/editor.md).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"
#include "editor/DeleteKey.h"
#include "editor/EditorIcons.h"

#include "Viewer.h"
#include "agents/EditTools.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"

#include <donut/core/log.h>
#include <imgui_internal.h>   // Esc while renaming, whoever owns the key
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>

using namespace donut;
using namespace donut::math;

namespace ray
{
    static bool LessIgnoringCase(const std::string& a, const std::string& b)
    {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
            [](char x, char y) { return std::tolower(uint8_t(x)) < std::tolower(uint8_t(y)); });
    }

    static void SortTree(std::vector<Editor::AssetNode>& nodes);

    void Editor::DrawExplorer()
    {
        if (m_focusExplorer > 0)
        {
            ImGui::SetNextWindowFocus();   // its tab in front after a layout reset or on a first start
            --m_focusExplorer;
        }
        const bool visible = ImGui::Begin("Explorer", nullptr, kPanelFlags);
        if (m_explorerToFront)
        {
            // Select its tab in its dock (what clicking the tab does, minus the focus).
            ImGuiWindow* window = ImGui::GetCurrentWindow();
            if (window->DockNode && window->DockNode->TabBar)
                window->DockNode->TabBar->NextSelectedTabId = window->TabId;
            m_explorerToFront = false;
        }
        KeepReachable();
        const AssetDatabase* assets = m_viewer.Assets();
        if (!visible || !assets)
        {
            if (visible)
                ImGui::TextDisabled("No project open (start with --project <folder>).");
            ImGui::End();
            return;
        }

        // Rebuilt only when files in Assets/ change, or the editor changed folders itself.
        if (m_assetTreeVersion != m_viewer.AssetsVersion() || m_explorerTreeDirty)
        {
            m_explorerTreeDirty = false;
            m_assetTree = AssetNode{ "Assets", "", true, {} };
            // Folders first, so empty ones show too (the asset database lists files only).
            for (const std::string& folderPath : ListAssetFolders(m_viewer.AssetsFolder()))
            {
                AssetNode* node = &m_assetTree;
                size_t start = 0;
                while (true)
                {
                    const size_t slash = folderPath.find('/', start);
                    const std::string part = folderPath.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
                    const std::string partPath = slash == std::string::npos ? folderPath : folderPath.substr(0, slash);
                    auto it = std::find_if(node->children.begin(), node->children.end(),
                        [&](const AssetNode& child) { return child.name == part && child.folder; });
                    if (it == node->children.end())
                    {
                        node->children.push_back({ part, partPath, true, {} });
                        it = node->children.end() - 1;
                    }
                    node = &*it;
                    if (slash == std::string::npos)
                        break;
                    start = slash + 1;
                }
            }
            for (const auto& [path, guid] : assets->Paths())
            {
                if (IsEngineAssetPath(path))
                    continue;   // (the engine's own: under Engine, below)
                AssetNode* node = &m_assetTree;
                size_t start = 0;
                while (true)
                {
                    const size_t slash = path.find('/', start);
                    const std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
                    const bool folder = slash != std::string::npos;
                    auto it = std::find_if(node->children.begin(), node->children.end(),
                        [&](const AssetNode& child) { return child.name == part && child.folder == folder; });
                    if (it == node->children.end())
                    {
                        node->children.push_back({ part, folder ? path.substr(0, slash) : path, folder, {} });
                        it = node->children.end() - 1;
                    }
                    node = &*it;
                    if (!folder)
                        break;
                    start = slash + 1;
                }
            }
            SortTree(m_assetTree.children);
            m_assetTreeVersion = m_viewer.AssetsVersion();
        }

        if (!m_explorerReveal.empty())
        {
            m_explorerFilter[0] = 0;   // the tree, not search results, so its folders can open
            m_explorerKind = Icon::None;
        }
        // The type menu (2026-11-18: "search for assets by type"), then the search box; "t:prefab"
        // typed in it does the same.
        ImGui::SetNextItemWidth(130.f * m_scale);
        if (ImGui::BeginCombo("##kind", SearchKindName(m_explorerKind)))
        {
            if (ImGui::Selectable("All Types", m_explorerKind == Icon::None))
                m_explorerKind = Icon::None;
            for (const Icon kind : SearchKinds())
            {
                const float size = ImGui::GetFontSize();
                const ImVec2 at = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable((std::string(IconPadding()) + SearchKindName(kind)).c_str(), m_explorerKind == kind))
                    m_explorerKind = kind;
                DrawIcon(ImGui::GetWindowDrawList(), ImVec2(at.x, at.y + (ImGui::GetItemRectSize().y - size) * 0.5f), size, kind,
                    IconColour(kind));
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Show only one kind of asset (with the search box: both). Typing t:prefab, t:sound and the like "
                              "in the search box does the same.");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search assets (t:prefab for a type)", m_explorerFilter, sizeof(m_explorerFilter));

        // Unity's keys on the selected assets: Delete (after asking), F2 rename (the active one),
        // Ctrl+D duplicate, Ctrl+C and Ctrl+V copy and paste, Up and Down to step through the rows
        // (Shift: a range).
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput
            && m_renamingPath.empty())
        {
            const ImGuiIO& io = ImGui::GetIO();
            if (!m_explorerSelection.empty())
            {
                if (DeletePressed())
                    RequestDeleteAssets(m_explorerSelection);
                if (ImGui::IsKeyPressed(ImGuiKey_F2, false) && !m_explorerSelected.empty())
                    StartRename(m_explorerSelected);
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
                    DuplicateAssets(m_explorerSelection);
                if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
                    m_assetClipboard = m_explorerSelection;
            }
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
                PasteAssets();
            if (!io.KeyCtrl && !io.KeyAlt)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
                    StepExplorerSelection(+1, io.KeyShift);
                if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
                    StepExplorerSelection(-1, io.KeyShift);
            }
        }

        // The import notices above the list (the list fills the rest of the panel: below it they were never seen).
        DrawLeftImportsNotice();
        DrawImportNotice();
        ImGui::BeginChild("tree");
        m_explorerRowsBuilding.clear();
        m_explorerShadeRow = 0;
        m_explorerHoverFolder.clear();   // the row under the mouse sets it; elsewhere it's Assets itself
        if (m_explorerFilter[0] || m_explorerKind != Icon::None)
        {
            // Searching: a flat list of matching files, with their folders.
            for (const auto& [path, guid] : assets->Paths())
            {
                const AssetRecord* record = assets->Find(guid);
                if (record && AssetMatchesSearch(path, record->type, m_explorerFilter, m_explorerKind))
                    DrawAssetNode(AssetNode{ path, path, false, {} }, 0);
            }
        }
        else
        {
            if (!m_explorerReveal.empty())
                ImGui::SetNextItemOpen(true);
            RowShade(m_explorerShadeRow++);
            const bool rootOpen = ImGui::TreeNodeEx("Assets", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%sAssets", IconPadding());
            DrawIconInTreeNode(Icon::FolderFull);
            FolderDropTarget("");
            if (ImGui::BeginPopupContextItem("assetsRoot"))
            {
                if (ImGui::BeginMenu("Create"))
                {
                    if (ImGui::MenuItem("Folder"))
                        CreateFolderIn("");
                    if (ImGui::MenuItem("Scene"))
                        CreateSceneIn("");
                    if (ImGui::MenuItem("Prefab"))
                        CreatePrefabIn("");
                    if (ImGui::MenuItem("Material"))
                        CreateMaterialIn("");
                    if (ImGui::MenuItem("Theme"))
                        CreateThemeIn("");
                    if (ImGui::MenuItem("Shader"))
                        CreateShaderIn("");
                    ImGui::EndMenu();
                }
                ImGui::EndPopup();
            }
            if (rootOpen)
            {
                for (const AssetNode& child : m_assetTree.children)
                    DrawAssetNode(child, 1);
                ImGui::TreePop();
            }
            DrawCodeFolder();   // (beside Assets: code isn't an asset; 2026-10-20)
            DrawEngineShaders();
        }
        // Right-click on empty space: Create > Folder in Assets itself.
        if (ImGui::BeginPopupContextWindow("explorerSpace", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
        {
            if (ImGui::BeginMenu("Create"))
            {
                if (ImGui::MenuItem("Folder"))
                    CreateFolderIn("");
                if (ImGui::MenuItem("Scene"))
                    CreateSceneIn("");
                if (ImGui::MenuItem("Prefab"))
                    CreatePrefabIn("");
                if (ImGui::MenuItem("Material"))
                    CreateMaterialIn("");
                if (ImGui::MenuItem("Theme"))
                    CreateThemeIn("");
                if (ImGui::MenuItem("Shader"))
                    CreateShaderIn("");
                ImGui::EndMenu();
            }
            ImGui::EndPopup();
        }
        // A left click on empty space (not on a row or the scrollbar) selects nothing, as in Unity
        // (2026-10-12); an asset shown in the Inspector goes with it.
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered()
            && !ImGui::GetDragDropPayload() && ImGui::GetCurrentWindow()->InnerClipRect.Contains(ImGui::GetMousePos()))
        {
            m_explorerSelection.clear();
            m_explorerSelected.clear();
            m_inspectedAssetPath.clear();
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            m_explorerPressed.clear();
        ImGui::EndChild();
        m_explorerReveal.clear();
        m_explorerScrollTo.clear();
        m_explorerRows.swap(m_explorerRowsBuilding);

        // Hierarchy rows dropped here: prefabs made from them, in the folder under the mouse (as
        // files from Windows: a folder row, a file's folder, else Assets itself).
        if (ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->InnerRect, ImGui::GetID("explorerInstanceDrop")))
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kInstancePayload))
            {
                const std::string dragged(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                CreatePrefabsFromInstances(m_scene && m_scene->IsSelected(dragged) ? m_scene->Selection() : std::vector<std::string>{ dragged },
                    m_explorerHoverFolder);
            }
            ImGui::EndDragDropTarget();
        }

        // Files dragged in from Windows Explorer and dropped here: copied into the folder under the
        // mouse (the folder of the file under it; Assets itself elsewhere in the panel).
        if (!m_droppedFiles.empty() && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            // A sidecar dropped along with its asset comes with it anyway.
            std::vector<std::filesystem::path> dropped;
            const std::vector<std::filesystem::path> all = std::exchange(m_droppedFiles, {});
            for (const std::filesystem::path& file : all)
                if (!(file.extension() == ".meta" && std::find(all.begin(), all.end(), file.parent_path() / file.stem()) != all.end()))
                    dropped.push_back(file);
            // The Import popup first (the Import Assistant), unless its "Always just copy" is ticked.
            if (m_prefs.importJustCopy)
                CopyDroppedFiles(dropped, m_explorerHoverFolder);
            else
            {
                m_importDropped = dropped;
                m_importDropFolder = m_explorerHoverFolder;
                m_importPromptOpen = true;
            }
        }
        ImGui::End();
    }

    static void SortTree(std::vector<Editor::AssetNode>& nodes)
    {
        // Folders first, then files, each alphabetically, as Explorer and Unity do.
        std::sort(nodes.begin(), nodes.end(), [](const Editor::AssetNode& a, const Editor::AssetNode& b) {
            if (a.folder != b.folder)
                return a.folder;
            return LessIgnoringCase(a.name, b.name);
        });
        for (Editor::AssetNode& node : nodes)
            SortTree(node.children);
    }

    void Editor::DrawAssetNode(const AssetNode& node, int depth)
    {
        if (node.folder)
        {
            // Revealing an asset inside: open the way down to it.
            if (!m_explorerReveal.empty() && m_explorerReveal.compare(0, node.path.size() + 1, node.path + "/") == 0)
                ImGui::SetNextItemOpen(true);
            ImGuiTreeNodeFlags folderFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
            const bool selected = IsAssetSelected(node.path);
            if (selected)
            {
                folderFlags |= ImGuiTreeNodeFlags_Selected;
                // A selected row stays blue under the mouse, as in the Hierarchy.
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_Header));
                ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::GetStyleColorVec4(ImGuiCol_Header));
            }
            const bool renaming = node.path == m_renamingPath;
            RowShade(m_explorerShadeRow++);
            const bool open = ImGui::TreeNodeEx(node.path.c_str(), folderFlags, "%s%s", IconPadding(), renaming ? "" : node.name.c_str());
            DrawIconInTreeNode(node.children.empty() ? Icon::Folder : Icon::FolderFull);
            if (selected)
                ImGui::PopStyleColor(2);
            if (renaming)
                DrawRenameField(node);
            FolderDropTarget(node.path);
            if (ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload(kAssetPayload, node.path.data(), node.path.size());
                ImGui::TextUnformatted(node.name.c_str());
                ImGui::EndDragDropSource();
            }
            m_explorerRowsBuilding.push_back(node.path);
            if (node.path == m_explorerScrollTo && !ImGui::IsItemVisible())
                ImGui::SetScrollHereY(0.5f);
            if (RowClickReleased(node.path, !ImGui::IsItemToggledOpen()))
            {
                ClickAsset(node.path, ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift);
                InspectAsset(m_explorerSelected);
            }
            // Right-click keeps a selection it lands in (the menu acts on all of it), as in Unity.
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !IsAssetSelected(node.path))
                SelectAsset(node.path);
            if (ImGui::BeginPopupContextItem(node.path.c_str()))
            {
                AssetContextMenu(node.path, true);
                ImGui::EndPopup();
            }
            // (After the row's own clicks and menu, which read the row as the last item.)
            DrawMissingSourceDot(node.path, true, ImGui::GetContentRegionMax().x);
            if (open)
            {
                for (const AssetNode& child : node.children)
                    DrawAssetNode(child, depth + 1);
                ImGui::TreePop();
            }
            return;
        }

        const AssetType type = AssetTypeFromPath(node.path);
        const bool isOpenScene = type == AssetType::Scene && node.path == m_viewer.OpenScenePath();
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
        const bool selected = IsAssetSelected(node.path);
        if (selected)
        {
            flags |= ImGuiTreeNodeFlags_Selected;
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_Header));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::GetStyleColorVec4(ImGuiCol_Header));
        }
        // Prefabs' names in the Hierarchy's blue (2026-11-03), white while selected (blue on the
        // blue highlight can't be read, as there); files the engine doesn't use, dimmed.
        const bool coloured = type == AssetType::Other || (type == AssetType::Prefab && !selected);
        if (type == AssetType::Other)
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        else if (coloured)
            ImGui::PushStyleColor(ImGuiCol_Text, kPrefabTextColour);
        const bool renaming = node.path == m_renamingPath;
        RowShade(m_explorerShadeRow++);
        // An object of a split mesh file ("Props.fbx>Barrel", sorted right after its file): under it, by its own name.
        const size_t objectAt = node.path.rfind(kObjectSeparator);
        const bool object = objectAt != std::string::npos;
        if (object)
            ImGui::Indent();
        if (renaming)
            ImGui::TreeNodeEx(node.path.c_str(), flags, "%s", IconPadding());
        else
            ImGui::TreeNodeEx(node.path.c_str(), flags, "%s%s%s", IconPadding(),
                object ? node.path.substr(objectAt + 1).c_str() : node.name.c_str(), isOpenScene ? "   (open)" : "");
        if (object)
            ImGui::Unindent();
        // Its kind's icon (2026-11-18), a mesh's with animations a figure.
        if (const AssetRecord* record = type == AssetType::Mesh ? m_viewer.Assets()->FindByPath(node.path) : nullptr)
            DrawIconInTreeNode(IconFor(type, node.path, MeshIsAnimated(*record)));
        else
            DrawIconInTreeNode(IconFor(type, node.path));
        if (coloured)
            ImGui::PopStyleColor();
        if (selected)
            ImGui::PopStyleColor(2);
        if (renaming)
        {
            DrawRenameField(node);
            return;   // the field is the row while renaming
        }
        m_explorerRowsBuilding.push_back(node.path);
        if (node.path == m_explorerReveal || (node.path == m_explorerScrollTo && !ImGui::IsItemVisible()))
            ImGui::SetScrollHereY(0.5f);
        // Unity's ping: a highlight that fades over a second and a half.
        const float ping = node.path == m_pingPath ? 1.f - float(ImGui::GetTime() - m_pingTime) / 1.5f : 0.f;
        if (ping > 0.f)
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                ImGui::GetColorU32(ImVec4(1.f, 0.85f, 0.3f, ping)), 3.f * m_scale, 0, 2.f * m_scale);

        if (RowClickReleased(node.path, true))
        {
            ClickAsset(node.path, ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift);
            InspectAsset(m_explorerSelected);   // the Inspector shows it, as in Unity
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !IsAssetSelected(node.path))
            SelectAsset(node.path);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            const size_t slash = node.path.find_last_of('/');
            m_explorerHoverFolder = slash == std::string::npos ? std::string() : node.path.substr(0, slash);
        }
        // Double-click: a scene opens here; anything else in the program Windows uses for it (an
        // image in the image viewer, a material in the text editor), as Unity opens assets it
        // doesn't edit itself; a prefab opens in prefab edit mode.
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            m_explorerPressed.clear();   // the double-click's own release selects nothing more (prefab mode may be open now)
            if (type == AssetType::Scene)
            {
                if (!isOpenScene)
                    RequestOpenScene(node.path);
            }
            else if (type == AssetType::Prefab)
            {
                // Prefab edit mode, as Unity opens a prefab on double-click.
                if (const AssetRecord* record = m_viewer.Assets()->FindByPath(node.path))
                    OpenPrefab(record->guid);
            }
            else if (type == AssetType::Shader)
            {
                // A shader opens in a text editor (Notepad when Windows has nothing set for .hlsl);
                // saving it compiles it.
                std::string error;
                if (!OpenInTextEditor(m_viewer.AssetsFolder() / FromUtf8(node.path), error))
                    log::warning("Couldn't open %s: %s", node.path.c_str(), error.c_str());
            }
            else
            {
                std::string error;
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(node.path) : nullptr;
                if (!OpenWithDefaultProgram(record ? AssetFile(m_viewer.AssetsFolder(), *record) : m_viewer.AssetsFolder() / FromUtf8(node.path), error))
                    log::warning("Couldn't open %s: %s", node.path.c_str(), error.c_str());
            }
        }
        if (ImGui::BeginDragDropSource())
        {
            ImGui::SetDragDropPayload(kAssetPayload, node.path.data(), node.path.size());
            ImGui::TextUnformatted(node.name.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem(node.path.c_str()))
        {
            AssetContextMenu(node.path, false);
            ImGui::EndPopup();
        }

        // The kind of asset, dim, at the right; before it, the dot if it has no source.
        if (type != AssetType::Other)
        {
            const char* kind = AssetTypeName(type);
            const float kindAt = std::max(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(kind).x, ImGui::GetCursorPosX() + 20.f);
            if (!object)
                DrawMissingSourceDot(node.path, false, kindAt - ImGui::GetStyle().ItemSpacing.x);
            ImGui::SameLine(kindAt);
            ImGui::TextDisabled("%s", kind);
        }
    }

    void Editor::CountMissingSources()
    {
        if (ImGui::GetTime() - m_missingSourcesAt < 1.0)
            return;
        m_missingSourcesAt = ImGui::GetTime();
        m_missingSources.clear();
        const AssetDatabase* assets = m_viewer.Assets();
        if (!assets)
            return;
        for (const auto& [path, guid] : assets->Paths())
        {
            const AssetRecord* record = assets->Find(guid);
            if (!record || record->hasSource || !record->object.empty() || IsEngineAssetPath(path) || !WantsSource(record->type))
                continue;
            m_missingSources[path] = 1;
            for (size_t slash = path.rfind('/'); slash != std::string::npos && slash > 0; slash = path.rfind('/', slash - 1))
                ++m_missingSources[path.substr(0, slash)];
            ++m_missingSources[std::string()];   // (Assets itself)
        }
    }

    float Editor::DrawMissingSourceDot(const std::string& path, bool folder, float right)
    {
        if (!m_prefs.showMissingSources)
            return right;
        CountMissingSources();
        const auto it = m_missingSources.find(path);
        if (it == m_missingSources.end())
            return right;
        // A drawn dot (the font may have no round glyph), and a folder's count after it.
        const ImVec4 amber(0.88f, 0.66f, 0.23f, 1.f);
        const std::string count = folder ? std::to_string(it->second) : std::string();
        const float dot = ImGui::GetTextLineHeight() * 0.5f;
        const float width = dot + (folder ? ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(count.c_str()).x : 0.f);
        const float x = right - width;
        ImGui::SameLine(std::max(x, ImGui::GetCursorPosX() + 8.f));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(dot, ImGui::GetTextLineHeight()));
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + dot * 0.5f, at.y + ImGui::GetTextLineHeight() * 0.5f), dot * 0.4f,
            ImGui::GetColorU32(amber));
        bool hovered = ImGui::IsItemHovered();
        if (folder)
        {
            ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextColored(amber, "%s", count.c_str());
            hovered = hovered || ImGui::IsItemHovered();
        }
        if (hovered)
        {
            if (folder)
                ImGui::SetTooltip("%d %s under it with no source recorded (where it came from, its license). Select the folder: "
                                  "Record Source... in the Inspector records one for all of them.", it->second,
                                  it->second == 1 ? "file" : "files");
            else
                ImGui::SetTooltip("No source recorded (where it came from, its license): Record Source... in the Inspector.");
        }
        return x;
    }

    void Editor::PasteAssets()
    {
        if (m_assetClipboard.empty())
            return;
        // Into the selected folder, or the selected file's folder; with nothing selected, Assets.
        std::string folder;
        if (!m_explorerSelected.empty() && !IsEngineAssetPath(m_explorerSelected))
        {
            if (std::filesystem::is_directory(m_viewer.AssetsFolder() / FromUtf8(m_explorerSelected)))
                folder = m_explorerSelected;
            else if (const size_t slash = m_explorerSelected.find_last_of('/'); slash != std::string::npos)
                folder = m_explorerSelected.substr(0, slash);
        }
        std::vector<std::string> pasted;
        for (const std::string& path : m_assetClipboard)
        {
            if (IsEngineAssetPath(path))
                continue;   // (the engine's own: used where it is)
            std::string newPath, error;
            if (CopyAsset(m_viewer.AssetsFolder(), path, folder, newPath, error))
            {
                log::info("Pasted %s as %s", path.c_str(), newPath.c_str());
                if (AssetTypeFromPath(newPath) == AssetType::Prefab)
                    m_viewer.NamePrefabAfterFile(newPath);
                m_touchedAssets.push_back(newPath);
                pasted.push_back(newPath);
            }
            else
                log::error("Couldn't paste %s: %s", path.c_str(), error.c_str());
        }
        if (!pasted.empty())
        {
            m_explorerSelection = pasted;
            m_explorerSelected = pasted.back();
            m_explorerAnchor = pasted.back();
            m_explorerReveal = pasted.back();
        }
    }

    void Editor::CreateSceneIn(const std::string& parent)
    {
        // As Unity: made, selected, its name ready to type; not opened (double-click opens it).
        const std::string scene = m_viewer.CreateEmptyScene(parent);
        if (scene.empty())
            return;
        m_touchedAssets.push_back(scene);
        m_explorerReveal = scene;
        StartRename(scene);
    }

    void Editor::CreatePrefabIn(const std::string& parent)
    {
        // Unity's Create > Prefab: an empty one (a root with no components), selected, its name
        // ready to type; double-click opens it in prefab edit mode to build it.
        PrefabFileData data;
        PrefabEntityData root;
        root.id = NewEntityId();
        data.entities.push_back(root);
        Guid guid;
        const std::string prefab = m_viewer.CreatePrefabFile(parent, "New Prefab", data, guid);
        if (prefab.empty())
            return;
        // The open scene knows it at once, so it can be dragged in: it's already in the asset list, so nothing after this
        // reports it as new (2026-12-21).
        if (m_scene)
            m_scene->Document().SetPrefab(guid, prefab, data);
        m_touchedAssets.push_back(prefab);
        m_explorerReveal = prefab;
        StartRename(prefab);
    }

    void Editor::CreateMaterialIn(const std::string& parent)
    {
        // Unity's Create > Material: the standard material's defaults, selected and shown in the
        // Inspector, its name ready to type.
        const std::string material = m_viewer.CreateMaterial(parent);
        if (material.empty())
            return;
        m_touchedAssets.push_back(material);
        m_explorerReveal = material;
        StartRename(material);
        InspectAsset(material);
    }

    void Editor::CreateThemeIn(const std::string& parent)
    {
        // The game UI's named values (U4b), starting from the starter look, shown in the Inspector.
        const std::string theme = m_viewer.CreateTheme(parent);
        if (theme.empty())
            return;
        m_touchedAssets.push_back(theme);
        m_explorerReveal = theme;
        StartRename(theme);
        InspectAsset(theme);
    }

    void Editor::CreateShaderIn(const std::string& parent)
    {
        // Unity's Create > Shader: a copy of the library's Standard to start from, opened in the
        // Inspector; double-click edits it, saving compiles it.
        const SurfaceShader* standard = m_viewer.EngineShaders().Find(kStandardShader);
        if (!standard)
            return;
        const std::string shader = m_viewer.CreateShader(parent, *standard, "New Shader");
        if (shader.empty())
            return;
        m_touchedAssets.push_back(shader);
        m_explorerReveal = shader;
        StartRename(shader);
        InspectAsset(shader);
    }

    void Editor::DrawEngineShaders()
    {
        // The engine's own assets, read-only, as Unity lists its packages: Engine > Shaders, the
        // library (decision 0004: open one to read it, Copy to Assets to make your own). (Engine >
        // Materials came and went, 2026-10-15: "a bit confusing"; the project's starter
        // materials do that job.)
        RowShade(m_explorerShadeRow++);
        const bool engineOpen = ImGui::TreeNodeEx("Engine", ImGuiTreeNodeFlags_SpanAvailWidth, "%sEngine", IconPadding());
        DrawIconInTreeNode(Icon::FolderFull);
        ImGui::SetItemTooltip("The engine's own meshes and shaders: read-only, the same in every project.");
        if (!engineOpen)
            return;
        // Engine > Meshes: the cube and sphere (2026-11-13), dragged onto a Static Mesh like any mesh,
        // never changed (AssetContextMenu says so); Create > Cube and Sphere use them.
        if (const AssetDatabase* assets = m_viewer.Assets())
        {
            RowShade(m_explorerShadeRow++);
            const bool meshes = ImGui::TreeNodeEx("Meshes", ImGuiTreeNodeFlags_SpanAvailWidth, "%sMeshes", IconPadding());
            DrawIconInTreeNode(Icon::FolderFull);
            ImGui::SetItemTooltip("The engine's own meshes, the same in every project: drag one onto a Static Mesh's Mesh.");
            if (meshes)
            {
                for (const EngineAsset& asset : EngineAssets())
                    if (const AssetRecord* record = assets->Find(asset.guid))
                        DrawAssetNode(AssetNode{ record->path.substr(std::string(kEngineAssetPrefix).size()), record->path, false, {} }, 2);
                ImGui::TreePop();
            }
        }
        RowShade(m_explorerShadeRow++);
        const bool open = ImGui::TreeNodeEx("Shaders", ImGuiTreeNodeFlags_SpanAvailWidth, "%sShaders", IconPadding());
        DrawIconInTreeNode(Icon::FolderFull);
        ImGui::SetItemTooltip("The engine's own shaders: read-only. Right-click one > Copy to Assets to make your own version.");
        if (!open)
        {
            ImGui::TreePop();   // (Engine)
            return;
        }
        for (const SurfaceShader& shader : m_viewer.EngineShaders().Shaders())
        {
            ImGui::PushID(shader.include.c_str());
            RowShade(m_explorerShadeRow++);
            // Selected and shown in the Inspector, read-only (the author's housekeeping list, 2026-11-19: they
            // couldn't be selected).
            const std::string key = kEngineShaderSelection + shader.include;
            {
                widgets::SelectedStaysBlue blue(IsAssetSelected(key));
                ImGui::TreeNodeEx("##shader", ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth
                        | (IsAssetSelected(key) ? ImGuiTreeNodeFlags_Selected : 0),
                    "%s%s", IconPadding(), shader.header.name.c_str());
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
            {
                SelectAsset(key);
                InspectAsset(key);
            }
            DrawIconInTreeNode(Icon::Shader);
            const std::filesystem::path file = m_viewer.ShaderFile(shader);
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                std::string error;
                if (!OpenInTextEditor(file, error))
                    log::warning("Couldn't open %s: %s", ToUtf8(file).c_str(), error.c_str());
            }
            ImGui::SetItemTooltip("%s (read-only). Double-click to read it.", ToUtf8(file.filename()).c_str());
            if (ImGui::BeginPopupContextItem("engineShader"))
            {
                if (ImGui::MenuItem("Copy to Assets"))
                {
                    const std::string copy = m_viewer.CreateShader("Shaders", shader, shader.header.name + " Copy");
                    if (!copy.empty())
                    {
                        m_touchedAssets.push_back(copy);
                        m_explorerReveal = copy;
                        SelectAsset(copy);
                        InspectAsset(copy);
                    }
                }
                if (ImGui::MenuItem("Open (read-only)"))
                {
                    std::string error;
                    if (!OpenInTextEditor(file, error))
                        log::warning("Couldn't open %s: %s", ToUtf8(file).c_str(), error.c_str());
                }
                if (ImGui::MenuItem("Show in Explorer"))
                {
                    std::string error;
                    if (!RevealInFileBrowser(file, error))
                        log::error("Couldn't show %s: %s", ToUtf8(file).c_str(), error.c_str());
                }
                ImGui::EndPopup();
            }
            const char* kind = "engine shader";
            ImGui::SameLine(std::max(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(kind).x, ImGui::GetCursorPosX() + 20.f));
            ImGui::TextDisabled("%s", kind);
            ImGui::PopID();
        }
        ImGui::TreePop();   // (Shaders)
        ImGui::TreePop();   // (Engine)
    }

    void Editor::CreateFolderIn(const std::string& parent)
    {
        std::string newPath, error;
        if (!CreateAssetFolder(m_viewer.AssetsFolder(), parent, newPath, error))
        {
            log::error("Couldn't make a folder: %s", error.c_str());
            return;
        }
        log::info("Made folder %s", newPath.c_str());
        // Shown at once, its parents opened, and its name ready to type, as in Unity.
        m_explorerTreeDirty = true;
        m_explorerReveal = newPath;
        StartRename(newPath);
    }

    void Editor::AssetContextMenu(const std::string& path, bool folder)
    {
        // An object of a split mesh file: made from the file, so not renamed, moved or deleted on its own.
        if (path.find(kObjectSeparator) != std::string::npos)
        {
            ImGui::TextDisabled("An object of its file (Split objects): change the file to change it");
            if (ImGui::MenuItem("Create Prefab"))
            {
                const std::string prefab = m_viewer.CreatePrefabForMesh(path);
                if (!prefab.empty())
                    m_touchedAssets.push_back(prefab);
            }
            if (ImGui::MenuItem("Copy Path"))
                ImGui::SetClipboardText(path.c_str());
            return;
        }
        // The engine's own (its cube and sphere): used from here, never changed.
        if (IsEngineAssetPath(path))
        {
            ImGui::TextDisabled("The engine's own: use it (drag it onto a Static Mesh's Mesh), it can't be changed");
            if (ImGui::MenuItem("Copy Path"))
                ImGui::SetClipboardText(path.c_str());
            return;
        }
        // Create > Folder: inside a folder, or next to a file.
        if (ImGui::BeginMenu("Create"))
        {
            const size_t slash = path.find_last_of('/');
            const std::string parent = folder ? path : slash == std::string::npos ? std::string() : path.substr(0, slash);
            if (ImGui::MenuItem("Folder"))
                CreateFolderIn(parent);
            if (ImGui::MenuItem("Scene"))
                CreateSceneIn(parent);
            if (ImGui::MenuItem("Prefab"))
                CreatePrefabIn(parent);
            if (ImGui::MenuItem("Material"))
                CreateMaterialIn(parent);
            if (ImGui::MenuItem("Theme"))
                CreateThemeIn(parent);
            if (ImGui::MenuItem("Shader"))
                CreateShaderIn(parent);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        const AssetType type = folder ? AssetType::Other : AssetTypeFromPath(path);
        if (folder && ImGui::MenuItem("Import Assets..."))
            OpenImportAssistant(path);
        ImGui::SetItemTooltip("Opens the Import Assistant on this folder's files, where they are: their source and license, "
                              "materials, prefabs and colliders, for you to check before anything is made.");
        if ((folder || type == AssetType::Texture) && ImGui::MenuItem("Resize Files..."))
        {
            // The textures picked, or every one under the folders picked (2026-11-19: "right click -
            // resize works too").
            m_resizeTextures.clear();
            if (const AssetDatabase* assets = m_viewer.Assets())
                for (const std::string& target : AssetsToActOn(path))
                    for (const auto& [file, guid] : assets->Paths())
                        if (AssetTypeFromPath(file) == AssetType::Texture && (file == target || file.rfind(target + "/", 0) == 0))
                            m_resizeTextures.push_back(file);
            m_resizeConvert = false;
            m_resizeOpen = !m_resizeTextures.empty();
            if (m_resizeTextures.empty())
                log::info("No textures in %s to resize.", path.c_str());
        }
        ImGui::SetItemTooltip("Makes the texture files themselves smaller (permanent: the full-size ones go to the " RAY_BIN "). To "
                              "keep the files, set a texture's Max Size in its Inspector instead.");
        if ((folder || ConvertsToPng(path)) && ImGui::MenuItem("Convert to PNG..."))
        {
            m_resizeTextures.clear();
            if (const AssetDatabase* assets = m_viewer.Assets())
                for (const std::string& target : AssetsToActOn(path))
                    for (const auto& [file, guid] : assets->Paths())
                        if (ConvertsToPng(file) && (file == target || file.rfind(target + "/", 0) == 0))
                            m_resizeTextures.push_back(file);
            m_resizeConvert = true;
            m_resizeOpen = !m_resizeTextures.empty();
            if (m_resizeTextures.empty())
                log::info("No TGA or BMP files in %s to convert.", path.c_str());
        }
        ImGui::SetItemTooltip("TGA and BMP files rewritten as PNG: lossless, usually a third to a half of the size. Their GUIDs stay; "
                              "the originals go to the " RAY_BIN ".");
        if (type == AssetType::Mesh && ImGui::MenuItem("Create Prefab"))
        {
            const std::string prefab = m_viewer.CreatePrefabForMesh(path);
            if (!prefab.empty())
                m_touchedAssets.push_back(prefab);
        }
        // Also on the open scene: opening it again takes the file's version (after asking about
        // unsaved changes).
        if (type == AssetType::Scene && ImGui::MenuItem(path == m_viewer.OpenScenePath() ? "Reopen Scene" : "Open Scene"))
            RequestOpenScene(path);
        if (type == AssetType::Prefab)
            ImGui::MenuItem("Place in Scene (step 6c)", nullptr, false, false);
        if (ImGui::MenuItem("Show in Explorer"))
        {
            std::string error;
            if (!RevealInFileBrowser(m_viewer.AssetsFolder() / FromUtf8(path), error))
                log::error("Couldn't show %s: %s", path.c_str(), error.c_str());
        }
        if (ImGui::MenuItem("Copy Path"))
            ImGui::SetClipboardText(path.c_str());
        ImGui::Separator();
        if (ImGui::MenuItem("Copy", RAY_CTRL "+C"))
            m_assetClipboard = AssetsToActOn(path);
        if (ImGui::MenuItem("Paste", RAY_CTRL "+V", false, !m_assetClipboard.empty()))
        {
            SelectAsset(path);   // paste goes into this folder (or this file's folder)
            PasteAssets();
        }
        if (ImGui::MenuItem("Rename", "F2", false, AssetsToActOn(path).size() == 1))
            StartRename(path);
        const std::vector<std::string> targets = AssetsToActOn(path);
        if (ImGui::MenuItem(targets.size() > 1 ? ("Duplicate " + std::to_string(targets.size()) + " assets").c_str() : "Duplicate", RAY_CTRL "+D"))
            DuplicateAssets(targets);
        if (ImGui::MenuItem(targets.size() > 1 ? ("Delete " + std::to_string(targets.size()) + " assets").c_str() : "Delete", RAY_DELETE_KEY))
            RequestDeleteAssets(targets);
    }

    void Editor::StartRename(const std::string& path)
    {
        if (IsEngineAssetPath(path) || path.find(kObjectSeparator) != std::string::npos)
            return;   // (the engine's own: read-only; an object of a mesh file: named in the file)
        // Edit the name without its extension, as in Unity (folders: the whole name).
        const std::filesystem::path full = m_viewer.AssetsFolder() / FromUtf8(path);
        const std::string name = std::filesystem::is_directory(full) ? ToUtf8(full.filename()) : AssetStem(full);
        std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
        m_renamingPath = path;
        SelectAsset(path);
        m_renameFocus = true;
    }

    bool Editor::MeshIsAnimated(const AssetRecord& record)
    {
        // Whether a mesh file holds animations (its sidecar lists clips), read once a version of it.
        auto& known = m_meshAnimated[record.guid];
        if (known.first != record.contentHash || known.first == 0)
        {
            MetaClips clips;
            std::string error;
            const std::filesystem::path file = record.file.empty() ? m_viewer.AssetsFolder() / FromUtf8(record.path) : record.file;
            known.second = ReadMetaClips(MetaPathFor(file), clips, error) && !clips.clips.empty();
            known.first = record.contentHash == 0 ? 1 : record.contentHash;
        }
        return known.second;
    }

    void Editor::DrawRenameField(const AssetNode& node)
    {
        // In place of the name: Enter or clicking elsewhere renames, Esc keeps the old name.
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (m_renameFocus)
        {
            ImGui::SetKeyboardFocusHere();
            m_renameFocus = false;
        }
        ImGui::InputText("##rename", m_renameBuffer, sizeof(m_renameBuffer), ImGuiInputTextFlags_AutoSelectAll);
        if (!ImGui::IsItemDeactivated())
            return;
        const std::string path = m_renamingPath;
        m_renamingPath.clear();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, ImGuiKeyOwner_Any))
            return;
        const std::filesystem::path full = m_viewer.AssetsFolder() / FromUtf8(path);
        const std::string oldName = node.folder ? ToUtf8(full.filename()) : AssetStem(full);
        if (oldName == m_renameBuffer)
            return;
        std::string newPath, error;
        if (RenameAsset(m_viewer.AssetsFolder(), path, m_renameBuffer, newPath, error))
        {
            log::info("Renamed %s to %s", path.c_str(), newPath.c_str());
            m_touchedAssets.push_back(path);
            m_touchedAssets.push_back(newPath);
            SelectAsset(newPath);
            if (AssetTypeFromPath(newPath) == AssetType::Prefab)
                m_viewer.NamePrefabAfterFile(newPath);
            if (AssetTypeFromPath(newPath) == AssetType::Shader)
                m_viewer.NameShaderAfterFile(newPath);
        }
        else
            log::error("Couldn't rename %s: %s", path.c_str(), error.c_str());
    }

    void Editor::DuplicateAssets(const std::vector<std::string>& paths)
    {
        std::vector<std::string> copies;
        for (const std::string& path : paths)
        {
            if (IsEngineAssetPath(path) || path.find(kObjectSeparator) != std::string::npos)
                continue;   // (the engine's own: read-only)
            std::string newPath, error;
            if (DuplicateAsset(m_viewer.AssetsFolder(), path, newPath, error))
            {
                log::info("Duplicated %s as %s", path.c_str(), newPath.c_str());
                m_touchedAssets.push_back(newPath);
                if (AssetTypeFromPath(newPath) == AssetType::Prefab)
                    m_viewer.NamePrefabAfterFile(newPath);
                if (AssetTypeFromPath(newPath) == AssetType::Shader)
                    m_viewer.NameShaderAfterFile(newPath);
                copies.push_back(newPath);
            }
            else
                log::error("Couldn't duplicate %s: %s", path.c_str(), error.c_str());
        }
        // The copies become the selection (they show up once the file watcher lists them).
        if (!copies.empty())
        {
            m_explorerSelection = copies;
            m_explorerSelected = copies.back();
            m_explorerAnchor = copies.back();
        }
    }

    void Editor::RevealAsset(const std::string& path)
    {
        if (path.empty())
            return;
        SelectAsset(path);
        m_explorerReveal = path;
        m_pingPath = path;
        m_pingTime = ImGui::GetTime();
        // Its tab in front, if another tab covers it, without taking keyboard focus: the Inspector
        // keeps it, so Delete clears the field just clicked (2026-10-12), as in Unity.
        m_explorerToFront = true;
    }

    std::vector<std::string> Editor::CreatePrefabsFromInstances(const std::vector<std::string>& ids, const std::string& folder,
        NewPrefabKind kind, bool byAgent)
    {
        if (!m_scene)
            return {};
        if (InPrefabMode())
        {
            log::warning("Leave prefab mode first to make prefabs from the scene.");
            return {};
        }
        SceneDocument& document = m_scene->Document();
        // An instance of a prefab: Unity asks whether the new prefab is an original or a variant.
        if (kind == NewPrefabKind::Ask)
        {
            for (const std::string& id : ids)
                if (const flecs::entity line = document.Find(id); line && line.has<InstanceInfo>()
                    && line.get<InstanceInfo>().prefab != BuiltinPrefabGuid(kGroupPrefab))
                {
                    m_prefabKindIds = ids;
                    m_prefabKindFolder = folder;
                    m_openPrefabKindPrompt = true;
                    return {};
                }
            kind = NewPrefabKind::Original;   // only Groups: always originals
        }
        // Only the outermost of what's dragged: what's inside goes into its prefab anyway.
        std::unordered_set<flecs::entity_t> dragged;
        for (const std::string& id : ids)
            if (const flecs::entity e = document.Find(id))
                dragged.insert(e.id());
        std::vector<std::string> made;
        for (const std::string& id : ids)
        {
            const flecs::entity line = document.Find(id);
            if (!line)
                continue;
            if (SceneDocument::IsPart(line))
            {
                log::warning("%s is part of its instance's prefab: drag the instance itself to make a prefab.",
                    SceneDocument::NameOf(line).c_str());
                continue;
            }
            bool inside = false;
            for (flecs::entity p = SceneWorld::ParentOf(line); p && !inside; p = SceneWorld::ParentOf(p))
                inside = dragged.count(SceneDocument::OwnerOf(p).id()) != 0;
            if (inside)
                continue;
            const std::string name = SceneDocument::NameOf(line);
            PrefabFileData data;
            std::string error;
            const Guid base = line.has<InstanceInfo>() ? line.get<InstanceInfo>().prefab : Guid();
            if (kind == NewPrefabKind::Original && base != BuiltinPrefabGuid(kGroupPrefab) && !line.has<PrefabMissing>())
            {
                // An original: a copy of its prefab with the instance's changes (and what was placed
                // inside it) folded in, no longer linked to it.
                PrefabFileData baseData;
                if (!m_viewer.ReadPrefabFile(m_viewer.AssetPath(base), baseData) || !document.FoldIntoPrefab(line, baseData, data, error))
                {
                    log::warning("Couldn't make a prefab from %s: %s.", name.c_str(), error.empty() ? "its prefab can't be read" : error.c_str());
                    continue;
                }
            }
            else if (!document.MakePrefabFrom(line, name, data, error))
            {
                log::warning("Couldn't make a prefab from %s: %s.", name.c_str(), error.c_str());
                continue;
            }
            Guid guid;
            const std::string path = m_viewer.CreatePrefabFile(folder, name, data, guid);
            if (path.empty())
                continue;
            m_touchedAssets.push_back(path);
            document.SetPrefab(guid, path, data);   // known at once; the asset reload that follows reads the same file
            for (std::string& warning : document.TakeWarnings())
                log::warning("%s", warning.c_str());

            // The instance becomes an instance of it: same ID, placement, parent and place in the
            // file, nothing overridden (it is the prefab now).
            const SceneDocument::Snapshot before = document.TakeSnapshot(line);
            std::vector<SceneDocument::Snapshot> below;
            for (flecs::entity e : document.Descendants(line))
                below.push_back(document.TakeSnapshot(e));
            SceneDocument::Snapshot after;
            after.order = before.order;
            after.data.id = before.data.id;
            after.data.prefab = guid;
            after.data.prefabPath = path;
            after.data.parent = before.data.parent;
            after.data.active = before.data.active;
            after.data.position = before.data.position;
            after.data.rotation = before.data.rotation;
            after.data.scale = before.data.scale;
            const std::string stem = data.entities.front().name;
            std::unique_ptr<Command> step = std::make_unique<ReplaceInstanceCommand>("Create Prefab " + stem, before, std::move(below), after);
            if (byAgent)
                step = std::make_unique<AgentCommand>(std::move(step));
            Execute(std::move(step));
            log::info("Made prefab %s from %s; the instance in the scene is an instance of it now.", path.c_str(), name.c_str());
            made.push_back(path);
        }
        if (!made.empty())
            RevealAsset(made.back());
        return made;
    }

    void Editor::DrawPrefabKindPrompt()
    {
        static const char* kTitle = "Create Prefab";
        if (m_openPrefabKindPrompt)
        {
            ImGui::OpenPopup(kTitle);
            m_openPrefabKindPrompt = false;
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        // Unity's question and buttons.
        ImGui::TextUnformatted("Would you like to create a new original Prefab or a variant of this Prefab?");
        ImGui::TextUnformatted("An original is a copy with this instance's changes, on its own.");
        ImGui::TextUnformatted("A variant is based on the prefab, keeps following it, and holds this instance's changes.");
        ImGui::Spacing();
        const float width = 130.f * m_scale;
        auto run = [&](NewPrefabKind kind) {
            const std::vector<std::string> ids = std::exchange(m_prefabKindIds, {});
            ImGui::CloseCurrentPopup();
            CreatePrefabsFromInstances(ids, m_prefabKindFolder, kind);
        };
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.45f, 0.45f, 0.45f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.32f, 0.32f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f, 0.40f, 0.40f, 1.f));
        if (ImGui::Button("Original Prefab", ImVec2(width, 0.f)))
            run(NewPrefabKind::Original);
        ImGui::SameLine();
        if (ImGui::Button("Prefab Variant", ImVec2(width, 0.f)))
            run(NewPrefabKind::Variant);
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_prefabKindIds.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    void Editor::FolderDropTarget(const std::string& folder)
    {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            m_explorerHoverFolder = folder;   // where files dropped from Windows go
        if (!ImGui::BeginDragDropTarget())
            return;
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
        {
            const std::string dragged(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
            if (dragged != folder)   // a folder let go on itself: nothing to do
                MoveAssets(AssetsToActOn(dragged), folder);
        }
        ImGui::EndDragDropTarget();
    }

    void Editor::MoveAssets(const std::vector<std::string>& paths, const std::string& folder)
    {
        // The open scene stays where the editor saves it: open another one before moving it.
        const std::string& open = m_viewer.OpenScenePath();
        std::vector<std::string> moved;
        for (const std::string& path : paths)
        {
            if (IsEngineAssetPath(path) || path.find(kObjectSeparator) != std::string::npos)
                continue;   // (the engine's own: it stays in the engine)
            if (!open.empty() && (open == path || open.compare(0, path.size() + 1, path + "/") == 0))
            {
                log::warning("%s is (or holds) the open scene; open another scene before moving it.", path.c_str());
                continue;
            }
            std::string newPath, error;
            if (MoveAsset(m_viewer.AssetsFolder(), path, folder, newPath, error))
            {
                if (newPath != path)
                    log::info("Moved %s to %s", path.c_str(), newPath.c_str());
                    m_touchedAssets.push_back(path);
                    m_touchedAssets.push_back(newPath);
                moved.push_back(newPath);
            }
            else
                log::error("Couldn't move %s: %s", path.c_str(), error.c_str());
        }
        if (!moved.empty())
        {
            m_explorerSelection = moved;
            m_explorerSelected = moved.back();
            m_explorerAnchor = moved.back();
            m_explorerReveal = moved.back();   // open the folder it went to
        }
    }

    bool Editor::RowClickReleased(const std::string& path, bool canPress)
    {
        // Unity selects an asset when the click is released, not pressed, so pressing on one to
        // drag it (onto a material's texture slot) leaves the Inspector showing what it showed.
        if (canPress && ImGui::IsItemClicked(ImGuiMouseButton_Left))
            m_explorerPressed = path;
        return m_explorerPressed == path && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemHovered()
            && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left);
    }

    void Editor::SelectAsset(const std::string& path)
    {
        m_explorerSelected = path;
        m_explorerSelection = { path };
        m_explorerAnchor = path;
    }

    void Editor::ClickAsset(const std::string& path, bool toggle, bool range)
    {
        m_explorerSelection = ClickSelection(m_explorerSelection, m_explorerRows, m_explorerAnchor, path, toggle, range);
        m_explorerSelected = m_explorerSelection.empty() ? std::string() : m_explorerSelection.back();
    }

    bool Editor::IsAssetSelected(const std::string& path) const
    {
        return std::find(m_explorerSelection.begin(), m_explorerSelection.end(), path) != m_explorerSelection.end();
    }

    std::vector<std::string> Editor::AssetsToActOn(const std::string& path) const
    {
        return IsAssetSelected(path) ? m_explorerSelection : std::vector<std::string>{ path };
    }

    void Editor::StepExplorerSelection(int step, bool extend)
    {
        const std::string next = StepThrough(m_explorerRows, m_explorerSelected, step);
        if (next.empty())
            return;
        if (extend)
        {
            m_explorerSelection = ClickSelection(m_explorerSelection, m_explorerRows, m_explorerAnchor, next, false, true);
            m_explorerSelected = next;
        }
        else
            SelectAsset(next);
        m_explorerScrollTo = next;
        InspectAsset(next);
    }

    void Editor::RequestDeleteAssets(const std::vector<std::string>& requested, bool byAgent)
    {
        // A file inside a selected folder goes with the folder: ask about the folder only.
        std::vector<std::string> paths;
        for (const std::string& path : requested)
        {
            if (IsEngineAssetPath(path) || path.find(kObjectSeparator) != std::string::npos || path.rfind(kEngineShaderSelection, 0) == 0)
                continue;   // (the engine's own: never deleted; an object of a mesh file: goes with its file)
            const bool insideAnother = std::any_of(requested.begin(), requested.end(), [&](const std::string& other) {
                return other != path && path.compare(0, other.size() + 1, other + "/") == 0;
            });
            if (!insideAnother && std::find(paths.begin(), paths.end(), path) == paths.end())
                paths.push_back(path);
        }
        // The open scene can't be deleted from under the editor: open another one first.
        const std::string& open = m_viewer.OpenScenePath();
        for (const std::string& path : paths)
            if (!open.empty() && (open == path || open.compare(0, path.size() + 1, path + "/") == 0))
            {
                log::warning("%s is (or holds) the open scene; open another scene before deleting it.", path.c_str());
                return;
            }
        if (paths.empty())
            return;
        m_deletePaths = std::move(paths);
        m_deleteByAgent = byAgent;
        m_openDeletePrompt = true;
    }

    void Editor::DrawDeletePrompt()
    {
        static const char* kTitle = "Delete Asset";
        if (m_openDeletePrompt)
        {
            ImGui::OpenPopup(kTitle);
            m_openDeletePrompt = false;
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (!ImGui::BeginPopupModal(kTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
            return;
        widgets::ModalBackdrop();
        if (m_deleteByAgent)
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kEditorAccent), "An agent asks to delete:");
        bool anyFolder = false, anyPrefab = false;
        for (const std::string& path : m_deletePaths)
        {
            anyFolder = anyFolder || std::filesystem::is_directory(m_viewer.AssetsFolder() / FromUtf8(path));
            anyPrefab = anyPrefab || AssetTypeFromPath(path) == AssetType::Prefab;
        }
        // A Code folder file is listed by its name (its selection is "code:" and its full path).
        auto nameOf = [](const std::string& path) {
            return path.rfind(kCodeFileSelection, 0) == 0 ? "Code/" + ToUtf8(FromUtf8(path.substr(std::string(kCodeFileSelection).size())).filename())
                                                          : path;
        };
        if (m_deletePaths.size() == 1)
            ImGui::Text("Delete %s%s?", nameOf(m_deletePaths[0]).c_str(), anyFolder ? " and everything in it" : "");
        else
        {
            // Several: how many, and their names (the first few).
            ImGui::Text("Delete these %zu assets%s?", m_deletePaths.size(), anyFolder ? " (folders with everything in them)" : "");
            const size_t shown = std::min<size_t>(m_deletePaths.size(), 8);
            for (size_t i = 0; i < shown; ++i)
                ImGui::BulletText("%s", nameOf(m_deletePaths[i]).c_str());
            if (m_deletePaths.size() > shown)
                ImGui::BulletText("and %zu more", m_deletePaths.size() - shown);
        }
        ImGui::TextUnformatted("They go to the " RAY_BIN " with their .meta files, so they can be restored from there.");
        if (anyPrefab || anyFolder)
            ImGui::TextUnformatted("Instances of a deleted prefab stay in scenes as placeholders until it's back.");
        ImGui::Spacing();
        const float width = 110.f * m_scale;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.45f, 0.45f, 0.45f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.32f, 0.32f, 1.f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f, 0.40f, 0.40f, 1.f));
        // Delete is the default (2026-10-11): highlighted, and Enter deletes. Esc cancels. Not
        // when an agent asked: a prompt that appears on its own mustn't be answered by a key the user
        // was pressing for something else.
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(kEditorAccent));
        const bool enter = !m_deleteByAgent && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
        const bool remove = ImGui::Button("Delete", ImVec2(width, 0.f)) || enter;
        ImGui::PopStyleColor();
        if (remove)
        {
            for (const std::string& path : m_deletePaths)
            {
                std::string error;
                // A Code folder file (selected there, Delete pressed): not under Assets, so recycled by its own
                // path (2026-11-21: it was looked for under Assets and not found).
                if (path.rfind(kCodeFileSelection, 0) == 0)
                {
                    const std::filesystem::path file = FromUtf8(path.substr(std::string(kCodeFileSelection).size()));
                    if (RecycleFiles({ file }, error))
                    {
                        log::info("Deleted %s. The code builds again by itself.", ToUtf8(file.filename()).c_str());
                        std::erase(m_explorerSelection, path);
                    }
                    else
                        log::error("Couldn't delete %s: %s", ToUtf8(file).c_str(), error.c_str());
                    continue;
                }
                if (DeleteAssetFiles(m_viewer.AssetsFolder(), path, error))
                {
                    log::info("Deleted %s", path.c_str());
                    m_touchedAssets.push_back(path);
                    std::erase_if(m_explorerSelection, [&](const std::string& selected) {
                        return selected == path || selected.compare(0, path.size() + 1, path + "/") == 0;
                    });
                }
                else
                    log::error("Couldn't delete %s: %s", path.c_str(), error.c_str());
            }
            m_explorerSelected = m_explorerSelection.empty() ? std::string() : m_explorerSelection.back();
            if (m_deleteByAgent)
                log::info("Agent: deleted %zu %s, as you allowed.", m_deletePaths.size(), m_deletePaths.size() == 1 ? "asset" : "assets");
            m_deletePaths.clear();
            m_deleteByAgent = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(width, 0.f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            if (m_deleteByAgent)
                log::info("Didn't delete the assets an agent asked to delete.");
            m_deletePaths.clear();
            m_deleteByAgent = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    void Editor::DropAsset(const std::string& path, const std::optional<float2>& sceneUv)
    {
        switch (AssetTypeFromPath(path))
        {
        case AssetType::Mesh:
            // Everything in a scene is a prefab instance; a mesh becomes placeable as a prefab.
            // A box, as well as the Console (2026-11-16: here, a popup is better).
            log::warning("%s is a mesh. A scene holds prefab instances only: right-click the mesh in the Explorer > "
                         "Create Prefab, then drag the prefab in.", path.c_str());
            m_meshDropped = path;
            break;
        case AssetType::Prefab:
        {
            if (!m_scene)
            {
                log::warning("Open a scene first (double-click one in the Explorer), then drag %s in.", path.c_str());
                break;
            }
            const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
            if (!record || !m_scene->Document().Prefab(record->guid))
            {
                log::error("Couldn't place %s: the scene doesn't know this prefab (is the file valid? see the Console's "
                           "warnings).", path.c_str());
                break;
            }
            if (sceneUv)
            {
                // Dropped in the Scene: on the surface under the cursor. Where that is comes from a ray
                // traced on the GPU, a frame or two later (see ApplyPick).
                m_viewer.RequestPick(*sceneUv);
                m_placePrefab = record->guid;
                m_dropMaterial = Guid();
                m_pickPending = false;   // this answer is for the placement, not a click
            }
            else
                PlacePrefab(record->guid, float3(0.f));   // dropped in the Hierarchy: at the origin, as in Unity
            break;
        }
        case AssetType::Material:
        {
            // Dropped on a mesh in the Scene: that part of that instance gets the material, as in
            // Unity. Which instance and part comes from a GPU ray, a frame or two later (ApplyPick).
            const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
            if (!m_scene || !sceneUv || !record)
            {
                log::warning("To give %s to an instance, drop it on the instance in the Scene, or on a Material Slots field "
                             "in the Inspector.", path.c_str());
                break;
            }
            m_viewer.RequestPick(*sceneUv);
            m_dropMaterial = record->guid;
            m_dropUpright = ImGui::GetIO().KeyShift;   // (a decal's material, Shift held: no random turn)
            m_placePrefab = Guid();
            m_pickPending = false;
            break;
        }
        case AssetType::Scene:
            log::info("To open %s, double-click it in the Explorer.", path.c_str());
            break;
        default:
            log::warning("%s can't be placed in a scene: only prefabs can.", path.c_str());
            break;
        }
    }

    void Editor::AssignDroppedMaterial(const Guid& material, flecs::entity instance, const std::string& slot)
    {
        const std::string materialPath = m_viewer.AssetPath(material);
        if (!instance)
        {
            log::info("%s was dropped on nothing: drop it on an instance.", materialPath.c_str());
            return;
        }
        std::string componentId;
        Json::Value prefabValue;
        if (slot.empty() || !FindField(instance, "MaterialSlots", slot, componentId, prefabValue))
        {
            const flecs::entity prefab = instance.target(flecs::IsA);
            log::error("Couldn't give %s to this instance: its prefab%s has no Materials component to override. "
                       "(Prefabs made with Create Prefab have one; or Add Component > Materials in the Inspector.)", materialPath.c_str(),
                prefab ? (" " + prefab.get<PrefabInfo>().path).c_str() : "");
            return;
        }
        // The prefab's own value removes the override rather than storing a copy, as in the Inspector.
        const Json::Value value = material.ToString();
        Execute(std::make_unique<OverrideCommand>(
            std::vector<OverrideCommand::Change>{ { m_scene->Document().AddressOf(instance), componentId, slot,
                SceneDocument::AddedComponents(instance).count(componentId) ? value : value == prefabValue ? Json::Value() : value } },
            slot));
    }

    void Editor::PlacePrefab(const Guid& prefab, const float3& position)
    {
        if (!m_scene)
            return;
        const flecs::entity prefabEntity = m_scene->Document().Prefab(prefab);
        if (!prefabEntity)
            return;
        const Name* name = prefabEntity.try_get<Name>();
        SceneDocument::Placement placement;
        placement.position = position;
        Execute(std::make_unique<PlaceInstanceCommand>(prefab, placement,
            "Place " + (name && !name->value.empty() ? name->value : std::string("instance"))));
        m_scrollHierarchyToActive = true;
    }
}
