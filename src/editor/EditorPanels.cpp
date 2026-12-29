// RayEngine - the editor's Hierarchy, Inspector, Console and Stats panels.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"
#include "editor/DeleteKey.h"
#include "editor/EditorIcons.h"
#include "play/ProjectComponents.h"
#include "render/SceneVolumes.h"
#include "scene/StarterObjects.h"
#include "scene/Theme.h"
#include "scene/UiComponents.h"

#include "Viewer.h"
#include "editor/AssetCommands.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"
#include "project/AssetMeta.h"
#include "scene/ComponentReflection.h"
#include "scene/ValueComponents.h"
#include "stats/StatsPanel.h"

#include <donut/core/log.h>

#include <imgui_internal.h>   // the drop target over a whole panel

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_set>

using namespace donut;
using namespace donut::math;

namespace ray
{

    namespace
    {
        // A component type's Inspector name ("Button"), by its name in files.
        const char* LabelOfType(const char* type)
        {
            const ValueType* t = FindValueType(type);
            return t ? t->label : type;
        }

        // Whether `entity` has a component of this type (its own or its prefab's): an engine one or a
        // project's.
        bool HasComponentNamed(flecs::entity entity, const char* type)
        {
            const ValueType* t = FindValueType(type);
            if (!t)
                return false;
            flecs::world world = entity.world();
            flecs::entity_t id = EngineComponentId(world, *t);
            if (!id)
                id = ProjectComponentId(world.c_ptr(), type);
            return id && entity.has(id);
        }
    }
    // ---- Hierarchy ------------------------------------------------------------------------------

    // Something of its prefab this instance (or part) changes: the blue bar on its row.
    static bool ChangesItsPrefab(flecs::entity entity)
    {
        const flecs::entity owner = SceneDocument::OwnerOf(entity);
        const InstanceDetails* details = owner.try_get<InstanceDetails>();
        if (!details)
            return false;
        if (!SceneDocument::IsPart(entity))
            return !details->overrides.empty() || !details->added.empty() || !details->removed.empty();
        const std::string key = SceneDocument::PartKey(entity);
        if (details->overrides.count(key) || !SceneDocument::AddedComponents(entity).empty())
            return true;
        const flecs::entity node = entity.target(flecs::IsA);
        if (const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr)
            for (const auto& [type, id] : info->componentIds)
                if (details->overrides.count(JoinAddress(info->boundary, id)) || SceneDocument::IsRemoved(entity, id))
                    return true;
        return false;
    }

    void Editor::RebuildHierarchyEntries()
    {
        // At 100,000 instances this takes a few tens of milliseconds, and happens only when
        // instances come, go or move in the tree, or a prefab changes; only the rows on screen are
        // drawn, and parts are listed only under open rows.
        m_entries.clear();
        m_hungOn.clear();
        const SceneDocument& document = m_scene->Document();
        const std::vector<flecs::entity> lines = document.InstancesInOrder();
        m_entries.reserve(lines.size());
        for (flecs::entity instance : lines)
        {
            const InstanceInfo& info = instance.get<InstanceInfo>();
            HierarchyEntry entry;
            entry.id = info.id;
            const std::string name = SceneDocument::NameOf(instance);   // its own, or the prefab's
            entry.name = !name.empty() ? name : "(unnamed)";
            entry.groupKey = info.prefab.ToString();
            entry.builtinGroup = info.prefab == BuiltinPrefabGuid(kGroupPrefab);
            // (A Group is nothing but what's put on it: its components and name are its own, not
            // changes to a prefab, so no blue bar: 2026-10-18.)
            entry.overridden = !entry.builtinGroup && ChangesItsPrefab(instance);
            entry.inactive = !SceneWorld::ActiveInHierarchy(instance);
            entry.parent = document.ParentAddress(instance);
            if (!entry.parent.empty())
            {
                m_hungOn.insert(entry.parent);
                // Unity's "+": hung under a prefab instance by the scene; a Group's content isn't marked.
                const flecs::entity parent = document.Find(entry.parent);
                const flecs::entity owner = parent ? SceneDocument::OwnerOf(parent) : flecs::entity();
                entry.added = !owner || owner.get<InstanceInfo>().prefab != BuiltinPrefabGuid(kGroupPrefab) || parent != owner;
            }
            entry.hasChildren = instance.has<Parts>();   // any part means one directly under it
            if (const flecs::entity prefab = instance.target(flecs::IsA))
            {
                entry.groupLabel = BuiltinDisplayName(document.PrefabName(info.prefab));
                // Its icon (2026-11-18): its first component's; a prefab's own, then what the
                // instance adds (an Empty has only those). Group or Marker is settled below, with its children.
                std::vector<std::string> types;
                if (const PrefabInfo* own = prefab.try_get<PrefabInfo>(); own && !entry.builtinGroup)
                    for (const std::string& id : own->componentOrder)
                        if (!SceneDocument::IsRemoved(instance, id))
                            types.push_back(ComponentData{ id }.Type());
                for (const std::string& id : SceneDocument::AddedComponentOrder(SceneDocument::AddedComponents(instance)))
                    types.push_back(ComponentData{ id }.Type());
                entry.icon = ObjectIcon(types, !entry.builtinGroup, false);
            }
            else
            {
                const InstanceDetails* details = instance.try_get<InstanceDetails>();
                entry.groupLabel = "Missing prefab " + (details && !details->prefabPath.empty() ? details->prefabPath : entry.groupKey);
                entry.missing = true;
            }
            m_entries.push_back(std::move(entry));
        }
        for (HierarchyEntry& entry : m_entries)
        {
            entry.hasChildren = entry.hasChildren || m_hungOn.count(entry.id) != 0;
            if (entry.icon == Icon::Marker && entry.hasChildren)
                entry.icon = Icon::Group;   // (an Empty with nothing on it: grouping what's under it)
        }
        m_entriesVersion = document.StructureVersion();
        m_entriesWorldVersion = m_scene->World().StructureVersion();
        m_hierarchyDirty = true;
    }

    std::vector<HierarchyEntry> Editor::HierarchyPartEntries(const std::string& address)
    {
        std::vector<HierarchyEntry> parts;
        const SceneDocument& document = m_scene->Document();
        const flecs::entity entity = document.Find(address);
        if (!entity)
            return parts;
        for (flecs::entity part : document.ChildParts(entity))
        {
            HierarchyEntry entry;
            entry.id = document.AddressOf(part);
            const std::string name = SceneDocument::NameOf(part);
            entry.name = !name.empty() ? name : "(unnamed)";
            entry.overridden = ChangesItsPrefab(part);
            entry.inactive = !SceneWorld::ActiveInHierarchy(part);
            entry.part = true;
            entry.hasChildren = !document.ChildParts(part).empty() || m_hungOn.count(entry.id) != 0;
            parts.push_back(std::move(entry));
        }
        return parts;
    }

    void Editor::RevealInHierarchy(const std::string& address)
    {
        // Every row above it opens (its group too, when grouped by prefab).
        const SceneDocument& document = m_scene->Document();
        const flecs::entity entity = document.Find(address);
        if (!entity)
            return;
        const flecs::entity owner = SceneDocument::OwnerOf(entity);
        if (m_collapsedGroups.erase(owner.get<InstanceInfo>().prefab.ToString()))
            m_hierarchyDirty = true;
        for (flecs::entity parent = SceneWorld::ParentOf(entity); parent; parent = SceneWorld::ParentOf(parent))
            if (m_expanded.insert(document.AddressOf(parent)).second)
                m_hierarchyDirty = true;
    }

    void Editor::PingInHierarchy(const std::string& address)
    {
        RevealInHierarchy(address);
        m_hierarchyPing = address;
        m_hierarchyPingTime = ImGui::GetTime();
        m_hierarchyPingScroll = true;
    }

    void Editor::DrawHierarchy()
    {
        const bool visible = ImGui::Begin("Hierarchy", nullptr, kPanelFlags);
        KeepReachable();
        if (!visible)
        {
            ImGui::End();
            return;
        }
        // While an import has drafts, the Import Assistant sits at the bottom (2026-11-22: "Can the
        // assistant actually just go into the hiearchy at the bottom directly rather than being its own tab
        // too? ... so you cant get confused"); the Hierarchy above it is the ordinary one ("the hierarchy
        // should look and act identical. no special rules").
        if (m_import)
        {
            const float available = ImGui::GetContentRegionAvail().y;
            const float folded = ImGui::GetFrameHeightWithSpacing() * 2.f + ImGui::GetStyle().ItemSpacing.y;
            float& footer = m_import->footerHeight;
            if (footer <= 0.f)
                footer = available * 0.55f;
            footer = m_import->footerFolded ? folded : std::clamp(footer, folded * 2.f, std::max(folded * 2.f, available - 80.f * m_scale));
            if (ImGui::BeginChild("tree", ImVec2(0.f, available - footer - 6.f * m_scale)))
                DrawHierarchyContents();
            ImGui::EndChild();
            // The divider: drag it, double-click to fold the Assistant to a line or open it again.
            ImGui::InvisibleButton("divider", ImVec2(-FLT_MIN, 6.f * m_scale));
            const bool over = ImGui::IsItemHovered() || ImGui::IsItemActive();
            if (over)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            if (ImGui::IsItemActive() && !m_import->footerFolded)
                footer -= ImGui::GetIO().MouseDelta.y;
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                m_import->footerFolded = !m_import->footerFolded;
            ImGui::SetItemTooltip("Drag to make the Import Assistant bigger or smaller; double-click to fold it to a line.");
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, (a.y + b.y) * 0.5f), ImVec2(b.x, (a.y + b.y) * 0.5f),
                over ? kEditorAccent : ImGui::GetColorU32(ImGuiCol_Separator), over ? 2.f : 1.f);
            if (ImGui::BeginChild("import"))
                DrawImportFooter();
            ImGui::EndChild();
        }
        else
            DrawHierarchyContents();
        ImGui::End();
    }

    void Editor::DrawHierarchyContents()
    {
        if (!m_scene)
        {
            ImGui::TextDisabled("No scene open (see the Console).");
            return;
        }

        SceneDocument& document = m_scene->Document();
        if (m_entriesVersion != document.StructureVersion() || m_entriesWorldVersion != m_scene->World().StructureVersion())
            RebuildHierarchyEntries();

        // Search: instance names, prefab names or IDs (as Unity's Hierarchy search box).
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##search", "Search", m_hierarchyFilter, sizeof(m_hierarchyFilter));
        if (m_appliedFilter != m_hierarchyFilter)
        {
            m_appliedFilter = m_hierarchyFilter;
            m_hierarchyDirty = true;
        }

        // Selecting in the Scene shows the active instance here: the rows above it open, the list
        // scrolls to it.
        std::string reveal;
        if (m_scrollHierarchyToActive && !m_scene->Selection().empty())
        {
            reveal = m_scene->Selection().back();
            RevealInHierarchy(reveal);
        }
        m_scrollHierarchyToActive = false;
        // An object field clicked in the Inspector: its object's row, without selecting it.
        if (m_hierarchyPingScroll && reveal.empty())
            reveal = m_hierarchyPing;
        m_hierarchyPingScroll = false;
        if (m_hierarchyDirty)
        {
            m_hierarchy = m_prefs.groupByPrefab
                ? BuildHierarchyRows(m_entries, m_appliedFilter, m_collapsedGroups, true)
                : BuildHierarchyTree(m_entries, m_appliedFilter, m_expanded,
                      [this](const std::string& address) { return HierarchyPartEntries(address); });
            m_hierarchyDirty = false;
        }
        int scrollTo = -1;
        if (!reveal.empty())
            for (size_t i = 0; i < m_hierarchy.rows.size(); ++i)
                if (const HierarchyEntry* entry = RowEntry(m_hierarchy, m_entries, m_hierarchy.rows[i]); entry && entry->id == reveal)
                    scrollTo = int(i);

        const bool searching = !m_appliedFilter.empty();
        if (!searching && InPrefabMode())
            ImGui::TextDisabled("Prefab mode: %s", m_prefabStage->Path().c_str());
        else if (!searching)
            ImGui::TextDisabled("%s  -  %zu instances", m_viewer.OpenScenePath().c_str(), m_entries.size());
        else
        {
            size_t matches = 0;
            if (m_prefs.groupByPrefab)
                for (const HierarchyGroup& group : m_hierarchy.groups)
                    matches += group.shown;
            else
                matches = m_hierarchy.rows.size();
            ImGui::TextDisabled("%zu of %zu instances match", matches, m_entries.size());
        }

        // Alternating row shades for readability; a selected row stays blue under the mouse.
        PushTableRowShades();
        const ImGuiIO& io = ImGui::GetIO();
        std::string toggleGroup;
        // Rows touch (no vertical cell padding), so a drop between two rows lands on one of them
        // (its top or bottom edge), never in a gap that would count as empty space.
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ImGui::GetStyle().CellPadding.x, 0.f));
        m_hierarchyRowsBottom = 0.f;
        if (ImGui::BeginTable("rows", 1, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY))
        {
            ImGuiListClipper clipper;
            clipper.Begin(int(m_hierarchy.rows.size()));
            if (scrollTo >= 0)
                clipper.IncludeItemByIndex(scrollTo);
            while (clipper.Step())
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    DrawHierarchyRow(i, m_hierarchy.rows[size_t(i)], io, scrollTo, toggleGroup);
            // A left click on empty space (below the rows, not on the scrollbar) selects nothing, as
            // in Unity (2026-10-12).
            if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered()
                && !ImGui::GetDragDropPayload() && ImGui::GetCurrentWindow()->InnerClipRect.Contains(ImGui::GetMousePos())
                && ImGui::GetMousePos().y > m_hierarchyRowsBottom)
            {
                m_inspectedAssetPath.clear();   // an asset shown in the Inspector goes too, as in Unity
                if (!m_scene->Selection().empty())
                    Execute(std::make_unique<SelectCommand>(std::vector<std::string>{}));
            }
            // Right-click empty space: create a Group, paste (Unity's Hierarchy menu).
            if (ImGui::BeginPopupContextWindow("hierarchyEmpty", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                if (ImGui::BeginMenu("Create"))
                {
                    DrawCreateItems();
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Paste", RAY_CTRL "+V", false, !m_instanceClipboard.empty()))
                    PasteInstances();
                ImGui::EndPopup();
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        if (!toggleGroup.empty())
        {
            if (!m_collapsedGroups.erase(toggleGroup))
                m_collapsedGroups.insert(toggleGroup);
            m_hierarchyDirty = true;
        }
        if (m_hierarchy.rows.empty() && searching)
            ImGui::TextDisabled("Nothing matches \"%s\".", m_appliedFilter.c_str());

        // Keys while the Hierarchy has focus (the Explorer's own keys work on assets when it has
        // focus): Delete, Ctrl+D duplicate, Ctrl+A select all, F2 rename, Up and Down to step
        // through rows, Right and Left to open and close them.
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !io.WantTextInput && m_renamingInstance.empty())
        {
            if (DeletePressed())
                DeleteSelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
                DuplicateSelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
                SelectAll(true);
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C))
                CopySelection();
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V))
                PasteInstances();
            if (ImGui::IsKeyPressed(ImGuiKey_F2, false) && !m_scene->Selection().empty())
                StartRenameInstance(m_scene->Selection().back());
            if (!io.KeyCtrl && !io.KeyAlt)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
                    StepHierarchySelection(+1, io.KeyShift);
                if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
                    StepHierarchySelection(-1, io.KeyShift);
                if (!m_prefs.groupByPrefab && !m_scene->Selection().empty())
                {
                    const std::string& active = m_scene->Selection().back();
                    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && m_expanded.insert(active).second)
                        m_hierarchyDirty = true;
                    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && m_expanded.erase(active))
                        m_hierarchyDirty = true;
                }
            }
        }

        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            m_hierarchyPressed.clear();   // (released over another row, or scrolled out of view)

        // Dropped on empty space: a prefab is placed at the origin (as Unity does); instances
        // dragged there go back to the top level, last.
        if (ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->InnerRect, ImGui::GetID("hierarchyDrop")))
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                DropAsset(std::string(static_cast<const char*>(payload->Data), size_t(payload->DataSize)));
                ImGui::SetWindowFocus();   // (the Hierarchy takes the keys: Delete deletes what was placed)
            }
            // (Only below the last row: over the rows, each row takes the drop itself.)
            if (ImGui::GetMousePos().y > m_hierarchyRowsBottom)
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kInstancePayload))
                {
                    const std::string dragged(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    MoveInstances(m_scene->IsSelected(dragged) ? m_scene->Selection() : std::vector<std::string>{ dragged }, "");
                }
            ImGui::EndDragDropTarget();
        }
    }

    void Editor::DrawHierarchyRow(int i, const HierarchyRow& row, const ImGuiIO& io, int scrollTo, std::string& toggleGroup)
    {
        const HierarchyGroup* group = m_prefs.groupByPrefab && !m_hierarchy.groups.empty() ? &m_hierarchy.groups[size_t(row.group)] : nullptr;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(i);
        const HierarchyEntry* found = RowEntry(m_hierarchy, m_entries, row);
        if (!found)
        {
            // A prefab's group: its name and how many instances it holds. Click to open or close
            // (always open while searching).
            ImGui::SetNextItemOpen(group->open);
            if (group->missing)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.78f, 0.35f, 1.f));
            if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
                ImGui::PushFont(bold, 0.f);
            else
                ImGui::PushFont(nullptr, 0.f);
            const bool open = ImGui::TreeNodeEx(group->label.c_str(),
                ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoAutoOpenOnLog);
            ImGui::PopFont();
            if (group->missing)
                ImGui::PopStyleColor();
            if (open != group->open && m_appliedFilter.empty())
                toggleGroup = group->key;
            ImGui::SameLine();
            if (!m_appliedFilter.empty())
                ImGui::TextDisabled("%zu of %zu", group->shown, group->total);
            else
                ImGui::TextDisabled("%zu", group->total);
            ImGui::PopID();
            return;
        }
        const HierarchyEntry entry = *found;   // copied: commands below can rebuild the rows
        const bool selected = m_scene->IsSelected(entry.id);
        // Grouped: under the header's label. The tree: a margin (so the override bar at the row's left
        // edge doesn't cover the first letter) plus a step per level.
        const float step = ImGui::GetTreeNodeToLabelSpacing();
        const float indent = (m_prefs.groupByPrefab ? step : 8.f * m_scale) + float(row.depth) * step * 0.8f;
        ImGui::Indent(indent);
        if (selected)
        {
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImGui::GetStyleColorVec4(ImGuiCol_Header));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImGui::GetStyleColorVec4(ImGuiCol_Header));
        }
        // Text colour (2026-10-12): prefab instances and their parts in Unity's prefab blue,
        // Groups white, a missing prefab's instances yellow (as their group's header); a selected
        // row white (blue on the blue highlight can't be read). Switched off (or under something
        // switched off): the same colour, dimmed, as Unity shows inactive objects.
        ImVec4 textColour = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        if (!selected)
        {
            if (entry.missing)
                textColour = ImVec4(0.95f, 0.78f, 0.35f, 1.f);
            else if (!entry.builtinGroup)
                textColour = kPrefabTextColour;
        }
        if (entry.inactive)
            textColour.w *= 0.45f;
        ImGui::PushStyleColor(ImGuiCol_Text, textColour);
        if (m_renamingInstance == entry.id)
        {
            // Renaming in place: Enter (or clicking elsewhere) keeps it, Esc puts the old name back.
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (m_instanceRenameFocus)
            {
                ImGui::SetKeyboardFocusHere();
                m_instanceRenameFocus = false;
            }
            const bool enter = ImGui::InputText("##rename", m_instanceRename, sizeof(m_instanceRename),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
                m_renamingInstance.clear();
            else if (enter || ImGui::IsItemDeactivated())
            {
                Execute(std::make_unique<RenameCommand>(entry.id, m_instanceRename));
                m_renamingInstance.clear();
            }
        }
        else
        {
            // An arrow when it has children (closed by default); a click on the arrow opens or closes,
            // a click on the name selects.
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_NoTreePushOnOpen
                | ImGuiTreeNodeFlags_NoAutoOpenOnLog | ImGuiTreeNodeFlags_FramePadding;
            if (!entry.hasChildren || m_prefs.groupByPrefab || !m_appliedFilter.empty())
                flags |= ImGuiTreeNodeFlags_Leaf;
            if (selected)
                flags |= ImGuiTreeNodeFlags_Selected;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 1.f * m_scale));
            ImGui::SetNextItemOpen(row.open);
            const float labelX = ImGui::GetCursorScreenPos().x + ImGui::GetTreeNodeToLabelSpacing();   // (where ImGui puts the label)
            const bool open = ImGui::TreeNodeEx(entry.id.c_str(), flags, "%s%s", IconPadding(), entry.name.c_str());
            ImGui::PopStyleVar();
            // Its icon (2026-11-18): its first component's, white on an Empty, prefab blue on a prefab
            // instance (whose name is blue too; the prefab icon when it has only a mesh). Dimmed as its name
            // when switched off.
            if (entry.icon != Icon::None && !entry.missing)
            {
                const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                const float size = ImGui::GetFontSize();
                ImVec4 colour = ImGui::ColorConvertU32ToFloat4(entry.builtinGroup ? IM_COL32(236, 236, 236, 255) : IconColour(Icon::Prefab));
                if (entry.inactive)
                    colour.w *= 0.45f;
                DrawIcon(ImGui::GetWindowDrawList(),
                    ImVec2(std::floor(labelX), std::floor(min.y + (max.y - min.y - size) * 0.5f)), size,
                    entry.icon, ImGui::ColorConvertFloat4ToU32(colour));
            }
            if (open != row.open && !(flags & ImGuiTreeNodeFlags_Leaf))
            {
                if (open)
                    m_expanded.insert(entry.id);
                else
                    m_expanded.erase(entry.id);
                m_hierarchyDirty = true;
            }
            else if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
            {
                // Pressing on one of several selected rows keeps them all selected, so a drag takes
                // them all (2026-10-12); let go without dragging and it alone is selected, as
                // in Unity. Pressing on a row not selected selects it on letting go too, so it can be
                // dragged onto an object field in the Inspector without the Inspector changing to it
                // (2026-11-12).
                if (!io.KeyCtrl && !io.KeyShift && (!selected || m_scene->Selection().size() > 1))
                    m_hierarchyPressed = entry.id;
                else
                    SelectFromList(entry.id, io.KeyCtrl, io.KeyShift);
            }
            if (m_hierarchyPressed == entry.id && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                if (ImGui::IsItemHovered() && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left))
                    SelectFromList(entry.id, false, false);
                m_hierarchyPressed.clear();
            }
            // Hung under a prefab instance by the scene: Unity's "+", after the name. Drawn, not an
            // item, so the row stays the last item (drags, drops and the tooltip are the row's).
            if (entry.added)
            {
                const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                const float x = min.x + ImGui::GetTreeNodeToLabelSpacing() + ImGui::CalcTextSize(entry.name.c_str()).x + 6.f * m_scale;
                ImGui::GetWindowDrawList()->AddText(ImVec2(x, min.y + (max.y - min.y - ImGui::GetFontSize()) * 0.5f),
                    ImGui::GetColorU32(ImGuiCol_TextDisabled), "+");
            }
        }
        ImGui::PopStyleColor();   // the text colour
        if (selected)
            ImGui::PopStyleColor(2);

        // Drag rows onto a row to hang them under it, or between rows to put them there. Several
        // selected move together.
        if (ImGui::BeginDragDropSource())
        {
            ImGui::SetDragDropPayload(kInstancePayload, entry.id.data(), entry.id.size());
            if (selected && m_scene->Selection().size() > 1)
                ImGui::Text("%zu instances", m_scene->Selection().size());
            else
                ImGui::TextUnformatted(entry.name.c_str());
            ImGui::EndDragDropSource();
        }
        HierarchyRowDrop(entry);
        m_hierarchyRowsBottom = std::max(m_hierarchyRowsBottom, ImGui::GetItemRectMax().y);
        // The Explorer's ping, here: a highlight that fades over a second and a half (the author,
        // 2026-11-26: "when I click on an object field in the inspector, could you have it highlight
        // the object in the hierarchy briefly ... this helps to track where the object came from").
        if (const float ping = entry.id == m_hierarchyPing ? 1.f - float(ImGui::GetTime() - m_hierarchyPingTime) / 1.5f : 0.f; ping > 0.f)
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                ImGui::GetColorU32(ImVec4(1.f, 0.85f, 0.3f, ping)), 3.f * m_scale, 0, 2.f * m_scale);
        // Changes something of its prefab: the Inspector's blue bar, at the row's left edge.
        if (entry.overridden)
        {
            const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
            const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x * 0.5f;
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(left, min.y), ImVec2(left + 3.f * m_scale, max.y), kEditorAccent);
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
            FrameSelection();   // double-click frames it, as in Unity
        // Right-click: select it (if it isn't already), then the menu, as in Unity.
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
        {
            if (!selected)
                SelectFromList(entry.id, false, false);
            ImGui::OpenPopup("instance");
        }
        HierarchyRowMenu(entry, selected);
        // Its ID on hover (instances of one prefab share a name; the Console and the file use IDs).
        if (m_renamingInstance != entry.id)
            ImGui::SetItemTooltip(entry.part ? "Part %s of its prefab (move, override or switch it off; it can't be deleted here)"
                                             : "Instance %s", entry.id.c_str());
        ImGui::Unindent(indent);
        if (i == scrollTo)
            ImGui::SetScrollHereY(0.5f);
        ImGui::PopID();
    }

    void Editor::HierarchyRowDrop(const HierarchyEntry& entry)
    {
        if (!ImGui::BeginDragDropTarget())
            return;
        // Where on the row: its top or bottom quarter puts them before or after it (as its
        // siblings); the middle hangs them under it. Parts of a prefab and the grouped view take
        // only "under".
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float y = ImGui::GetMousePos().y, h = max.y - min.y;
        const bool edgesOk = !entry.part && !m_prefs.groupByPrefab && m_appliedFilter.empty();
        const int zone = !edgesOk ? 0 : y < min.y + h * 0.25f ? -1 : y > max.y - h * 0.25f ? 1 : 0;
        const ImGuiDragDropFlags flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
        // The import's preview: nothing goes inside a draft (a prefab, or a material's sphere): it would become
        // part of that prefab (2026-11-22: "do not allow dragging and dropping prefabs or materials into
        // each other in the hierarchy"). Before and after it, as its sibling, is fine.
        if (zone == 0 && IsImportDraftLine(entry.id))
        {
            if (ImGui::GetDragDropPayload())
                ImGui::SetTooltip("Nothing goes inside an import's draft (it would become part of that prefab).");
            ImGui::EndDragDropTarget();
            return;
        }
        auto highlight = [&]() {
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (zone == 0)
                draw->AddRect(min, max, kEditorAccent, 2.f * m_scale, 1.5f * m_scale);
            else
            {
                const float at = zone < 0 ? min.y : max.y;
                draw->AddLine(ImVec2(min.x, at), ImVec2(max.x, at), kEditorAccent, 2.f * m_scale);
            }
        };
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kInstancePayload, flags))
        {
            highlight();
            if (payload->IsDelivery())
            {
                const std::string dragged(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                std::vector<std::string> moving = { dragged };
                if (m_scene->IsSelected(dragged))
                    moving = m_scene->Selection();
                if (zone == 0)
                    MoveInstances(std::move(moving), entry.id);
                else
                    MoveInstances(std::move(moving), entry.parent, entry.id, zone > 0);
            }
        }
        // A prefab from the Explorer dropped on a row: placed under it, at its pivot.
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload, flags))
        {
            ImGui::GetWindowDrawList()->AddRect(min, max, kEditorAccent, 2.f * m_scale, 1.5f * m_scale);
            if (payload->IsDelivery())
            {
                const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
                if (record && record->type == AssetType::Prefab)
                    PlacePrefabUnder(record->guid, entry.id);
                else
                    DropAsset(path);   // the usual explanation for anything else
                ImGui::SetWindowFocus();   // (the Hierarchy takes the keys: Delete deletes what was placed)
            }
        }
        ImGui::EndDragDropTarget();
    }

    void Editor::HierarchyRowMenu(const HierarchyEntry& entry, bool selected)
    {
        (void)selected;
        if (!ImGui::BeginPopup("instance"))
            return;
        if (ImGui::MenuItem("Copy", RAY_CTRL "+C", false, !entry.part))
            CopySelection();
        if (ImGui::MenuItem("Paste", RAY_CTRL "+V", false, !m_instanceClipboard.empty()))
            PasteInstances();
        if (ImGui::MenuItem("Duplicate", RAY_CTRL "+D", false, !entry.part))
            DuplicateSelection();
        if (ImGui::MenuItem("Rename", "F2", false, !IsPrefabRoot(entry.id)))
            StartRenameInstance(entry.id);
        if (ImGui::MenuItem("Delete", RAY_DELETE_KEY, false, !entry.part))
            DeleteSelection();
        ImGui::Separator();
        // Open Prefab (Unity's "Open"): the instance's prefab, or the nested prefab this part is.
        Guid openable;
        if (const flecs::entity entity = m_scene->Document().Find(entry.id); entity && !IsPrefabRoot(entry.id))
        {
            if (SceneDocument::IsPart(entity))
            {
                if (const PrefabInfo* info = entity.target(flecs::IsA) ? entity.target(flecs::IsA).try_get<PrefabInfo>() : nullptr)
                    openable = info->nestedPrefab;
            }
            else
                openable = entity.get<InstanceInfo>().prefab;
        }
        if (!openable.IsNull() && BuiltinPrefabName(openable).empty() && ImGui::MenuItem("Open Prefab"))
            OpenPrefab(openable);
        // A prefab instance's own (not a part's): its changes made the prefab's, dropped, or unpacked.
        if (const flecs::entity entity = m_scene->Document().Find(entry.id); entity && !SceneDocument::IsPart(entity)
            && !IsPrefabRoot(entry.id) && entity.has<InstanceInfo>() && BuiltinPrefabName(entity.get<InstanceInfo>().prefab).empty()
            && !entity.has<PrefabMissing>())
        {
            const bool changed = !m_scene->Document().GetEdits(entity).Empty();
            if (ImGui::MenuItem("Apply Overrides to Prefab", nullptr, false, changed || !m_scene->Document().Descendants(entity).empty()))
                ApplyPrefabOverrides(entry.id);
            ImGui::SetItemTooltip("Make this instance's changes (and what's placed inside it) its prefab's, for every instance of it "
                                  "in every scene. Its place and name stay its own.");
            if (ImGui::MenuItem("Revert All Overrides", nullptr, false, changed))
                RevertPrefabOverrides(entry.id);
            if (ImGui::MenuItem("Unpack Prefab"))
                UnpackPrefab(entry.id);
            ImGui::SetItemTooltip("Turn this instance into plain objects (an Empty with its components, its objects under it) that "
                                  "no longer follow the prefab. Prefabs inside it stay prefabs.");
        }
        if (ImGui::BeginMenu("Create"))
        {
            DrawCreateItems();
            ImGui::EndMenu();
        }
        ImGui::EndPopup();
    }

    void Editor::StartRenameInstance(const std::string& address)
    {
        const flecs::entity entity = m_scene ? m_scene->Document().Find(address) : flecs::entity();
        if (!entity)
            return;
        m_renamingInstance = address;
        std::snprintf(m_instanceRename, sizeof(m_instanceRename), "%s", SceneDocument::NameOf(entity).c_str());
        m_instanceRenameFocus = true;
        RevealInHierarchy(address);
        m_scrollHierarchyToActive = true;
    }

    void Editor::CreateEmptyGroup()
    {
        // As Unity's Create Empty: at the world's origin, at the top level, selected, its name ready
        // to type. "Empty", numbered when taken (the built-in Group prefab, shown as Empty).
        if (!m_scene)
            return;
        // In prefab mode: inside the prefab (an empty child once baked).
        auto command = std::make_unique<PlaceInstanceCommand>(BuiltinPrefabGuid(kGroupPrefab), SceneDocument::Placement{},
            "Create Empty", InPrefabMode() ? m_prefabStage->PreviewId() : "", UniqueInstanceName(m_scene->Document(), kGroupDisplayName));
        const PlaceInstanceCommand* placed = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before)
        {
            m_scrollHierarchyToActive = true;
            std::string placedId = placed->PlacedId();
            if (InPrefabMode())
            {
                BakePrefabEdits(true);   // now a child of the prefab, under its own ID
                placedId = m_prefabStage->PreviewId() + "/" + placedId;
            }
            StartRenameInstance(placedId);
        }
    }

    void Editor::DrawCreateItems()
    {
        if (ImGui::MenuItem("Empty", RAY_CTRL "+Shift+N"))
            CreateEmptyGroup();
        ImGui::Separator();
        // The engine's cube and sphere on an Empty (2026-11-13, "a Create-cube and create-sphere in
        // the create menu that creates empties (players can make a prefab if they want)").
        if (ImGui::MenuItem("Cube"))
            CreatePlainObject(CubeObject(StandardMaterial()));
        ImGui::SetItemTooltip("An Empty with the engine's 1 m cube (its pivot on a corner), M_Standard on it, and a Box Collider.");
        if (ImGui::MenuItem("Sphere"))
            CreatePlainObject(SphereObject(StandardMaterial()));
        ImGui::SetItemTooltip("An Empty with the engine's 1 m sphere (its pivot at its bottom), M_Standard on it, and a Sphere Collider.");
        if (ImGui::MenuItem("Material Preview"))
            CreatePlainObject(MaterialPreviewObject(StandardMaterial()));
        ImGui::SetItemTooltip("The sphere with a Material Preview: selected, the Inspector shows its material itself (shader, textures, "
                              "settings) to change there. For a scene of materials side by side.");
        if (ImGui::MenuItem("Plane"))
            CreatePlainObject(PlaneObject(StandardMaterial()));
        ImGui::SetItemTooltip("An Empty with the engine's plane: 10 m square, flat and facing up, its pivot at its centre (from below, its "
                              "underside shows, as every surface's does), M_Standard on it, and a thin Box Collider just under its surface.");
        ImGui::Separator();
        if (ImGui::MenuItem("Directional Light"))
            CreateObject("DirectionalLight", "Directional Light");
        if (ImGui::MenuItem("Point Light"))
            CreateObject("PointLight", "Point Light");
        if (ImGui::MenuItem("Spot Light"))
            CreateObject("SpotLight", "Spot Light");
        ImGui::Separator();
        if (ImGui::MenuItem("Camera"))
        {
            // (2026-10-27.) Where the Scene view's camera is, looking the same way: what you
            // see is what it sees, give or take its Field of View.
            const EditorCamera& view = m_viewer.Camera();
            SceneDocument::Placement placement;
            placement.position = view.Position();
            placement.rotationDegrees = CameraRotationDegrees(view.Forward());
            CreateObject("Camera", "Camera", placement);
        }
        if (ImGui::MenuItem("Camera Path"))
            NewCameraPath();
        ImGui::SetItemTooltip("A path for the camera, to film the scene (View > Camera Path opens with it): its first key is where the Scene view is.");
        // (Sound S3c; 2026-11-17: "add-> sound source to the hierarchy menu".)
        if (ImGui::MenuItem("Sound Source"))
            CreateObject("SoundSource", "Sound Source");
        ImGui::SetItemTooltip("An Empty with a Sound Source: pick its Sound in the Inspector (drag one from the Explorer). It plays "
                              "from where it is while the game runs, louder near and quieter far; its Near and Far show as two "
                              "blue spheres when it's selected.");
        ImGui::Separator();
        if (ImGui::MenuItem("Water"))
            CreateObject("Water", "Water");
        if (ImGui::MenuItem("Particle Emitter"))
            CreateObject("ParticleEmitter", "Particle Emitter");
        if (ImGui::MenuItem("Decal"))
        {
            // (Decals D1.) The project's M_Decal on it when it has one (a new project does), so it shows at once.
            const AssetDatabase* assets = m_viewer.Assets();
            const AssetRecord* material = assets ? assets->FindByPath("Materials/M_Decal.material") : nullptr;
            CreatePlainObject(DecalObject(material ? material->guid : Guid()));
        }
        ImGui::SetItemTooltip("An Empty with a Decal: a box that puts its material on the surfaces inside it (dirt, grime, a "
                              "stain, a mark), along the way it faces. Move it so a surface is inside the box. With the project's "
                              "M_Decal on it if there is one; otherwise pick a material on a Decal shader in its Inspector.");
        if (ImGui::MenuItem("Volume"))
        {
            // A room's worth, standing on the ground (its box is round its middle): 4 m across and 2 m high.
            SceneDocument::Placement placement;
            placement.position = donut::math::float3(0.f, 1.f, 0.f);
            placement.scale = donut::math::float3(4.f, 2.f, 4.f);
            CreatePlainObject(VolumeObject(), placement);
        }
        ImGui::SetItemTooltip("An Empty with a Volume: a box of mist, smoke or glow, as big as the object is scaled, filled by its Shader "
                              "(the engine's Mist to start with). Its box shows in the Scene view: click its edge to select it.");
        if (ImGui::MenuItem("Terrain"))
        {
            // Its position is its corner: placed so the new terrain is centred on the origin (2026-11-20).
            SceneDocument::Placement placement;
            placement.position = donut::math::float3(-Terrain{}.width * 0.5f, 0.f, -Terrain{}.length * 0.5f);
            CreateObject("Terrain", "Terrain", placement);
        }
        ImGui::SetItemTooltip("An Empty with a Terrain, 1 km on a side, centred on the world's origin (its position is its corner, "
                              "so it starts at -500, 0, -500).");
        if (ImGui::MenuItem("Atmosphere"))
            CreatePlainObject(AtmosphereObject());
        ImGui::SetItemTooltip("The scene's air on an Empty, as a new project's scene has it: the Sky, Clouds, Fog and Wind, at their "
                              "defaults.");
        if (ImGui::MenuItem("Post Processing"))
            CreatePlainObject(PostProcessingObject());
        ImGui::SetItemTooltip("How the camera sees the scene, on an Empty, as a new project's scene has it: Exposure, Tone Mapping "
                              "and Bloom at their defaults; add the other post effects to it (Add Component > Post Processing).");
        ImGui::Separator();
        DrawUiCreateItems();
        DrawCodeTemplateItems();
    }

    Guid Editor::StandardMaterial() const
    {
        const AssetDatabase* assets = m_viewer.Assets();
        const AssetRecord* standard = assets ? assets->FindByPath("Materials/M_Standard.material") : nullptr;
        return standard ? standard->guid : Guid();
    }

    void Editor::CreatePlainObject(PrefabFileData object, const SceneDocument::Placement& placement)
    {
        // As Create > Directional Light: an Empty at the origin (or inside the prefab being edited), its
        // components added, one undo step.
        if (!m_scene || object.entities.empty() || RefuseWhilePlaying("Can't create objects"))
            return;
        const std::string name = UniqueInstanceName(m_scene->Document(), object.entities.front().name);
        auto command = std::make_unique<CreateObjectsCommand>(BuiltinPrefabGuid(kGroupPrefab), std::move(object), name,
            InPrefabMode() ? m_prefabStage->PreviewId() : "", placement);
        const CreateObjectsCommand* created = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before)
        {
            m_scrollHierarchyToActive = true;
            std::string placedId = created->PlacedId();
            if (InPrefabMode())
            {
                BakePrefabEdits(true);
                placedId = m_prefabStage->PreviewId() + "/" + placedId;
            }
            RevealInHierarchy(placedId);
        }
    }

    void Editor::CreateObject(const std::string& componentType, const std::string& name, const SceneDocument::Placement& placement)
    {
        // As Create Empty Group, with the component added (one undo step), as Unity's GameObject
        // menu makes a light or a terrain: a scene line of its own, not a prefab file.
        if (!m_scene)
            return;
        auto command = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), componentType,
            UniqueInstanceName(m_scene->Document(), name), InPrefabMode() ? m_prefabStage->PreviewId() : "", placement);
        const CreateObjectCommand* created = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before)
        {
            m_scrollHierarchyToActive = true;
            std::string placedId = created->PlacedId();
            if (InPrefabMode())
            {
                BakePrefabEdits(true);
                placedId = m_prefabStage->PreviewId() + "/" + placedId;
            }
            RevealInHierarchy(placedId);
        }
    }

    void Editor::CreateSocket(const std::string& bone)
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        // Named after the bone without its rig's prefix ("mixamorig:RightHand": "RightHand Socket").
        const size_t cut = bone.find_last_of(":|");
        const std::string name = (cut == std::string::npos ? bone : bone.substr(cut + 1)) + " Socket";
        auto command = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "Socket",
            UniqueInstanceName(m_scene->Document(), name), m_scene->Selection().back());
        Json::Value fields(Json::objectValue);
        fields["bone"] = bone;
        command->SetFields(fields);
        const CreateObjectCommand* created = command.get();
        const std::string parent = m_scene->Selection().back();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before)
        {
            if (InPrefabMode())
                BakePrefabEdits(true);
            m_expanded.insert(parent);
            m_hierarchyDirty = true;
            m_scrollHierarchyToActive = true;
            RevealInHierarchy(created->PlacedId());
        }
    }

    void Editor::DrawAddSocket(const std::vector<std::string>& bones)
    {
        const float width = std::min(ImGui::GetContentRegionAvail().x, 220.f * m_scale);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * 0.5f);
        if (ImGui::Button("Add Socket...", ImVec2(width, 0.f)))
        {
            m_pickerFilter[0] = 0;
            ImGui::OpenPopup("addSocket");
        }
        ImGui::SetItemTooltip("An Empty under this object that follows one of its bones (a Socket): pick the bone. Move it to "
                              "set the grip, and put a sword, a torch or a hat under it.");
        if (!ImGui::BeginPopup("addSocket"))
            return;
        ImGui::SetNextItemWidth(260.f * m_scale);
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##search", "Search bones", m_pickerFilter, sizeof(m_pickerFilter));
        ImGui::BeginChild("bones", ImVec2(260.f * m_scale, 260.f * m_scale));
        for (const std::string& bone : bones)
            if (ContainsIgnoringCase(bone, m_pickerFilter) && ImGui::Selectable(bone.c_str()))
            {
                CreateSocket(bone);
                ImGui::CloseCurrentPopup();
            }
        ImGui::EndChild();
        ImGui::EndPopup();
    }

    void Editor::PlacePrefabUnder(const Guid& prefab, const std::string& parent)
    {
        if (!m_scene || !m_scene->Document().Prefab(prefab))
            return;
        Execute(std::make_unique<PlaceInstanceCommand>(prefab, SceneDocument::Placement{},
            "Place " + m_scene->Document().PrefabName(prefab), parent));
        m_expanded.insert(parent);
        m_hierarchyDirty = true;
        m_scrollHierarchyToActive = true;
    }

    void Editor::MoveInstances(std::vector<std::string> ids, const std::string& parent, const std::string& sibling, bool after)
    {
        if (!m_scene || ids.empty())
            return;
        if (!sibling.empty() && std::find(ids.begin(), ids.end(), sibling) != ids.end())
            return;   // dropped next to itself
        if (InPrefabMode())
        {
            // Inside the prefab: onto a row, or beside one (into what it hangs under).
            std::string target = parent;
            if (!sibling.empty())
                if (const flecs::entity row = m_scene->Document().Find(sibling))
                    if (const flecs::entity above = SceneWorld::ParentOf(row))
                        target = m_scene->Document().AddressOf(above);
            (void)PrefabModeMove(ids, target);   // says why in the Console when refused
            return;
        }
        auto command = std::make_unique<ParentInstancesCommand>(std::move(ids), parent, sibling, after);
        std::string refused;
        command->ReportTo(&refused);
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        const bool moved = m_history.UndoCount() > before;
        if (!refused.empty())
            log::warning("%s: %s.", moved ? "Some weren't moved" : "Not moved", refused.c_str());
        if (moved)
        {
            if (!parent.empty())
                m_expanded.insert(parent);
            m_hierarchyDirty = true;
        }
    }

    void Editor::DeleteSelection()
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        if (InPrefabMode() && PrefabModeDelete())
            return;   // the prefab's own entities: an edit of the prefab
        // Parts of a prefab (a wall's torch) can't be deleted on an instance, as in Unity.
        size_t parts = 0;
        for (const std::string& id : m_scene->Selection())
            if (const flecs::entity entity = m_scene->Document().Find(id); entity && SceneDocument::IsPart(entity))
                ++parts;
        if (parts > 0)
            log::warning("%zu selected part(s) of a prefab were left alone: they can't be deleted from an instance. Switch them "
                         "off instead (" RAY_ALT "+Shift+A), or remove them from the prefab.", parts);
        // The import's preview: its drafts stay (and what holds them, Prefabs and Materials): gone from the preview, one
        // would still be kept at Finish with no way to see it (2026-11-22: "you can however delete the prefabs from
        // the hierarchy which is a problem"). Leaving one out is Keep at Finish, under Selected.
        std::vector<std::string> deleting;
        size_t drafts = 0;
        for (const std::string& id : m_scene->Selection())
        {
            bool holdsDraft = IsImportDraftLine(id);
            if (const flecs::entity entity = m_scene->Document().Find(id); entity && !holdsDraft)
                for (const flecs::entity& below : m_scene->Document().Descendants(entity))
                    holdsDraft = holdsDraft || IsImportDraftLine(m_scene->Document().AddressOf(below));
            if (holdsDraft)
                ++drafts;
            else
                deleting.push_back(id);
        }
        if (drafts > 0)
        {
            m_draftDeleteNotice = true;
            if (deleting.empty())
                return;
        }
        Execute(std::make_unique<DeleteInstancesCommand>(deleting));
    }

    void Editor::DuplicateSelection()
    {
        if (InPrefabMode() && m_scene && !m_scene->Selection().empty() && PrefabModeDuplicate())
            return;
        if (m_scene && !m_scene->Selection().empty())
        {
            Execute(std::make_unique<DuplicateInstancesCommand>(m_scene->Selection()));
            m_scrollHierarchyToActive = true;
        }
    }

    void Editor::ToggleActive()
    {
        const flecs::entity active = m_scene ? m_scene->ActiveInstance() : flecs::entity();
        if (active)
            Execute(std::make_unique<SetActiveCommand>(m_scene->Selection(), !SceneDocument::IsActive(active)));
    }

    void Editor::CopySelection()
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        // Each copied instance with what hangs under it (parents first); a selected part is skipped,
        // and so is an instance already copied with its parent.
        m_instanceClipboard.clear();
        std::unordered_set<std::string> taken;
        const SceneDocument& document = m_scene->Document();
        for (const std::string& id : m_scene->Selection())
        {
            const flecs::entity instance = document.FindInstance(id);
            if (!instance || taken.count(id))
                continue;
            std::vector<flecs::entity> lines = { instance };
            for (flecs::entity below : document.Descendants(instance))
                lines.push_back(below);
            for (flecs::entity line : lines)
                if (taken.insert(line.get<InstanceInfo>().id).second)
                    m_instanceClipboard.push_back(document.TakeSnapshot(line));
        }
        // A selected instance inside another selected one was copied before its parent: copied
        // again, after it, so parents still come first.
        std::stable_sort(m_instanceClipboard.begin(), m_instanceClipboard.end(),
            [&](const SceneDocument::Snapshot& a, const SceneDocument::Snapshot& b) {
                auto depth = [&](const SceneDocument::Snapshot& s) {
                    int d = 0;
                    for (flecs::entity e = document.FindInstance(s.data.id); e && !document.ParentAddress(e).empty(); ++d)
                        e = SceneDocument::OwnerOf(document.Find(document.ParentAddress(e)));
                    return d;
                };
                return depth(a) < depth(b);
            });
    }

    void Editor::PasteInstances()
    {
        if (!m_scene || m_instanceClipboard.empty())
            return;
        Execute(std::make_unique<DuplicateInstancesCommand>(m_instanceClipboard));
        m_scrollHierarchyToActive = true;
    }

    void Editor::SelectAll(bool matchingSearch)
    {
        if (!m_scene)
            return;
        std::vector<std::string> ids;
        if (matchingSearch && !m_appliedFilter.empty())
            ids = VisibleInstanceIds(BuildHierarchyRows(m_entries, m_appliedFilter, {}), m_entries);   // closed groups too
        else
            for (flecs::entity instance : m_scene->Document().InstancesInOrder())
                ids.push_back(instance.get<InstanceInfo>().id);
        Execute(std::make_unique<SelectCommand>(std::move(ids)));
    }

    void Editor::StepHierarchySelection(int step, bool extend)
    {
        const std::vector<std::string> rows = VisibleInstanceIds(m_hierarchy, m_entries);
        const std::string current = m_scene->Selection().empty() ? std::string() : m_scene->Selection().back();
        const std::string next = StepThrough(rows, current, step);
        if (next.empty() || (next == current && m_scene->Selection().size() == 1))
            return;
        if (extend)
            Execute(std::make_unique<SelectCommand>(ClickSelection(m_scene->Selection(), rows, m_rangeAnchor, next, false, true)));
        else
        {
            m_rangeAnchor = next;
            Execute(std::make_unique<SelectCommand>(std::vector<std::string>{ next }));
        }
        m_scrollHierarchyToActive = true;
    }

    void Editor::SelectFromList(const std::string& id, bool toggle, bool range)
    {
        // Ranges run over the rows shown: closed groups and search misses aren't part of them.
        Execute(std::make_unique<SelectCommand>(ClickSelection(m_scene->Selection(),
            range ? VisibleInstanceIds(m_hierarchy, m_entries) : std::vector<std::string>(), m_rangeAnchor, id, toggle, range)));
    }

    // ---- Inspector ------------------------------------------------------------------------------

    void Editor::DrawInspector()
    {
        const bool visible = ImGui::Begin("Inspector", nullptr, kPanelFlags);
        KeepReachable();
        if (!visible)
        {
            ImGui::End();
            return;
        }
        // While playing, the Inspector changes the running game only (2026-11-25): an object's
        // Transform and the fields the game's own code could change. The rest is greyed out until Stop
        // (assets, names, prefabs, adding and removing components: the scene's, not the game's).
        ImGui::BeginDisabled(m_playing);
        const bool assetShown = DrawAssetInspector();
        if (assetShown && m_inspectedAssetPath.find(':') == std::string::npos)   // (not an engine shader or a Code file)
            DrawLicenseSection(m_inspectedAssetPath);
        ImGui::EndDisabled();
        if (assetShown)
        {
            ImGui::End();
            return;
        }
        const flecs::entity instance = m_scene ? m_scene->ActiveInstance() : flecs::entity();
        if (!instance)
        {
            ImGui::TextDisabled(m_scene ? "Nothing selected." : "No scene open (see the Console).");
            ImGui::End();
            return;
        }
        SceneDocument& document = m_scene->Document();
        const std::vector<std::string>& selection = m_scene->Selection();
        const bool several = selection.size() > 1;
        const std::string id = selection.back();   // copied: commands can move the entity
        GameRuntime* const live = m_playing ? m_viewer.Runtime() : nullptr;
        bool locked = false;
        auto lock = [&](bool on) {
            if (on != locked)
                on ? ImGui::BeginDisabled() : ImGui::EndDisabled();
            locked = on;
        };
        const bool part = SceneDocument::IsPart(instance);
        const Guid prefabGuid = SceneDocument::OwnerOf(instance).get<InstanceInfo>().prefab;

        // What the selection shows, worked out again only when it could have changed: the selection,
        // instances added or removed, overrides or prefabs edited (the world's structure), or moves.
        // With 100,000 selected, that keeps the Inspector cheap while nothing changes.
        const uint64_t key[] = { m_scene->SelectionVersion(), document.StructureVersion(), m_scene->World().StructureVersion(),
            document.LookVersion(), document.ValuesVersion() };
        // A click anywhere else in the Inspector (or another selection) unselects the asset field
        // clicked last (the click on the field itself selects it again when released, below).
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            m_selectedAssetField.clear();
        if (!std::equal(std::begin(key), std::end(key), m_inspectedKey))
        {
            std::copy(std::begin(key), std::end(key), m_inspectedKey);
            std::vector<flecs::entity> instances;
            instances.reserve(selection.size());
            std::unordered_set<Guid> prefabs;
            size_t active = 0;
            for (const std::string& selected : selection)
                if (const flecs::entity other = document.Find(selected))
                {
                    instances.push_back(other);
                    prefabs.insert(SceneDocument::OwnerOf(other).get<InstanceInfo>().prefab);
                    active += SceneDocument::IsActive(other) ? 1 : 0;
                }
            m_inspectedActive = active == 0 ? 0 : active == instances.size() ? 2 : 1;
            m_inspected = InspectInstances(instances, [&](const Guid& mesh) { return m_viewer.MeshSlotNames(mesh); },
                [&](const std::string& type, const Guid& shader) { return m_viewer.ShaderSettingsOf(type, shader); });
            MarkMeshFields(m_inspected.components, [&](const Guid& mesh) { return m_viewer.MeshSkinned(mesh); });
            m_inspectedPrefabs = prefabs.size();
        }
        auto placementOf = [&](flecs::entity entity) { return live ? live->LivePlacement(entity) : document.GetPlacement(entity); };
        if (live)
        {
            // Playing: what the running game has now, read every frame (the game changes it without the
            // scene knowing). The active object's values; with several selected, which fields differ is
            // as the scene has it, and of placements, among the first few hundred.
            for (ComponentView& component : m_inspected.components)
                for (FieldView& field : component.fields)
                    if (!field.mixed && GameRuntime::CanEditField(component.type, field.name))
                        (void)live->LiveField(instance, component.type, field.name, field.value);   // (none: the scene's stays)
            m_placementSummary = {};
            m_placementSummary.shown = placementOf(instance);
            for (size_t i = 0; i < selection.size() && i < 256; ++i)
                if (const flecs::entity other = document.Find(selection[i]); other && other != instance)
                {
                    SceneDocument::Placement placement = placementOf(other);
                    for (int row = 0; row < 3; ++row)
                        for (int axis = 0; axis < 3; ++axis)
                            if (PlacementValue(placement, row, axis) != PlacementValue(m_placementSummary.shown, row, axis))
                                m_placementSummary.mixed[row][axis] = true;
                }
            m_placementKey[0] = ~uint64_t(0);   // (the scene's again after Stop)
        }
        else if (m_placementKey[0] != m_scene->SelectionVersion() || m_placementKey[1] != m_scene->World().RenderVersion()
            || m_placementKey[2] != document.StructureVersion())
        {
            // During a gizmo drag only the shown values change (the selection moves together, so
            // which numbers differ between them stays): the full check of every selected instance
            // (82 ms for 100,000 on the test machine, every frame) waits for the drag to end.
            const bool onlyMoved = m_gizmoDragging && m_placementKey[0] == m_scene->SelectionVersion()
                && m_placementKey[2] == document.StructureVersion() && m_placementSummaryFresh;
            m_placementKey[0] = m_scene->SelectionVersion();
            m_placementKey[1] = m_scene->World().RenderVersion();
            m_placementKey[2] = document.StructureVersion();
            if (onlyMoved)
                RefreshShownPlacement(m_placementSummary, document, id);
            else
                m_placementSummary = SummarizePlacements(document, selection, id);
            m_placementSummaryFresh = !m_gizmoDragging;
        }

        // Placements onto the scene (one undo step), or while playing onto the running game's objects.
        auto place = [&](std::vector<SetPlacementCommand::Change> changes, uint64_t gesture, const char* verb) {
            if (changes.empty())
                return;
            if (!live)
                return Execute(std::make_unique<SetPlacementCommand>(std::move(changes), gesture, verb));
            for (const SetPlacementCommand::Change& change : changes)
                if (const flecs::entity entity = document.Find(change.id))
                    live->EditPlacement(entity, change.after);
        };
        lock(m_playing);
        // The instance (or the selection): Unity's active checkbox and its name (editable), then its
        // prefab (or, for a part, which prefab it belongs to).
        {
            bool on = m_inspectedActive != 0;
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, m_inspectedActive == 1);   // some on, some off
            if (ImGui::Checkbox("##active", &on))
                Execute(std::make_unique<SetActiveCommand>(selection, m_inspectedActive == 1 ? true : on));
            ImGui::PopItemFlag();
            ImGui::SetItemTooltip("Active: drawn in the scene (" RAY_ALT "+Shift+A switches it)");
            ImGui::SameLine();
        }
        const bool stageRoot = !several && IsPrefabRoot(id);
        if (stageRoot)
        {
            // Prefab mode's root is the prefab itself: its name is its file's, and where it sits is
            // each instance's own.
            if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
                ImGui::PushFont(bold, bold->LegacySize * 1.15f);
            else
                ImGui::PushFont(nullptr, 0.f);
            ImGui::TextUnformatted(SceneDocument::NameOf(instance).c_str());
            ImGui::PopFont();
            ImGui::SetItemTooltip("A prefab's name is its file's: rename it in the Explorer.");
            ImGui::TextDisabled("Editing %s", m_prefabStage->Path().c_str());
        }
        else
        {
            DrawNameField(instance, several);
            if (part && !several)
                DrawPartField(instance);
            else
                DrawPrefabField(prefabGuid, several && m_inspectedPrefabs > 1);
        }

        // Transform: its own placement, relative to what it hangs under (every instance has one;
        // not a prefab value; on a part, moving it is an override). With several selected, a number
        // they don't share shows "-"; setting it sets it on all, and each keeps its other numbers.
        // On parts (a wall's torch), a placement that differs from the prefab's is an override,
        // marked like any other (2026-10-12): which of position, rotation, scale any
        // selected part overrides, and its prefab placement for the tooltip and Revert.
        static const char* kPlacementFields[3] = { "position", "rotation", "scale" };
        bool placementOverridden[3] = { false, false, false };
        SceneDocument::Placement prefabPlacement;
        if (part)
        {
            if (const PrefabInfo* node = instance.target(flecs::IsA).try_get<PrefabInfo>())
                prefabPlacement = { node->position, node->rotationDegrees, node->scale };
            for (const std::string& selected : selection)
            {
                const flecs::entity entity = document.Find(selected);
                if (!entity || !SceneDocument::IsPart(entity))
                    continue;
                if (const InstanceDetails* details = SceneDocument::OwnerOf(entity).try_get<InstanceDetails>())
                    if (const auto own = details->overrides.find(SceneDocument::PartKey(entity)); own != details->overrides.end())
                        for (int i = 0; i < 3; ++i)
                            placementOverridden[i] = placementOverridden[i] || own->second.isMember(kPlacementFields[i]);
            }
        }
        // Back to the prefab's placement on every selected part: one field (0 to 2), or all (-1).
        auto revertPlacement = [&](int which) {
            std::vector<SetPlacementCommand::Change> changes;
            for (const std::string& selected : selection)
            {
                const flecs::entity entity = document.Find(selected);
                if (!entity || !SceneDocument::IsPart(entity))
                    continue;
                const PrefabInfo& node = entity.target(flecs::IsA).get<PrefabInfo>();
                const SceneDocument::Placement before = placementOf(entity);
                SceneDocument::Placement after = before;
                if (which < 0 || which == 0)
                    after.position = node.position;
                if (which < 0 || which == 1)
                    after.rotationDegrees = node.rotationDegrees;
                if (which < 0 || which == 2)
                    after.scale = node.scale;
                if (!(after == before))
                    changes.push_back({ selected, before, after });
            }
            place(std::move(changes), ++m_gesture, "Revert");
        };
        const bool transformOverridden = !InPrefabMode() && (placementOverridden[0] || placementOverridden[1] || placementOverridden[2]);
        if (InPrefabMode())
            for (bool& overridden : placementOverridden)
                overridden = false;   // in prefab mode a part's placement is the prefab's own value
        // (Not on a game UI element or Screen: its Rect places it, and its 3D placement means nothing. U1.)
        const bool uiElement = instance.has<UiRect>() || instance.has<Screen>();
        // Where a UI object is arranged, one click away (2026-11-09: "the inspector should get the
        // show UI button so it isnt hard to find").
        if (uiElement)
        {
            if (ImGui::Button(m_uiView ? "Back to the Scene (U)" : "Arrange in the UI View (U)", ImVec2(-FLT_MIN, 0.f)))
                SetUiView(!m_uiView);
            ImGui::SetItemTooltip("The UI view shows the Screens laid out for a screen shape: click, drag and resize elements there.");
        }
        // A Camera's, likewise at the top (2026-11-09: "move these camera buttons to top to match the UI
        // button"): the Scene view through it (2026-11-03, View > Camera > Look Through Camera, 6), and Align
        // with View.
        if (const GameCamera* camera = instance.try_get<GameCamera>(); camera && camera->present && m_scene->Selection().size() == 1)
        {
            const bool through = m_viewer.CameraView() == instance.id();
            const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
            ImGui::BeginDisabled(m_playing);
            if (ImGui::Button(through ? "Stop Looking Through (6)" : "Look Through (6)", ImVec2(half, 0.f)))
                ToggleCameraView();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("The Scene view from this Camera, with its Field of View, following it as you edit it: to "
                                  "compose a shot. Moving the view gives it its own camera and lens back.");
            ImGui::SameLine();
            ImGui::BeginDisabled(m_playing || through);
            if (ImGui::Button("Align with View", ImVec2(half, 0.f)))
                AlignWithView();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Moves this Camera to where the Scene view is, looking the way it looks (" RAY_CTRL "+Shift+F). "
                                  RAY_CTRL "+Z undoes it.");
        }
        lock(false);   // (the Transform: the running game's while playing)
        const bool transformOpen = !uiElement
            && widgets::ComponentHeader("Transform", transformOverridden ? widgets::Origin::Overridden : widgets::Origin::Prefab);
        // A placement (one row's, or all three) onto every selected object: one undo step.
        auto pastePlacement = [&](int which, const SceneDocument::Placement& from, const char* verb) {
            std::vector<SetPlacementCommand::Change> changes;
            for (const std::string& selected : selection)
            {
                const flecs::entity entity = document.Find(selected);
                if (!entity)
                    continue;
                const SceneDocument::Placement before = placementOf(entity);
                SceneDocument::Placement after = before;
                if (which < 0 || which == 0)
                    after.position = from.position;
                if (which < 0 || which == 1)
                    after.rotationDegrees = from.rotationDegrees;
                if (which < 0 || which == 2)
                    after.scale = from.scale;
                if (!(after == before))
                    changes.push_back({ selected, before, after });
            }
            place(std::move(changes), ++m_gesture, verb);
        };
        if (!uiElement && ImGui::BeginPopupContextItem("transformMenu"))
        {
            if (part && ImGui::MenuItem("Revert", nullptr, false, transformOverridden))
                revertPlacement(-1);
            // Copy Values, Paste Values, as on every other component (2026-11-25): position,
            // rotation and scale together.
            // (Each row's three numbers the same on every selected object: `mixed` is per number.)
            auto same = [&](int row) { return !m_placementSummary.mixed[row][0] && !m_placementSummary.mixed[row][1] && !m_placementSummary.mixed[row][2]; };
            const bool whole = same(0) && same(1) && same(2);
            if (ImGui::MenuItem("Copy Values", nullptr, false, whole))
                m_placementClipboard = m_placementSummary.shown;
            if (ImGui::MenuItem("Paste Values", nullptr, false, m_placementClipboard.has_value() && !stageRoot))
                pastePlacement(-1, *m_placementClipboard, "Paste Transform Values");
            ImGui::EndPopup();
        }
        if (transformOpen && stageRoot)
            ImGui::TextWrapped("The root's placement is each instance's own: place an instance in a scene to move it.");
        else if (transformOpen && widgets::BeginProperties("transform"))
        {
            static const char* kVerbs[3] = { "Move", "Rotate", "Scale" };
            auto row = [&](const char* label, int which, float speed) {
                widgets::PropertyLabel(label, placementOverridden[which] ? widgets::Origin::Overridden : widgets::Origin::Prefab);
                // What the row is (2026-11-25: "those have no tooltip"); on a part, its prefab's value too.
                static const char* kRowHelp[3] = {
                    "Where it is, in metres: from the object it's under in the Hierarchy, or in the world with none. Y is up.",
                    "How it's turned, in degrees about X, Y and Z, relative to the object it's under.",
                    "Its size along X, Y and Z: 1 is as it was made, 2 twice as big.",
                };
                if (ImGui::IsItemHovered())
                {
                    const float3& v = which == 0 ? prefabPlacement.position : which == 1 ? prefabPlacement.rotationDegrees : prefabPlacement.scale;
                    if (part)
                        ImGui::SetTooltip(placementOverridden[which] ? "%s\nOverridden. Prefab value: %g, %g, %g" : "%s\nPrefab value: %g, %g, %g",
                            kRowHelp[which], v.x, v.y, v.z);
                    else
                        ImGui::SetTooltip("%s", kRowHelp[which]);
                }
                if (ImGui::BeginPopupContextItem(label))
                {
                    if (part && ImGui::MenuItem("Revert to Prefab Value", nullptr, false, placementOverridden[which]))
                        revertPlacement(which);
                    // Copy Value, Paste Value: three numbers, to and from any field of three numbers.
                    const float3& own = which == 0 ? m_placementSummary.shown.position
                        : which == 1 ? m_placementSummary.shown.rotationDegrees : m_placementSummary.shown.scale;
                    // (`mixed` is per number: a row is copied when all three of its numbers are shared. Tested as
                    // `!mixed[which]` at first, an array that is never "false": the item was always greyed.)
                    const bool shared = !m_placementSummary.mixed[which][0] && !m_placementSummary.mixed[which][1] && !m_placementSummary.mixed[which][2];
                    if (ImGui::MenuItem("Copy Value", nullptr, false, shared))
                    {
                        Json::Value three(Json::arrayValue);
                        three.append(own.x);
                        three.append(own.y);
                        three.append(own.z);
                        m_fieldClipboard = FieldClipboard{ FieldKind::Vector, kPlacementFields[which], three };
                    }
                    const bool fits = m_fieldClipboard && m_fieldClipboard->kind == FieldKind::Vector && m_fieldClipboard->value.isArray()
                        && m_fieldClipboard->value.size() == 3;
                    if (ImGui::MenuItem("Paste Value", nullptr, false, fits))
                    {
                        const float3 pasted(m_fieldClipboard->value[0].asFloat(), m_fieldClipboard->value[1].asFloat(), m_fieldClipboard->value[2].asFloat());
                        SceneDocument::Placement from;
                        from.position = from.rotationDegrees = from.scale = pasted;
                        static const char* kPasted[3] = { "Paste Position", "Paste Rotation", "Paste Scale" };
                        pastePlacement(which, from, kPasted[which]);
                    }
                    ImGui::EndPopup();
                }
                SceneDocument::Placement shown = m_placementSummary.shown;
                float3& value = which == 0 ? shown.position : which == 1 ? shown.rotationDegrees : shown.scale;
                const widgets::FieldState field = widgets::Vector3(label, &value.x, speed, m_placementSummary.mixed[which]);
                if (field.activated)
                    ++m_gesture;   // one drag (or one typed value) is one undo step
                if (field.changed && field.axis >= 0)
                {
                    const float number = PlacementValue(shown, which, field.axis);
                    std::vector<SetPlacementCommand::Change> changes;
                    if (!live)
                        changes = PlacementAxisEdit(document, selection, which, field.axis, number);
                    else
                        for (const std::string& selected : selection)   // (from where the game has each now)
                            if (const flecs::entity entity = document.Find(selected))
                            {
                                const SceneDocument::Placement before = placementOf(entity);
                                SceneDocument::Placement after = before;
                                PlacementValue(after, which, field.axis) = number;
                                if (!(after == before))
                                    changes.push_back({ selected, before, after });
                            }
                    place(std::move(changes), m_gesture, kVerbs[which]);
                }
                if (field.deactivated)
                    m_history.EndGesture();
                if (field.dragging)
                    m_wantCursorLock = true;   // keeps going past the screen's edge
            };
            row("Position", 0, 0.01f);
            row("Rotation", 1, 0.5f);
            row("Scale", 2, 0.01f);
            widgets::EndProperties();
        }
        lock(m_playing);

        // The components, generated from their reflection (scene/ComponentReflection): each field
        // shows the instance's value, marked when it overrides the prefab's. Components the instance
        // adds are marked "+ Added"; those it removes stay listed, greyed, with Restore. With several
        // selected, only the components they all have; edits go to all of them.
        // On Groups (Create > Empty, Water, Terrain, lights) every component is added: that's what a
        // Group is, not a change to a prefab, so it isn't marked "+ Added" (2026-10-18).
        bool plainGroups = !InPrefabMode() && !selection.empty();
        for (const std::string& selected : selection)
        {
            const flecs::entity entity = document.Find(selected);
            plainGroups = plainGroups && entity && !SceneDocument::IsPart(entity) && entity.has<InstanceInfo>()
                && entity.get<InstanceInfo>().prefab == BuiltinPrefabGuid(kGroupPrefab);
        }
        // Each prefab's components fold on their own, folded the first time it's selected (the author,
        // 2026-11-03: "When selecting a prefab in the hierarchy for the first time, in the inspector, its
        // components should be collapsed"); as left after that, while the editor runs. (Transform
        // stays open, as it was.)
        const std::string foldKey = prefabGuid.ToString();
        // (One component besides Transform, a Terrain made with Add, say: open, as there's nothing
        // else to see. 2026-11-03.)
        size_t shownComponents = 0;
        for (const ComponentView& component : m_inspected.components)
            shownComponents += component.removed ? 0 : 1;
        const bool startOpen = shownComponents == 1;
        DrawThemeChoice();   // (game UI U4b: only on an object with UI components)
        if (!several)
            DrawPreviewedMaterial(instance);
        for (const ComponentView& component : m_inspected.components)
        {
            ImGui::PushID(foldKey.c_str());
            ImGui::PushID(component.type.c_str());
            ImGui::PushID(component.added ? "added" : "prefab");
            const widgets::Origin origin = component.removed ? widgets::Origin::Removed
                : component.added && plainGroups            ? widgets::Origin::Prefab
                : component.added                           ? widgets::Origin::Added
                : component.overridden                      ? widgets::Origin::Overridden
                                                            : widgets::Origin::Prefab;
            lock(false);   // (folding works while playing)
            const bool open = widgets::ComponentHeader(component.label.c_str(), origin, startOpen);
            lock(m_playing);
            // Prefab mode: drag a header onto another to reorder the prefab's components (the author,
            // 2026-10-12; Unity reorders only on the prefab, never on an instance).
            if (InPrefabMode() && !several && !component.added && !component.removed)
                if (const std::optional<std::string> entity = PrefabEntityOf(id))
                    if (const int index = FindPrefabEntity(m_prefabStage->Data(), *entity);
                        index >= 0 && !m_prefabStage->Data().entities[size_t(index)].IsNested())
                    {
                        if (ImGui::BeginDragDropSource())
                        {
                            ImGui::SetDragDropPayload(kComponentPayload, component.componentId.data(), component.componentId.size());
                            ImGui::Text("Move %s", component.label.c_str());
                            ImGui::EndDragDropSource();
                        }
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kComponentPayload))
                                PrefabModeReorder(id, std::string(static_cast<const char*>(payload->Data), size_t(payload->DataSize)),
                                    component.componentId);
                            ImGui::EndDragDropTarget();
                        }
                    }
            if (!m_playing)   // (removing, reverting, pasting: the scene's)
                DrawComponentHeaderMenu(component);
            if (component.removed)
            {
                ImGui::TextDisabled("Removed on %s.", several ? "these instances" : "this instance");
                ImGui::SameLine();
                if (ImGui::SmallButton("Restore"))
                    RunComponentCommand(ComponentCommand::Action::Restore, component.type, component.label);
                ImGui::SetItemTooltip("Take the prefab's %s back (with the prefab's values)", component.label.c_str());
            }
            else if (open && component.type == "Terrain" && !several)
                DrawSculptTools(id, component);   // (terrain T2; its fields follow)
            if (!component.removed && open && widgets::BeginProperties("fields"))
            {
                bool sectionOpen = true;   // (a shader's [Section] heading folds the fields after it)
                bool sectionOff = false;   // (its switch is off: its fields greyed out)
                for (const FieldView& field : component.fields)
                {
                    if (!field.section.empty())
                    {
                        // Its switch (a toggle setting, drawn in the heading; 2026-10-24).
                        const FieldView* toggle = nullptr;
                        if (!field.sectionSwitch.empty())
                            for (const FieldView& other : component.fields)
                                if (other.name == field.sectionSwitch && other.kind == FieldKind::Toggle)
                                    toggle = &other;
                        bool on = toggle && toggle->value.isBool() && toggle->value.asBool();
                        const widgets::SectionState section = widgets::PropertySection(field.section.c_str(), !field.sectionClosed,
                            toggle ? &on : nullptr, toggle && toggle->mixed);
                        if (toggle && ImGui::IsItemHovered() && toggle->spec && toggle->spec->tooltip[0])
                            ImGui::SetTooltip("%s", toggle->spec->tooltip);
                        if (section.switched)
                        {
                            m_valueGestureOpen = false;
                            SetFieldValue(component, *toggle, Json::Value(on));
                        }
                        sectionOpen = section.open;
                        sectionOff = toggle && !on && !toggle->mixed;
                    }
                    if (field.isSectionSwitch)
                        continue;   // (in its heading)
                    if (!field.hidden && sectionOpen)   // (Height Fog's Custom settings, unless Quality is Custom)
                    {
                        // (A shader setting another leaves unused now, as Wind Speed while Scene Wind
                        // is on, or in a section switched off: greyed out, the reason on hover.)
                        const bool ignored = !field.ignoredBecause.empty() || sectionOff;
                        // Playing: the fields the running game takes changes to (the rest greyed out).
                        const bool playable = m_playing && field.themeLink.empty() && GameRuntime::CanEditField(component.type, field.name);
                        if (playable)
                            lock(false);
                        if (ignored)
                            ImGui::BeginDisabled();
                        DrawField(component, field);
                        if (ignored)
                        {
                            ImGui::EndDisabled();
                            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                                ImGui::SetTooltip("%s", field.ignoredBecause.empty() ? "Switched off: the checkbox in its heading turns it on."
                                                                                     : field.ignoredBecause.c_str());
                        }
                        if (playable)
                            lock(true);
                    }
                }
                widgets::EndProperties();
                // (A Sky's or Water's shader settings are its own fields, listed with the rest:
                // decision 0006.)
                // A Volume's box: how big it is and how big its cells are, said plainly when they're too big to look like anything.
                if (component.type == "Volume" && m_scene->Selection().size() == 1)
                    if (const flecs::entity entity = m_scene->Document().Find(m_scene->Selection().front()); entity && entity.is_alive())
                        if (const Volume* volume = entity.try_get<Volume>(); volume && entity.has<WorldTransform>())
                        {
                            const donut::math::float3x3& sides = entity.get<WorldTransform>().value.m_linear;
                            const donut::math::float3 metres(length(sides.row0), length(sides.row1), length(sides.row2));
                            const donut::math::uint3 cells = VolumeCells(metres, volume->detail);
                            const float cell = std::max({ metres.x / float(cells.x), metres.y / float(cells.y), metres.z / float(cells.z) });
                            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                            ImGui::TextWrapped("Box: %.1f x %.1f x %.1f m (the object's Scale), in %u x %u x %u cells of %.0f cm.%s", metres.x, metres.y, metres.z,
                                cells.x, cells.y, cells.z, cell * 100.f, cell > 0.3f ? " That's coarse: soft shapes only. Wide mist belongs on the Fog's Shader." : "");
                            ImGui::PopStyleColor();
                        }
                // Animation A4: a skinned mesh's Add Socket.
                if (component.type == "StaticMesh" && m_scene->Selection().size() == 1)
                    for (const FieldView& field : component.fields)
                        if (field.name == "mesh" && !field.mixed && field.value.isString())
                            if (const std::optional<Guid> mesh = Guid::Parse(field.value.asString()))
                                if (const std::vector<std::string> bones = m_viewer.MeshBones(*mesh); !bones.empty())
                                    DrawAddSocket(bones);
            }
            ImGui::PopID();
            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::Spacing();
        // A Static Mesh is drawn only with Materials (an invisible mesh otherwise, for invisible
        // walls once colliders exist): say so, since nothing in the Scene shows why.
        bool hasMesh = false, hasMaterials = false;
        for (const ComponentView& component : m_inspected.components)
        {
            hasMesh = hasMesh || (component.type == "StaticMesh" && !component.removed);
            hasMaterials = hasMaterials || (component.type == "MaterialSlots" && !component.removed);
        }
        if (hasMesh && !hasMaterials && !m_inspected.someHidden)
            ImGui::TextWrapped("Not drawn: a Static Mesh without Materials is invisible. Add Component > Materials to show it.");
        if (m_inspected.someHidden)
            ImGui::TextWrapped("Some components are hidden: not every selected instance has them.");
        DrawAddComponent();
        // A held number or colour field is one undo step; it ends when nothing is held.
        if (m_valueGestureOpen && !ImGui::IsAnyItemActive())
        {
            m_history.EndGesture();
            m_valueGestureOpen = false;
        }
        lock(false);
        if (m_playing)
            ImGui::TextWrapped("Playing: changes here are to the running game, and Stop puts them back. Greyed out: what only the "
                               "scene can change (press Stop first).");
        else if (!m_inspected.components.empty())
            ImGui::TextDisabled("Right-click a field or a header to revert it, or a header to remove the component.");
        // Where its prefab came from (a part: its instance's).
        {
            const flecs::entity owner = instance.has<InstanceInfo>() ? instance : SceneDocument::OwnerOf(instance);
            if (owner && owner.has<InstanceInfo>())
            {
                const std::string prefab = m_viewer.AssetPath(owner.get<InstanceInfo>().prefab);
                if (!prefab.empty())
                    DrawLicenseSection(prefab);
            }
        }
        ImGui::End();
    }

    void Editor::DrawNameField(flecs::entity entity, bool several)
    {
        if (ImFont* bold = m_boldFont ? m_boldFont->GetScaledFont() : nullptr)
            ImGui::PushFont(bold, bold->LegacySize * 1.15f);
        else
            ImGui::PushFont(nullptr, 0.f);
        if (several)
            ImGui::Text("%zu instances", m_scene->Selection().size());
        else
        {
            // The name, editable as in Unity: Enter or clicking elsewhere renames; "" goes back to the
            // prefab's name.
            const std::string address = m_scene->Document().AddressOf(entity);
            // Shows the current name whenever it isn't being typed in (an undo or a Hierarchy rename
            // changes it).
            if (m_nameEditing != address || !m_nameFieldActive)
            {
                std::snprintf(m_nameBuffer, sizeof(m_nameBuffer), "%s", SceneDocument::NameOf(entity).c_str());
                m_nameEditing = address;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##name", m_nameBuffer, sizeof(m_nameBuffer));
            m_nameFieldActive = ImGui::IsItemActive();
            if (ImGui::IsItemDeactivatedAfterEdit())
                Execute(std::make_unique<RenameCommand>(address, m_nameBuffer));
            if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape))
                std::snprintf(m_nameBuffer, sizeof(m_nameBuffer), "%s", SceneDocument::NameOf(entity).c_str());
        }
        ImGui::PopFont();
    }

    void Editor::DrawPartField(flecs::entity part)
    {
        // A part belongs to its scene line's prefab (the torch of a wall): shown, not swappable.
        if (!widgets::BeginProperties("part"))
            return;
        const SceneDocument& document = m_scene->Document();
        const flecs::entity owner = SceneDocument::OwnerOf(part);
        const flecs::entity node = part.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        widgets::PropertyLabel("Part of");
        const std::string ownerName = SceneDocument::NameOf(owner) + " (" + document.PrefabName(owner.get<InstanceInfo>().prefab) + ")";
        ImGui::TextUnformatted(ownerName.c_str());
        ImGui::SetItemTooltip("Parts follow their prefab. Moving, overriding or switching them off changes this instance "
                              "only; to rearrange them, edit the prefab.");
        if (info && !info->nestedPrefab.IsNull())
        {
            // A nested prefab (a wall's torch): swappable on this instance, as the instance's own
            // Prefab field (2026-10-12). A swap is an override; the prefab's own is shown on hover.
            const std::string key = SceneDocument::PartKey(part);
            const Guid original = document.NestedPrefabAt(owner.get<InstanceInfo>().prefab, key);
            const bool swapped = !original.IsNull() && original != info->nestedPrefab;
            widgets::PropertyLabel("Prefab", swapped ? widgets::Origin::Overridden : widgets::Origin::Prefab);
            const bool labelHovered = ImGui::IsItemHovered();
            const std::string path = m_viewer.AssetPath(info->nestedPrefab);
            const std::string label = document.PrefabName(info->nestedPrefab);
            const widgets::AssetFieldClick click = widgets::AssetField("nested", (label.empty() ? std::string("Missing") : label).c_str());
            const bool fieldHovered = ImGui::IsItemHovered();
            if (fieldHovered || labelHovered)
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(path.c_str());
                if (swapped)
                    ImGui::TextDisabled("Swapped on this instance; the prefab has %s.", document.PrefabName(original).c_str());
                ImGui::TextDisabled("Click to show it in the Explorer; pick or drop another prefab to swap it on this instance.");
                ImGui::EndTooltip();
            }
            if (click == widgets::AssetFieldClick::Field && !path.empty())
                RevealAsset(path);
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
                {
                    const std::string dropped(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(dropped) : nullptr;
                    if (record && record->type == AssetType::Prefab)
                        SwapNestedPrefab(record->guid);
                    else
                        log::warning("%s can't go in Prefab: it takes a prefab.", dropped.c_str());
                }
                ImGui::EndDragDropTarget();
            }
            if (click == widgets::AssetFieldClick::Picker)
            {
                m_pickerFilter[0] = 0;
                ImGui::OpenPopup("nestedPicker");
            }
            if (const std::optional<Guid> chosen = PrefabPicker("nestedPicker", info->nestedPrefab))
                SwapNestedPrefab(*chosen);
            if (!path.empty())
            {
                widgets::PropertyLabel("");
                if (ImGui::SmallButton("Open Prefab"))
                    OpenPrefab(info->nestedPrefab);
                ImGui::SetItemTooltip("Edit %s on its own (prefab edit mode)", path.c_str());
            }
            // Right-click: back to the prefab's own.
            if ((fieldHovered || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("nestedMenu");
            if (ImGui::BeginPopup("nestedMenu"))
            {
                const std::string revert = "Revert to Prefab Value (" + document.PrefabName(original) + ")";
                if (ImGui::MenuItem(revert.c_str(), nullptr, false, swapped))
                    SwapNestedPrefab(original);
                ImGui::EndPopup();
            }
        }
        widgets::EndProperties();
    }

    void Editor::DrawComponentHeaderMenu(const ComponentView& component)
    {
        // Right-click a header: Revert (every overridden field), Remove Component or Restore, as
        // Unity's component menu.
        if (!ImGui::BeginPopupContextItem("component"))
            return;
        if (ImGui::MenuItem("Revert", nullptr, false, component.overridden && !component.removed))
        {
            // Every overridden field of this component, on every selected instance.
            std::vector<OverrideCommand::Change> changes;
            for (const std::string& selected : m_scene->Selection())
            {
                const flecs::entity other = m_scene->Document().Find(selected);
                std::string componentId;
                Json::Value prefabValue;
                if (!other || !FindField(other, component.type, "", componentId, prefabValue))
                    continue;
                const InstanceDetails* details = SceneDocument::OwnerOf(other).try_get<InstanceDetails>();
                if (!details)
                    continue;
                if (const auto fields = details->overrides.find(SceneDocument::ComponentAddress(other, componentId));
                    fields != details->overrides.end())
                    for (const std::string& name : fields->second.getMemberNames())
                        changes.push_back({ selected, componentId, name, Json::Value() });
            }
            Execute(std::make_unique<OverrideCommand>(std::move(changes), component.label));
        }
        if (component.removed)
        {
            if (ImGui::MenuItem("Restore"))
                RunComponentCommand(ComponentCommand::Action::Restore, component.type, component.label);
        }
        else if (ImGui::MenuItem("Remove Component"))
            RunComponentCommand(ComponentCommand::Action::Remove, component.type, component.label);
        // Copy Values, Paste Values (2026-11-18: "Copy one component's parameters into another"):
        // every field as this object has it, onto the same kind of component on the selected objects.
        ImGui::Separator();
        if (ImGui::MenuItem("Copy Values", nullptr, false, !component.removed))
        {
            m_componentClipboard = ComponentClipboard{ component.type, component.label, {} };
            for (const FieldView& field : component.fields)
                if (!field.mixed && !field.value.isNull())
                    m_componentClipboard->fields[field.name] = field.value;
        }
        const bool canPaste = m_componentClipboard && m_componentClipboard->type == component.type && !component.removed;
        const std::string paste = m_componentClipboard && m_componentClipboard->type != component.type
            ? "Paste Values (copied from a " + m_componentClipboard->label + ")" : std::string("Paste Values");
        if (ImGui::MenuItem(paste.c_str(), nullptr, false, canPaste))
            PasteComponentValues(component);
        ImGui::EndPopup();
    }

    void Editor::FieldClipboardMenu(const FieldView& field, const std::function<void(const Json::Value&)>& set)
    {
        // One field's value, onto another field it fits (2026-11-25: "copy/paste for individual fields
        // from a component, e.g. transform position, and paste just that field in another similar component
        // field"): the same kind of value; a Transform's rows are three numbers.
        ImGui::Separator();
        if (ImGui::MenuItem("Copy Value", nullptr, false, !field.mixed && !field.value.isNull()))
            m_fieldClipboard = FieldClipboard{ field.kind, field.name, field.value };
        const bool fits = m_fieldClipboard && FieldValuesInterchange(m_fieldClipboard->kind, m_fieldClipboard->name, field.kind, field.name);
        if (ImGui::MenuItem("Paste Value", nullptr, false, fits))
            set(m_fieldClipboard->value);
    }

    void Editor::PasteComponentValues(const ComponentView& component)
    {
        // Each copied field onto each selected object's component of the same type, against its own
        // prefab as an edit there is (a prefab's own value removes the override); fields the other
        // doesn't have (a material slot its mesh lacks) are skipped. One undo step.
        if (!m_componentClipboard || !m_scene)
            return;
        SceneDocument& document = m_scene->Document();
        std::vector<OverrideCommand::Change> changes;
        for (const std::string& selected : m_scene->Selection())
        {
            const flecs::entity other = document.Find(selected);
            if (!other)
                continue;
            for (const auto& [name, value] : m_componentClipboard->fields)
            {
                std::string componentId;
                Json::Value prefabValue;
                if (!FindField(other, component.type, name, componentId, prefabValue))
                    continue;
                const bool added = SceneDocument::AddedComponents(other).count(componentId) != 0;
                const Json::Value now = SceneDocument::OverrideOf(other, componentId, name);
                const Json::Value wanted = added || value != prefabValue ? value : Json::Value();
                if (now != wanted)
                    changes.push_back({ selected, componentId, name, wanted });
            }
        }
        if (changes.empty())
        {
            log::info("Paste Values: %s already has these values.", component.label.c_str());
            return;
        }
        Execute(std::make_unique<OverrideCommand>(std::move(changes), "Paste " + component.label + " Values"));
    }

    // `text` in lower case (ASCII letters only: the names are English).
    static std::string LowerAscii(const std::string& text)
    {
        std::string out = text;
        for (char& c : out)
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
        return out;
    }

    void Editor::DrawAddComponent()
    {
        // Unity's Add Component button at the bottom of the Inspector: the types the selection doesn't
        // all have yet. On an instance, an added component is a change like an override.
        ImGui::Spacing();
        const float width = std::min(ImGui::GetContentRegionAvail().x, 220.f * m_scale);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * 0.5f);
        if (ImGui::Button("Add Component", ImVec2(width, 0.f)))
        {
            ImGui::OpenPopup("addComponent");
            m_addComponentFilter[0] = '\0';
        }
        if (!ImGui::BeginPopup("addComponent"))
            return;
        // A search field, typed into at once (2026-11-03: "rather than displaying every single
        // component possible in a long menu"): the names holding what's typed, any case; Enter adds the
        // first.
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(260.f * m_scale);
        const bool enter = ImGui::InputTextWithHint("##addComponentSearch", "Search", m_addComponentFilter, sizeof(m_addComponentFilter),
            ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string wanted = LowerAscii(m_addComponentFilter);
        ImGui::Separator();
        bool any = false;
        ImGui::SetNextWindowSizeConstraints(ImVec2(260.f * m_scale, 0.f), ImVec2(260.f * m_scale, 420.f * m_scale));
        if (ImGui::BeginChild("##addComponentList", ImVec2(260.f * m_scale, 0.f),
                ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_None))
        {
            // Browsing: under each group's header. Searching: one list of what matches, each with its
            // group in grey on the right (2026-11-16).
            const std::vector<std::pair<std::string, std::string>> addable = AddableComponents();
            std::vector<std::string> groups = AddComponentGroups();
            groups.push_back(std::string());   // (any not in a group, last)
            const bool searching = !wanted.empty();
            for (const std::string& group : groups)
            {
                bool headed = false;
                for (const auto& [type, label] : addable)
                {
                    if (AddComponentGroupOf(type) != group)
                        continue;
                    if (searching && LowerAscii(label).find(wanted) == std::string::npos)
                        continue;
                    if (!searching && !headed)
                    {
                        // The group's header: grey, not pickable, a line above all but the first.
                        if (&group != &groups.front())
                            ImGui::Separator();
                        ImGui::TextDisabled("%s", group.empty() ? "Other" : group.c_str());
                        headed = true;
                    }
                    bool shown = false, removed = false;
                    for (const ComponentView& component : m_inspected.components)
                        if (component.type == type)
                        {
                            shown = !m_inspected.someHidden;
                            removed = component.removed;
                        }
                    const bool first = !any && !shown;
                    any = any || !shown;
                    if (!searching)
                        ImGui::Indent(10.f * m_scale);
                    const bool picked = ImGui::MenuItem(label.c_str(), nullptr, false, !shown);
                    if (shown)
                        ImGui::SetItemTooltip(removed ? "Removed here: right-click its header > Restore" : "Already there");
                    if (searching && !group.empty())
                    {
                        // Its group, in grey, at the row's right.
                        ImGui::SameLine();
                        const float width = ImGui::CalcTextSize(group.c_str()).x;
                        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetContentRegionMax().x - width));
                        ImGui::TextDisabled("%s", group.c_str());
                    }
                    if (!searching)
                        ImGui::Unindent(10.f * m_scale);
                    if (picked || (enter && first))
                    {
                        RunComponentCommand(ComponentCommand::Action::Add, type, label);
                        ImGui::CloseCurrentPopup();
                    }
                }
            }
            if (!any)
                ImGui::TextDisabled("No component to add by that name");
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }

    void Editor::RunComponentCommand(ComponentCommand::Action action, const std::string& type, const std::string& label)
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        auto command = std::make_unique<ComponentCommand>(action, m_scene->Selection(), type, label);
        const ComponentCommand* run = command.get();
        std::string refused;
        command->ReportTo(&refused);
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() == before)
        {
            log::warning("%s %s: %s.", action == ComponentCommand::Action::Add ? "Couldn't add" : "Couldn't change", label.c_str(),
                refused.empty() ? "nothing to do" : refused.c_str());
            return;
        }
        // Kept in the history, so still there to ask.
        if (run->ErasedOverrides() > 0)
            log::info("%s removed: %zu override(s) on it went with it (undo brings them back).", label.c_str(), run->ErasedOverrides());
    }

    void Editor::DrawPrefabField(const Guid& prefabGuid, bool mixed)
    {
        if (!widgets::BeginProperties("prefab"))
            return;
        widgets::PropertyLabel("Prefab");
        if (const std::string builtin = BuiltinPrefabName(prefabGuid); !builtin.empty() && !mixed)
        {
            // A built-in prefab has no file: nothing to show in the Explorer or swap.
            ImGui::TextDisabled("%s (built in)", BuiltinDisplayName(builtin).c_str());
            ImGui::SetItemTooltip("Shipped with the engine. An Empty is just a transform, for organising the scene (drag "
                                  "instances onto its row to put them in it) or holding components (lights, water, terrain).");
            widgets::EndProperties();
            return;
        }
        const std::string path = m_viewer.AssetPath(prefabGuid);
        const std::string label = mixed ? std::string(widgets::kMixedValue)
            : path.empty() ? "Missing (" + prefabGuid.ToString().substr(0, 8) + ")"
                           : ToUtf8(FromUtf8(path).stem());
        const widgets::AssetFieldClick click = widgets::AssetField("prefab", label.c_str());
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            if (mixed)
                ImGui::TextUnformatted("The selected instances use different prefabs.");
            else if (path.empty())
                ImGui::Text("This prefab is missing (GUID %s): its instances are kept, not drawn.", prefabGuid.ToString().c_str());
            else
                ImGui::TextUnformatted(path.c_str());
            ImGui::TextDisabled("Click to show it in the Explorer; pick or drop another prefab to swap it.");
            ImGui::EndTooltip();
        }
        if (click == widgets::AssetFieldClick::Field && !mixed && !path.empty())
            RevealAsset(path);
        // Drop another prefab from the Explorer on it: every selected instance takes it.
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
            {
                const std::string dropped(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(dropped) : nullptr;
                if (record && record->type == AssetType::Prefab)
                    ReplacePrefab(record->guid);
                else
                    log::warning("%s can't go in Prefab: it takes a prefab.", dropped.c_str());
            }
            ImGui::EndDragDropTarget();
        }
        if (click == widgets::AssetFieldClick::Picker)
        {
            m_pickerFilter[0] = 0;
            ImGui::OpenPopup("prefabPicker");
        }
        if (const std::optional<Guid> chosen = PrefabPicker("prefabPicker", mixed ? Guid() : prefabGuid))
            ReplacePrefab(*chosen);
        // Open (Unity's button by the prefab): prefab edit mode.
        if (!mixed && !path.empty())
        {
            widgets::PropertyLabel("");
            if (ImGui::SmallButton("Open Prefab"))
                OpenPrefab(prefabGuid);
            ImGui::SetItemTooltip("Edit %s on its own (prefab edit mode)", path.c_str());
            // Unity's Overrides menu, for one selected instance (not a part).
            const std::vector<std::string>& selection = m_scene->Selection();
            const flecs::entity one = selection.size() == 1 ? m_scene->Document().Find(selection.front()) : flecs::entity();
            if (one && !SceneDocument::IsPart(one) && !one.has<PrefabMissing>())
            {
                ImGui::SameLine();
                if (ImGui::SmallButton("Overrides"))
                    ImGui::OpenPopup("overridesMenu");
                ImGui::SetItemTooltip("Apply this instance's changes to %s, or revert them", path.c_str());
                if (ImGui::BeginPopup("overridesMenu"))
                {
                    const bool changed = !m_scene->Document().GetEdits(one).Empty();
                    if (ImGui::MenuItem("Apply All to Prefab", nullptr, false, changed || !m_scene->Document().Descendants(one).empty()))
                        ApplyPrefabOverrides(selection.front());
                    if (ImGui::MenuItem("Revert All", nullptr, false, changed))
                        RevertPrefabOverrides(selection.front());
                    ImGui::Separator();
                    if (ImGui::MenuItem("Unpack Prefab"))
                        UnpackPrefab(selection.front());
                    ImGui::EndPopup();
                }
            }
        }
        widgets::EndProperties();
    }

    std::optional<Guid> Editor::PrefabPicker(const char* popup, const Guid& current)
    {
        // Unity's object picker for prefabs: every prefab in the project, with a search box.
        std::optional<Guid> chosen;
        if (!ImGui::BeginPopup(popup))
            return chosen;
        ImGui::SetNextItemWidth(260.f * m_scale);
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        if (ImGui::InputTextWithHint("##search", "Search", m_pickerFilter, sizeof(m_pickerFilter)) || ImGui::IsWindowAppearing())
            m_pickerCursor = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, ImGuiKeyOwner_Any))
            ImGui::CloseCurrentPopup();
        ImGui::BeginChild("prefabs", ImVec2(260.f * m_scale, 220.f * m_scale));
        widgets::PickerKeys keys(m_pickerCursor);
        if (const AssetDatabase* assets = m_viewer.Assets())
            for (const auto& [assetPath, guid] : assets->Paths())
            {
                const AssetRecord* record = assets->Find(guid);
                if (!record || record->type != AssetType::Prefab)
                    continue;
                if (!ContainsIgnoringCase(assetPath, m_pickerFilter))
                    continue;
                const int lit = keys.Next();
                if (widgets::PickerRow(assetPath, guid == current, lit) || keys.Enter())
                {
                    chosen = guid;
                    ImGui::CloseCurrentPopup();
                }
            }
        ImGui::EndChild();
        ImGui::EndPopup();
        return chosen;
    }

    void Editor::SwapNestedPrefab(const Guid& prefab)
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        const std::string path = m_viewer.AssetPath(prefab);
        auto command = std::make_unique<SwapNestedPrefabCommand>(m_scene->Selection(), prefab, ToUtf8(FromUtf8(path).stem()));
        const SwapNestedPrefabCommand* swap = command.get();
        std::string refused;
        command->ReportTo(&refused);
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() == before)
        {
            if (!refused.empty())
                log::warning("Not swapped: %s.", refused.c_str());
            return;
        }
        if (swap->DroppedOverrides() > 0)
            log::warning("Swapped to %s: %zu change(s) inside the old prefab were left out (undo brings them back).", path.c_str(),
                swap->DroppedOverrides());
        if (swap->MovedOut() > 0)
            log::info("Swapped to %s: %zu instance(s) placed inside the old prefab moved to the top level, where they were.",
                path.c_str(), swap->MovedOut());
    }

    void Editor::ReplacePrefab(const Guid& prefab)
    {
        if (!m_scene || m_scene->Selection().empty())
            return;
        const std::string path = m_viewer.AssetPath(prefab);
        auto command = std::make_unique<ReplacePrefabCommand>(m_scene->Selection(), prefab, ToUtf8(FromUtf8(path).stem()));
        const ReplacePrefabCommand* replace = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before && replace->DroppedOverrides() > 0)
            log::warning("Replaced the prefab with %s: %zu override(s) of components it doesn't have were left out (undo brings them back).",
                path.c_str(), replace->DroppedOverrides());
    }

    std::string Editor::AssetLabel(const Json::Value& value) const
    {
        const std::string text = value.isString() ? value.asString() : std::string();
        if (text.empty())
            return "None";
        const std::optional<Guid> guid = Guid::Parse(text);
        const std::string path = guid ? m_viewer.AssetPath(*guid) : std::string();
        if (path.empty())
        {
            // (An animation clip: one of a mesh file's, by its own GUID. Animation A2.)
            if (const std::string clip = guid ? m_viewer.ClipLabel(*guid) : std::string(); !clip.empty())
                return clip;
            return "Missing (" + text.substr(0, 8) + ")";
        }
        return ToUtf8(FromUtf8(path).stem());   // the asset's name, as Unity shows it
    }

    // An edit goes to every selected instance that has this field (as in Unity's multi-editing),
    // each against its own prefab: choosing a prefab's own value removes that instance's override
    // rather than storing a copy of it. `value` null: revert.
    void Editor::SetFieldValue(const ComponentView& component, const FieldView& field, const Json::Value& value, uint64_t gesture)
    {
        SceneDocument& document = m_scene->Document();
        if (m_playing)
        {
            // Playing: the running game's objects, not the scene (no undo step; Stop puts them back).
            // "Revert to Prefab Value" (null) gives the prefab's.
            const Json::Value& given = value.isNull() ? field.prefabValue : value;
            GameRuntime* runtime = m_viewer.Runtime();
            if (!runtime || given.isNull() || !GameRuntime::CanEditField(component.type, field.name))
            {
                RefuseWhilePlaying("Can't edit the scene");
                return;
            }
            for (const std::string& selected : m_scene->Selection())
                if (const flecs::entity other = document.Find(selected))
                    runtime->EditField(other, component.type, field.name, given);
            return;
        }
        std::vector<OverrideCommand::Change> changes;
        for (const std::string& selected : m_scene->Selection())
        {
            const flecs::entity other = document.Find(selected);
            std::string componentId;
            Json::Value prefabValue;
            if (!other || !FindField(other, component.type, field.name, componentId, prefabValue))
                continue;
            // An added component has no prefab value: what's chosen is its value ("" = none).
            const bool added = SceneDocument::AddedComponents(other).count(componentId) != 0;
            if (added)
                changes.push_back({ selected, componentId, field.name, value.isNull() ? Json::Value("") : value });
            else
                changes.push_back({ selected, componentId, field.name, value.isNull() || value == prefabValue ? Json::Value() : value });
        }
        Execute(std::make_unique<OverrideCommand>(std::move(changes), field.label, gesture));
    }

    void Editor::SetThemeLink(const ComponentView& component, const FieldView& field, const std::string& link)
    {
        std::vector<OverrideCommand::Change> changes;
        AddThemeLinkChanges(component, field, link, changes);
        Execute(std::make_unique<OverrideCommand>(std::move(changes), link.empty() ? field.label + " (unlinked)" : field.label + " (linked)", 0));
    }

    void Editor::DrawThemeChoice()
    {
        // The fields a Theme gives values to, on this object's own components.
        struct Themed
        {
            const ComponentView* component;
            const FieldView* field;
            const char* role;
        };
        std::vector<Themed> themed;
        std::vector<std::string> types;   // (what the object is: a Panel on a Button takes Button)
        for (const ComponentView& component : m_inspected.components)
            if (!component.removed)
                types.push_back(component.type);
        const ThemeObject object = ThemeObjectOf(types);
        for (const ComponentView& component : m_inspected.components)
            if (!component.removed)
                for (const FieldView& field : component.fields)
                    if (field.themable && field.spec)
                        if (const ValueType* type = FindValueType(component.type))
                            if (const char* role = ThemeRoleOf(*type, *field.spec, object))
                                themed.push_back({ &component, &field, role });
        if (themed.empty())
            return;

        // Shown: the Theme they're all linked to, None, or Mixed (some linked elsewhere, or by hand).
        std::optional<Guid> shown;
        bool none = true, mixed = false;
        for (const Themed& t : themed)
        {
            Guid theme;
            std::string id;
            const bool linked = ParseThemeLink(t.field->themeLink, theme, id);
            none = none && !linked;
            if (!linked)
                continue;
            if (shown && *shown != theme)
                mixed = true;
            shown = theme;
        }
        std::string current = none ? "None" : mixed || !shown ? "Mixed" : ToUtf8(FromUtf8(m_viewer.AssetPath(*shown)).stem());
        if (!none && !mixed && current.empty())
            current = "(missing theme)";

        std::optional<Guid> chosen;
        bool chooseNone = false;
        if (widgets::BeginProperties("themeChoice"))
        {
            widgets::PropertyLabel("Theme");
            const bool labelHovered = ImGui::IsItemHovered();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##theme", current.c_str()))
            {
                if (ImGui::Selectable("None", none))
                    chooseNone = true;
                bool any = false;
                if (const AssetDatabase* assets = m_viewer.Assets())
                    for (const auto& [path, guid] : assets->Paths())
                        if (const AssetRecord* record = assets->Find(guid); record && record->type == AssetType::Theme)
                        {
                            any = true;
                            ImGui::PushID(path.c_str());
                            if (ImGui::Selectable(ToUtf8(FromUtf8(path).stem()).c_str(), !none && !mixed && shown == guid))
                                chosen = guid;
                            ImGui::SetItemTooltip("%s", path.c_str());
                            ImGui::PopID();
                        }
                if (!any)
                    ImGui::TextDisabled("No theme yet: Explorer > right-click > Create > Theme");
                ImGui::EndCombo();
            }
            if (labelHovered || ImGui::IsItemHovered())
                ImGui::SetTooltip("A Theme gives this object's colours, sizes, corners and font its values (they show the value's name, "
                                  "and follow the theme when it changes). None: its own values again. Make a theme in the Explorer: "
                                  "right-click > Create > Theme. Each object chooses its own (its children have their own list).");
            widgets::EndProperties();
        }
        if (!chosen && !chooseNone)
            return;

        // Every field linked to the chosen Theme's value for it (left as it is if the Theme has none), or
        // every link taken off, values kept: one undo step.
        std::vector<OverrideCommand::Change> changes;
        const ThemeData* theme = chosen ? LoadedTheme(*chosen) : nullptr;
        for (const Themed& t : themed)
        {
            std::string link;
            if (theme)
            {
                const ThemeValue* value = theme->Find(t.role);
                if (!value || !ThemeKindFits(value->kind, *t.field->spec))
                    continue;
                link = MakeThemeLink(*chosen, value->id);
            }
            if (link == t.field->themeLink)
                continue;
            AddThemeLinkChanges(*t.component, *t.field, link, changes);
        }
        if (chooseNone)   // (links made by hand, outside the roles, come off too)
            for (const ComponentView& component : m_inspected.components)
                for (const FieldView& field : component.fields)
                    if (!field.themeLink.empty() && field.spec && !ThemeRoleOf(*FindValueType(component.type), *field.spec, object))
                        AddThemeLinkChanges(component, field, "", changes);
        if (changes.empty())
        {
            if (chosen)
                log::warning("%s has none of the values this object takes (Button, Control, Panel, Border, Corners, Text, Body Size, "
                             "Button Text Size, Body Font, Mark, Track, Accent): nothing linked.", current.c_str());
            return;
        }
        Execute(std::make_unique<OverrideCommand>(std::move(changes), chooseNone ? std::string("Theme: None") : "Theme: " +
            ToUtf8(FromUtf8(m_viewer.AssetPath(*chosen)).stem()), 0));
    }

    void Editor::AddThemeLinkChanges(const ComponentView& component, const FieldView& field, const std::string& link,
        std::vector<OverrideCommand::Change>& changes)
    {
        SceneDocument& document = m_scene->Document();
        const std::string linkName = field.name + kThemeLinkSuffix;
        // Unlinked, the field keeps what it showed (the Theme's value), so nothing jumps.
        const ThemeValue* was = field.themeLink.empty() ? nullptr : LinkedValue(field.themeLink);
        for (const std::string& selected : m_scene->Selection())
        {
            const flecs::entity other = document.Find(selected);
            std::string componentId;
            Json::Value prefabLink;
            if (!other || !FindField(other, component.type, linkName, componentId, prefabLink))
                continue;
            const bool added = SceneDocument::AddedComponents(other).count(componentId) != 0;
            changes.push_back({ selected, componentId, linkName, added || link != prefabLink.asString() ? Json::Value(link) : Json::Value() });
            if (link.empty() && was)
            {
                Json::Value value = was->value;
                if (field.spec && (field.spec->kind == ValueKind::Number || field.spec->kind == ValueKind::Whole) && field.spec->max > field.spec->min)
                    value = std::clamp(value.asDouble(), double(field.spec->min), double(field.spec->max));
                changes.push_back({ selected, componentId, field.name, value });
            }
        }
    }

    void Editor::ThemeLinkMenu(const ComponentView& component, const FieldView& field)
    {
        if (!field.themable || !field.spec)
            return;
        // Every Theme in the project, each with its values that fit this field (a colour's colours...).
        const AssetDatabase* assets = m_viewer.Assets();
        if (!assets || !ImGui::BeginMenu("Link to Theme"))
            return;
        bool any = false;
        for (const auto& [path, guid] : assets->Paths())
        {
            const AssetRecord* record = assets->Find(guid);
            if (!record || record->type != AssetType::Theme)
                continue;
            any = true;
            const ThemeData* theme = LoadedTheme(guid);
            if (!ImGui::BeginMenu(ToUtf8(FromUtf8(path).stem()).c_str(), theme != nullptr))
                continue;
            bool fits = false;
            for (const ThemeValue& value : theme->values)
            {
                if (!ThemeKindFits(value.kind, *field.spec))
                    continue;
                fits = true;
                const std::string link = MakeThemeLink(guid, value.id);
                if (ImGui::MenuItem(value.name.c_str(), nullptr, field.themeLink == link))
                    SetThemeLink(component, field, link);
            }
            if (!fits)
                ImGui::TextDisabled("Nothing of this kind (add one in the theme)");
            ImGui::EndMenu();
        }
        if (!any)
            ImGui::TextDisabled("No theme yet: Explorer > right-click > Create > Theme");
        ImGui::EndMenu();
    }

    void Editor::DrawThemeLinkedField(const ComponentView& component, const FieldView& field, bool labelHovered)
    {
        // The value's name in a box, as an asset field: the Theme decides it. Click: the Theme in the
        // Explorer and the Inspector; the dot: pick another value; right-click: unlink, revert.
        Guid themeGuid;
        std::string id;
        ParseThemeLink(field.themeLink, themeGuid, id);
        const ThemeValue* value = LinkedValue(field.themeLink);
        const std::string themePath = m_viewer.AssetPath(themeGuid);
        const std::string shown = value ? value->name + "  (" + (themePath.empty() ? std::string("theme") : ToUtf8(FromUtf8(themePath).stem())) + ")"
                                        : std::string("(missing theme value: its own value is used)");
        const widgets::AssetFieldClick click = widgets::AssetField("themeLink", shown.c_str());
        const bool fieldHovered = ImGui::IsItemHovered();
        if (click == widgets::AssetFieldClick::Field && !themePath.empty())
        {
            RevealAsset(themePath);
            InspectAsset(themePath);
        }
        if (click == widgets::AssetFieldClick::Picker)
            ImGui::OpenPopup("themeValues");
        if (ImGui::BeginPopup("themeValues"))
        {
            ThemeLinkMenu(component, field);
            if (ImGui::MenuItem("Unlink (keep the value)"))
                SetThemeLink(component, field, "");
            ImGui::EndPopup();
        }
        if (fieldHovered || labelHovered)
            ImGui::SetTooltip("Linked to a Theme value: it changes when the theme does. Right-click to unlink it.");
        if ((fieldHovered || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("linked");
        if (ImGui::BeginPopup("linked"))
        {
            if (ImGui::MenuItem("Unlink (keep the value)"))
                SetThemeLink(component, field, "");
            ThemeLinkMenu(component, field);
            if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
            {
                SetFieldValue(component, field, Json::Value());
                FieldView link = field;
                link.name = field.name + kThemeLinkSuffix;
                SetFieldValue(component, link, Json::Value());
            }
            ImGui::EndPopup();
        }
    }

    void Editor::DrawField(const ComponentView& component, const FieldView& field)
    {
        SceneDocument& document = m_scene->Document();
        ImGui::PushID(field.name.c_str());
        widgets::PropertyLabel(field.label.c_str(), field.overridden ? widgets::Origin::Overridden : widgets::Origin::Prefab);
        const bool labelHovered = ImGui::IsItemHovered();   // (the label's row cell)

        auto setValue = [&](const Json::Value& value, uint64_t gesture = 0) { SetFieldValue(component, field, value, gesture); };

        // Linked to a Theme value (game UI U4b): the value's name, not an editor of its own.
        if (field.themable && !field.themeLink.empty() && !field.mixed)
        {
            DrawThemeLinkedField(component, field, labelHovered);
            ImGui::PopID();
            return;
        }

        // A list (terrain T1: a Terrain's Layers and Height steps): its entries below its row.
        if (field.kind == FieldKind::List)
        {
            DrawListField(component, field, labelHovered, setValue);
            ImGui::PopID();
            return;
        }
        // A short text: applied when typing ends (one undo step).
        if (field.kind == FieldKind::Text && field.spec && std::strcmp(field.spec->format, "multiline") == 0)
        {
            // A longer text (game UI's Text): a box as tall as its lines, wrapped at its width (3 to 12,
            // then it scrolls), Enter for a new line. Applied as it's typed, the whole edit one undo step (2026-11-12: "the
            // inspector text box sometimes doesnt save what you enter into it": applied only as typing
            // ended, it was lost when what was clicked next stopped the Inspector drawing the box).
            std::vector<char> text(4096, '\0');
            const std::string now = field.value.isString() ? field.value.asString() : std::string();
            std::strncpy(text.data(), now.c_str(), text.size() - 1);
            const ImGuiStyle& style = ImGui::GetStyle();
            const float wrapWidth = ImGui::GetContentRegionAvail().x - style.FramePadding.x * 2.f - style.ScrollbarSize;
            const float textTall = ImGui::CalcTextSize(now.c_str(), nullptr, false, std::max(wrapWidth, 1.f)).y;
            const int lines = int(std::ceil(textTall / std::max(ImGui::GetTextLineHeight(), 1.f) - 0.01f));
            const float tall = ImGui::GetTextLineHeight() * float(std::clamp(lines, 3, 12)) + style.FramePadding.y * 2.f;
            const bool edited = ImGui::InputTextMultiline("##value", text.data(), text.size(), ImVec2(-FLT_MIN, tall),
                ImGuiInputTextFlags_WordWrap);
            if (ImGui::IsItemActivated())
                ++m_gesture;   // (this edit's changes, one undo step)
            if (edited && now != text.data())
                setValue(std::string(text.data()), m_gesture);
            ImGui::PopID();
            return;
        }
        if (field.kind == FieldKind::Text)
        {
            char text[256] = {};
            const std::string now = field.value.isString() ? field.value.asString() : std::string();
            std::strncpy(text, now.c_str(), sizeof(text) - 1);
            // (A project's ray::Text holds 63 bytes: the box takes no more.)
            const size_t room = field.spec && field.spec->max > 0.f ? std::min(sizeof(text), size_t(field.spec->max) + 1) : sizeof(text);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputText("##value", text, room);
            if (ImGui::IsItemDeactivatedAfterEdit() && now != text)
                setValue(std::string(text));
            ImGui::PopID();
            return;
        }

        // A Bone field (a Socket's, animation A4): the bones of the skeleton the object hangs on, searchable.
        if (field.kind == FieldKind::Bone)
        {
            const flecs::entity selected = m_scene->Selection().empty() ? flecs::entity() : document.Find(m_scene->Selection().back());
            const std::vector<std::string> bones = m_viewer.SocketBones(selected);
            const std::string value = field.value.isString() ? field.value.asString() : std::string();
            const std::string shown = field.mixed ? std::string(widgets::kMixedValue) : value.empty() ? std::string("None") : value;
            if (labelHovered && field.spec && field.spec->tooltip[0])
            {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
                ImGui::TextUnformatted(field.spec->tooltip);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##value", shown.c_str(), ImGuiComboFlags_HeightLarge))
            {
                if (ImGui::IsWindowAppearing())
                {
                    m_pickerFilter[0] = 0;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##search", "Search bones", m_pickerFilter, sizeof(m_pickerFilter));
                if (bones.empty())
                    ImGui::TextDisabled("No skinned mesh on the object above, or below it.");
                for (const std::string& bone : bones)
                    if (ContainsIgnoringCase(bone, m_pickerFilter) && ImGui::Selectable(bone.c_str(), !field.mixed && bone == value) && bone != value)
                    {
                        m_valueGestureOpen = false;
                        setValue(bone);
                    }
                ImGui::EndCombo();
            }
            if (!field.mixed && !value.empty() && !bones.empty() && std::find(bones.begin(), bones.end(), value) == bones.end())
                ImGui::SetItemTooltip("Its skeleton has no bone of this name: the socket stays where its Transform puts it.");
            if ((ImGui::IsItemHovered() || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("field");
            if (ImGui::BeginPopup("field"))
            {
                if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                    setValue(Json::Value());
                FieldClipboardMenu(field, [&](const Json::Value& pasted) { setValue(pasted); });
                ImGui::EndPopup();
            }
            ImGui::PopID();
            return;
        }

        // A Shader field (decision 0006): the shaders that fit, the component's own first. Picking one
        // is its own undo step; the settings below follow the shader.
        if (field.kind == FieldKind::Shader)
        {
            const std::string fits = field.spec ? field.spec->choices : "";
            const std::vector<std::pair<std::string, Guid>> choices = m_viewer.ShaderChoices(fits);
            Guid current = Viewer::OwnShaderOf(component.type);
            if (field.value.isString() && !field.value.asString().empty())
                if (const std::optional<Guid> guid = Guid::Parse(field.value.asString()))
                    current = *guid;
            // (A component with no shader of its own, a Post Shader, can have none.)
            const bool mayBeNone = Viewer::OwnShaderOf(component.type).IsNull();
            std::string shown = field.mixed ? std::string(widgets::kMixedValue)
                : current.IsNull() ? std::string("None")
                                   : std::string("Missing (") + current.ToString().substr(0, 8) + "...)";
            for (const auto& [name, guid] : choices)
                if (!field.mixed && guid == current)
                    shown = name;
            if (labelHovered && field.spec && field.spec->tooltip[0])
            {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
                ImGui::TextUnformatted(field.spec->tooltip);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##value", shown.c_str()))
            {
                if (mayBeNone && ImGui::Selectable("None", !field.mixed && current.IsNull()) && !current.IsNull())
                {
                    m_valueGestureOpen = false;
                    setValue(std::string());
                }
                if (mayBeNone && choices.empty())
                    ImGui::TextDisabled("(no shader in this project fits: one with `model %s`)", fits.c_str());
                for (const auto& [name, guid] : choices)
                    if (ImGui::Selectable(name.c_str(), !field.mixed && guid == current) && guid != current)
                    {
                        m_valueGestureOpen = false;
                        setValue(guid.ToString());
                    }
                ImGui::EndCombo();
            }
            if ((ImGui::IsItemHovered() || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("field");
            if (ImGui::BeginPopup("field"))
            {
                if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                    setValue(Json::Value());
                FieldClipboardMenu(field, [&](const Json::Value& pasted) { setValue(pasted); });
                ImGui::EndPopup();
            }
            // The shader's presets (its header's [Preset] lines): a row of its own; choosing one sets
            // every field it names on every selected instance, one undo step (K4b-4).
            const std::vector<Viewer::ShaderPresetFields> presets = field.mixed ? std::vector<Viewer::ShaderPresetFields>{}
                                                                                 : m_viewer.ShaderPresetsOf(component.type, current);
            if (!presets.empty())
            {
                widgets::PropertyLabel("Preset");
                ImGui::SetItemTooltip("Sets this shader's settings to a starting point (several at once, one undo step); "
                                      "change any of them after.");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##preset", "Choose a preset..."))
                {
                    for (const Viewer::ShaderPresetFields& preset : presets)
                        if (ImGui::Selectable(preset.label.c_str()))
                        {
                            std::vector<OverrideCommand::Change> changes;
                            for (const std::string& selected : m_scene->Selection())
                            {
                                const flecs::entity other = document.Find(selected);
                                if (!other)
                                    continue;
                                for (const auto& [name, value] : preset.fields)
                                {
                                    std::string componentId;
                                    Json::Value prefabValue;
                                    if (!FindField(other, component.type, name, componentId, prefabValue))
                                        continue;
                                    const bool added = SceneDocument::AddedComponents(other).count(componentId) != 0;
                                    changes.push_back({ selected, componentId, name, added || value != prefabValue ? value : Json::Value() });
                                }
                            }
                            m_valueGestureOpen = false;
                            if (!changes.empty())
                                Execute(std::make_unique<OverrideCommand>(std::move(changes), "Preset: " + preset.label));
                        }
                    ImGui::EndCombo();
                }
            }
            ImGui::PopID();
            return;
        }

        // A value component's field (Height Fog): a number, a colour, a switch or a choice. A drag
        // (or the colour picker held) is one undo step; right-click reverts; hover explains.
        if (field.kind == FieldKind::Number || field.kind == FieldKind::Colour || field.kind == FieldKind::Toggle
            || field.kind == FieldKind::Whole || field.kind == FieldKind::Choice || field.kind == FieldKind::Vector)
        {
            const ValueField* spec = field.spec;
            if (labelHovered && spec && spec->tooltip[0])
            {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
                ImGui::TextUnformatted(spec->tooltip);
                ImGui::PopTextWrapPos();
                if (field.overridden && !field.prefabMixed)
                {
                    Json::StreamWriterBuilder writer;
                    writer["indentation"] = "";
                    ImGui::TextDisabled("Prefab value: %s", Json::writeString(writer, field.prefabValue).c_str());
                }
                ImGui::EndTooltip();
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, field.mixed);
            bool edited = false;
            Json::Value next;
            if (field.kind == FieldKind::Toggle)
            {
                bool on = field.value.isBool() ? field.value.asBool() : false;
                if (ImGui::Checkbox("##value", &on))
                {
                    next = on;
                    edited = true;
                }
            }
            else if (field.kind == FieldKind::Number)
            {
                float v = field.value.isNumeric() ? field.value.asFloat() : 0.f;
                if (ImGui::DragFloat("##value", &v, spec ? spec->speed : 0.01f, spec ? spec->min : 0.f, spec ? spec->max : 0.f,
                        field.mixed ? widgets::kMixedValue : (spec ? spec->format : "%.3f"), ImGuiSliderFlags_AlwaysClamp))
                {
                    next = v;
                    edited = true;
                }
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                    m_wantCursorLock = true;
            }
            else if (field.kind == FieldKind::Whole)
            {
                int v = field.value.isNumeric() ? field.value.asInt() : 0;
                if (ImGui::DragInt("##value", &v, spec ? spec->speed : 0.1f, spec ? int(spec->min) : 0, spec ? int(spec->max) : 0,
                        field.mixed ? widgets::kMixedValue : (spec ? spec->format : "%d"), ImGuiSliderFlags_AlwaysClamp))
                {
                    next = v;
                    edited = true;
                }
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                    m_wantCursorLock = true;
            }
            else if (field.kind == FieldKind::Vector)
            {
                // Three numbers (a project component's position or direction, gameplay G3), X Y Z.
                float v[3] = { 0.f, 0.f, 0.f };
                if (field.value.isArray() && field.value.size() == 3)
                    for (Json::ArrayIndex i = 0; i < 3; ++i)
                        v[i] = field.value[i].asFloat();
                if (ImGui::DragFloat3("##value", v, spec ? spec->speed : 0.01f, 0.f, 0.f, field.mixed ? widgets::kMixedValue : "%.3f"))
                {
                    next = Json::Value(Json::arrayValue);
                    for (float c : v)
                        next.append(c);
                    edited = true;
                }
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
                    m_wantCursorLock = true;
            }
            else if (field.kind == FieldKind::Choice && spec && spec->upToGlobalBounces)
            {
                // Bounce counts up to the global Bounces (Edit > Graphics Settings), that one marked "(global)" and
                // stored as Global (so it follows the global one), higher ones greyed out (the author,
                // 2026-10-22: "Only list bounce counts as selectable up to the global setting, denote it
                // as the global setting, and grey out any that are higher").
                const int global = int(m_viewer.MaxBounces());
                const std::string stored = field.value.isString() ? field.value.asString() : std::string("Global");
                const int set = stored == "Global" ? 0 : std::atoi(stored.c_str());
                const int shown = set == 0 || set >= global ? global : set;
                const auto label = [&](int b) { return std::to_string(b) + (b == global ? " (global)" : ""); };
                const std::string current = field.mixed ? std::string(widgets::kMixedValue) : label(shown);
                const std::vector<std::string> names = ChoiceNames(*spec);   // ("Global", then the numbers)
                const int highest = std::max(global, int(names.size()) - 1);
                if (ImGui::BeginCombo("##value", current.c_str()))
                {
                    for (int b = 1; b <= highest; ++b)
                    {
                        const bool above = b > global;
                        const bool storable = b == global || b < int(names.size());   // (a global past the list's numbers: --bounces)
                        if (ImGui::Selectable(label(b).c_str(), !field.mixed && b == shown,
                                above || !storable ? ImGuiSelectableFlags_Disabled : ImGuiSelectableFlags_None))
                        {
                            next = b == global ? Json::Value("Global") : Json::Value(std::to_string(b));
                            edited = true;
                            m_valueGestureOpen = false;
                        }
                        if (above && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            ImGui::SetTooltip("More than the global Bounces (Edit > Graphics Settings > Bounces, %d): raise that first.", global);
                    }
                    ImGui::EndCombo();
                }
            }
            else if (field.kind == FieldKind::Choice)
            {
                // A list, as Unity's enum fields; picking one is its own undo step.
                const std::vector<std::string> names = spec ? ChoiceNames(*spec) : std::vector<std::string>();
                const std::string current = field.mixed ? std::string(widgets::kMixedValue) : field.value.asString();
                if (ImGui::BeginCombo("##value", current.c_str()))
                {
                    for (const std::string& name : names)
                        if (ImGui::Selectable(name.c_str(), !field.mixed && name == current))
                        {
                            next = name;
                            edited = true;
                            m_valueGestureOpen = false;
                        }
                    ImGui::EndCombo();
                }
            }
            else
            {
                // Picked as it looks on screen, stored linear (as the material's colours).
                float3 linear(1.f);
                if (field.value.isArray() && field.value.size() == 3)
                    linear = float3(field.value[0].asFloat(), field.value[1].asFloat(), field.value[2].asFloat());
                float3 shown = LinearToDisplay(linear);
                if (widgets::ColorField("##value", &shown.x))
                {
                    const float3 back = DisplayToLinear(shown);
                    next = Json::Value(Json::arrayValue);
                    next.append(back.x);
                    next.append(back.y);
                    next.append(back.z);
                    edited = true;
                }
            }
            ImGui::PopItemFlag();
            if (edited)
            {
                if (!m_valueGestureOpen)
                {
                    ++m_gesture;
                    m_valueGestureOpen = true;
                }
                setValue(next, m_gesture);
            }
            if ((ImGui::IsItemHovered() || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("field");
            if (ImGui::BeginPopup("field"))
            {
                if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                    setValue(Json::Value());
                FieldClipboardMenu(field, [&](const Json::Value& pasted) { setValue(pasted); });
                ThemeLinkMenu(component, field);
                ImGui::EndPopup();
            }
            ImGui::PopID();
            return;
        }

        // An object field (UI U3b: a project component's ray::Object or ray::Ref<T>): an object dragged
        // in from the Hierarchy, shown by its name. Saved as a reference (SceneDocument::ReferenceTo):
        // inside the same instance, its part ("~/..."), so each copy of a prefab points at its own.
        if (field.kind == FieldKind::ObjectRef)
        {
            const flecs::entity owner = document.Find(m_scene->Selection().back());
            const std::string reference = field.value.isString() ? field.value.asString() : std::string();
            const flecs::entity target = document.Referenced(owner, reference);
            const char* wants = field.spec && field.spec->choices ? field.spec->choices : "";
            const std::string shown = field.mixed ? std::string(widgets::kMixedValue)
                : reference.empty()            ? std::string(wants[0] ? "None (" : "None") + (wants[0] ? std::string(LabelOfType(wants)) + ")" : "")
                : target                       ? SceneDocument::NameOf(target)
                                               : std::string("(missing)");
            const widgets::AssetFieldClick click = widgets::AssetField("value", shown.c_str());
            const bool fieldHovered = ImGui::IsItemHovered();
            // Dropped from the Hierarchy: taken if it has the component the field wants.
            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kInstancePayload))
                {
                    const std::string address(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                    const flecs::entity dropped = document.Find(address);
                    if (dropped && wants[0] && !HasComponentNamed(dropped, wants))
                        log::warning("%s has no %s: the field takes only objects with one.", SceneDocument::NameOf(dropped).c_str(),
                            LabelOfType(wants));
                    else if (dropped)
                        setValue(Json::Value(document.ReferenceTo(owner, dropped)));
                }
                // A file from the Explorer (a prefab looks like an object, but isn't in the scene until
                // placed or spawned: 2026-11-12, "Very confusing ... because hierarchy and
                // explorer game objects look the same"): taken only to say what the field wants.
                else if (const ImGuiPayload* asset = ImGui::AcceptDragDropPayload(kAssetPayload))
                {
                    const std::string dropped(static_cast<const char*>(asset->Data), size_t(asset->DataSize));
                    log::warning("%s is a file, not an object in the scene: %s takes an object from the Hierarchy. "
                                 "For a prefab to make copies of while playing, use a ray::PrefabRef field.",
                        dropped.c_str(), field.label.c_str());
                }
                ImGui::EndDragDropTarget();
            }
            const std::string fieldKey = m_scene->Selection().back() + "|" + component.type + (component.added ? "+" : "") + "|" + field.name;
            if (click == widgets::AssetFieldClick::Field)
            {
                m_selectedAssetField = fieldKey;
                if (target)
                    PingInHierarchy(document.AddressOf(target));   // (shown and flashed, as an asset field shows its asset)
            }
            if (m_selectedAssetField == fieldKey)
            {
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
                    ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kEditorAccent,
                        ImGui::GetStyle().FrameRounding, 1.5f * m_scale);
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput
                    && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)))
                    setValue(Json::Value(""));
            }
            if (fieldHovered || labelHovered)
                ImGui::SetTooltip("%s", wants[0] ? ("Drag an object with a " + std::string(LabelOfType(wants)) + " here from the Hierarchy. Delete clears it.").c_str()
                                                 : "Drag an object here from the Hierarchy. Delete clears it.");
            if ((fieldHovered || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                ImGui::OpenPopup("field");
            if (ImGui::BeginPopup("field"))
            {
                if (ImGui::MenuItem("None", nullptr, false, !reference.empty()))
                    setValue(Json::Value(""));
                if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                    setValue(Json::Value());
                FieldClipboardMenu(field, [&](const Json::Value& pasted) { setValue(pasted); });
                ImGui::EndPopup();
            }
            ImGui::PopID();
            return;
        }

        const AssetType wanted = field.kind == FieldKind::MeshAsset || field.kind == FieldKind::ClipAsset ? AssetType::Mesh
            : field.kind == FieldKind::TextureAsset || field.kind == FieldKind::HeightmapAsset ? AssetType::Texture
            : field.kind == FieldKind::PrefabAsset                                             ? AssetType::Prefab
            : field.kind == FieldKind::SceneAsset                                              ? AssetType::Scene
            : field.kind == FieldKind::SoundAsset                                              ? AssetType::Sound
            : field.kind == FieldKind::LookupAsset                                             ? AssetType::Lookup
            : field.kind == FieldKind::FontAsset                                               ? AssetType::Font
                                                                : AssetType::Material;
        const widgets::AssetFieldClick click = widgets::AssetField("value", field.mixed ? widgets::kMixedValue : AssetLabel(field.value).c_str());
        const bool fieldHovered = ImGui::IsItemHovered();
        // Clicking the box selects the field, as Unity's object field: outlined, and Delete or
        // Backspace (with the Inspector focused) sets it to None on every selected instance.
        const std::string fieldKey = m_scene->Selection().back() + "|" + component.type + (component.added ? "+" : "") + "|" + field.name;
        if (click == widgets::AssetFieldClick::Field)
        {
            m_selectedAssetField = fieldKey;
        }
        if (m_selectedAssetField == fieldKey)
        {
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kEditorAccent,
                    ImGui::GetStyle().FrameRounding, 1.5f * m_scale);
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput
                && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)))
                setValue(Json::Value(""));   // None (the prefab's own None takes the override out)
        }
        // Clicking the box shows the asset in the Explorer, as Unity pings it.
        if (click == widgets::AssetFieldClick::Field && field.value.isString() && !field.value.asString().empty())
            if (const std::optional<Guid> guid = Guid::Parse(field.value.asString()))
                RevealAsset(field.kind == FieldKind::ClipAsset ? m_viewer.ClipFile(*guid) : m_viewer.AssetPath(*guid));
        if ((fieldHovered || labelHovered) && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
            ImGui::OpenPopup("field");

        // Hover: the full path, and what the prefab has when this differs.
        if (fieldHovered || labelHovered)
        {
            ImGui::BeginTooltip();
            if (field.spec && field.spec->tooltip[0])   // (a value component's asset field: the Sky's Material)
            {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.f);
                ImGui::TextUnformatted(field.spec->tooltip);
                ImGui::PopTextWrapPos();
            }
            if (field.mixed)
                ImGui::TextUnformatted("The selected instances have different values.");
            const std::string value = field.value.isString() ? field.value.asString() : std::string();
            const std::optional<Guid> guid = value.empty() ? std::nullopt : Guid::Parse(value);
            if (!field.mixed && field.kind == FieldKind::ClipAsset)
                ImGui::TextUnformatted(guid ? (m_viewer.ClipFile(*guid).empty() ? value.c_str()
                                                                                 : (AssetLabel(field.value) + " in " + m_viewer.ClipFile(*guid)).c_str())
                                            : "None");
            else if (!field.mixed)
                ImGui::TextUnformatted(guid ? (m_viewer.AssetPath(*guid).empty() ? value.c_str() : m_viewer.AssetPath(*guid).c_str()) : "None");
            if (field.overridden)
                ImGui::TextDisabled("Prefab value: %s", field.prefabMixed ? "differs between the prefabs" : AssetLabel(field.prefabValue).c_str());
            // Which level set the value the prefab gives it (a Wall overriding its torch's material).
            if (const flecs::entity active = m_scene->ActiveInstance(); active && !component.added && !field.mixed)
                if (const std::string origin = FieldOrigin(active, component.componentId, field.name); !origin.empty())
                    ImGui::TextDisabled("The prefab's value is set in %s.", origin.c_str());
            if (component.added)
                ImGui::TextDisabled("Added on this instance: not in its prefab.");
            ImGui::EndTooltip();
        }

        // Drop an asset of the right kind from the Explorer onto the field.
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload, ImGuiDragDropFlags_AcceptBeforeDelivery))
            {
                const std::string path(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
                const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(path) : nullptr;
                if (payload->IsDelivery())
                {
                    // (A Clip field: a mesh file dropped gives its first clip.)
                    if (record && record->type == wanted && field.kind == FieldKind::ClipAsset)
                    {
                        const std::vector<std::pair<std::string, Guid>> clips = m_viewer.ClipsIn(record->guid);
                        if (!clips.empty())
                            setValue(clips.front().second.ToString());
                        else
                            log::warning("%s has no animations to put in %s.", path.c_str(), field.label.c_str());
                    }
                    else if (record && record->type == wanted)
                        setValue(record->guid.ToString());
                    else
                        log::warning("%s can't go in %s: it takes a %s.", path.c_str(), field.label.c_str(), AssetTypeName(wanted));
                }
            }
            // A Material Preview from the Hierarchy, on a material field: its material.
            else if (wanted == AssetType::Material)
                if (const std::string material = PreviewedMaterialDragged(); !material.empty())
                    if (ImGui::AcceptDragDropPayload(kInstancePayload))
                        if (const AssetRecord* record = m_viewer.Assets() ? m_viewer.Assets()->FindByPath(material) : nullptr)
                            setValue(record->guid.ToString());
            ImGui::EndDragDropTarget();
        }

        if (click == widgets::AssetFieldClick::Picker)
        {
            m_pickerFilter[0] = 0;
            ImGui::OpenPopup("picker");
        }
        if (ImGui::BeginPopup("picker"))
        {
            // Unity's object picker: every asset of the right kind, with a search box.
            ImGui::SetNextItemWidth(260.f * m_scale);
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            if (ImGui::InputTextWithHint("##search", "Search", m_pickerFilter, sizeof(m_pickerFilter)) || ImGui::IsWindowAppearing())
                m_pickerCursor = -1;
            // Esc closes the picker, even while typing in its search box (which would otherwise
            // take the key just to stop typing).
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, ImGuiKeyOwner_Any))
                ImGui::CloseCurrentPopup();
            DrawPickerScope(wanted);
            ImGui::BeginChild("assets", ImVec2(260.f * m_scale, 220.f * m_scale));
            widgets::PickerKeys keys(m_pickerCursor);
            if ((field.kind == FieldKind::MaterialAsset || field.kind == FieldKind::TextureAsset || field.kind == FieldKind::PrefabAsset
                    || field.kind == FieldKind::SceneAsset || field.kind == FieldKind::LookupAsset || field.kind == FieldKind::ClipAsset
                    || field.kind == FieldKind::FontAsset || field.kind == FieldKind::SoundAsset
                    || (field.kind == FieldKind::MeshAsset && field.spec))   // (a Collision Mesh can be none; a Static Mesh's can't)
                && [&] {
                       const int lit = keys.Next();
                       return ImGui::Selectable(field.kind == FieldKind::MaterialAsset ? "None (the mesh's own)"
                                                : field.kind == FieldKind::FontAsset ? "None (Inter, the engine's own)" : "None",
                                  !field.mixed && AssetLabel(field.value) == "None", lit) || keys.Enter();
                   }())
            {
                setValue("");
                ImGui::CloseCurrentPopup();
            }
            // (A Clip field: every clip of the project's mesh files, by name, its file beside it.)
            if (field.kind == FieldKind::ClipAsset)
                for (const ProjectContent::ClipChoice& choice : m_viewer.ClipChoices())
                {
                    if (!ContainsIgnoringCase(choice.name, m_pickerFilter) && !ContainsIgnoringCase(choice.path, m_pickerFilter))
                        continue;
                    const bool chosen = field.value.isString() && field.value.asString() == choice.guid.ToString();
                    ImGui::PushID(choice.guid.ToString().c_str());
                    const int lit = keys.Next();
                    if (ImGui::Selectable(choice.name.c_str(), chosen, lit) || keys.Enter())
                    {
                        setValue(choice.guid.ToString());
                        ImGui::CloseCurrentPopup();
                    }
                    char length[32] = "";
                    if (choice.seconds > 0.f)
                        std::snprintf(length, sizeof(length), ", %.2f s", choice.seconds);
                    ImGui::SetItemTooltip("%s%s", choice.path.c_str(), length);
                    ImGui::PopID();
                }
            if (const AssetDatabase* assets = field.kind == FieldKind::ClipAsset ? nullptr : m_viewer.Assets())
                for (const auto& [path, guid] : assets->Paths())
                {
                    const AssetRecord* record = assets->Find(guid);
                    if (!record || record->type != wanted)
                        continue;
                    if (!ContainsIgnoringCase(path, m_pickerFilter) || PickerHides(path, wanted))
                        continue;
                    const bool chosen = field.value.isString() && field.value.asString() == guid.ToString();
                    const int lit = keys.Next();
                    if (widgets::PickerRow(path, chosen, lit) || keys.Enter())
                    {
                        setValue(guid.ToString());
                        ImGui::CloseCurrentPopup();
                    }
                }
            ImGui::EndChild();
            ImGui::EndPopup();
        }

        // Right-click the field (or its label): revert, as in Unity.
        if (ImGui::BeginPopup("field"))
        {
            if (ImGui::MenuItem("Revert to Prefab Value", nullptr, false, field.overridden && !component.added))
                setValue(Json::Value());
            FieldClipboardMenu(field, [&](const Json::Value& pasted) { setValue(pasted); });
            if (ImGui::MenuItem("Copy GUID", nullptr, false, field.value.isString() && !field.value.asString().empty()))
                ImGui::SetClipboardText(field.value.asString().c_str());
            ThemeLinkMenu(component, field);   // (a Text's Font)
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    // ---- Console --------------------------------------------------------------------------------

    void Editor::DrawConsole()
    {
        // An error while playing (a system crashed, the game's own Log::Error): the Console's tab brought
        // to the front of its dock, once a Play, without taking the keys from the game (errors go here,
        // not to a box: 2026-11-12).
        const uint32_t errors = m_console.Count(ConsoleLog::Level::Error);
        if (errors < m_playErrorsBefore)
            m_playErrorsBefore = errors;   // (Cleared)
        if (m_playing && !m_consoleRaised && errors > m_playErrorsBefore)
        {
            m_consoleRaised = true;
            if (ImGuiWindow* window = ImGui::FindWindowByName("Console"); window && window->DockNode && window->DockNode->TabBar)
                window->DockNode->TabBar->NextSelectedTabId = window->TabId;
        }
        const bool visible = ImGui::Begin("Console", nullptr, kPanelFlags);
        KeepReachable();
        if (!visible)
        {
            ImGui::End();
            return;
        }
        if (ImGui::Button("Clear"))
            m_console.Clear();
        ImGui::SameLine();
        // Copy: the lines shown (the filters and search apply), for pasting a build error into a chat
        // (2026-11-08: "would be very nice to be able to copy console errors from the editor").
        const bool copyShown = ImGui::Button("Copy");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Copies the lines shown: untick Info and Warnings first to copy only the errors.\n"
                              "Right-click a line to copy just that one.");
        ImGui::SameLine();
        ImGui::Checkbox(("Info " + std::to_string(m_console.Count(ConsoleLog::Level::Info))).c_str(), &m_showInfo);
        ImGui::SameLine();
        ImGui::Checkbox(("Warnings " + std::to_string(m_console.Count(ConsoleLog::Level::Warning))).c_str(), &m_showWarnings);
        ImGui::SameLine();
        ImGui::Checkbox(("Errors " + std::to_string(m_console.Count(ConsoleLog::Level::Error))).c_str(), &m_showErrors);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Search", m_consoleFilter, sizeof(m_consoleFilter));
        ImGui::Separator();

        const std::vector<ConsoleLog::Message> messages = m_console.Snapshot();
        std::vector<const ConsoleLog::Message*> shown;
        for (const ConsoleLog::Message& message : messages)
        {
            const bool levelShown = message.level == ConsoleLog::Level::Info ? m_showInfo
                : message.level == ConsoleLog::Level::Warning              ? m_showWarnings
                                                                           : m_showErrors;
            if (levelShown && ContainsIgnoringCase(message.text, m_consoleFilter))
                shown.push_back(&message);
        }
        if (copyShown)
        {
            std::string text;
            for (const ConsoleLog::Message* message : shown)
                text += message->text + "\n";
            ImGui::SetClipboardText(text.c_str());
        }

        ImGui::BeginChild("messages", ImVec2(0.f, 0.f), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
        const bool atBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.f;
        ImGuiListClipper clipper;
        clipper.Begin(int(shown.size()));
        while (clipper.Step())
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const ConsoleLog::Message& message = *shown[size_t(i)];
                const ImVec4 colour = message.level == ConsoleLog::Level::Error ? ImVec4(1.f, 0.45f, 0.4f, 1.f)
                    : message.level == ConsoleLog::Level::Warning              ? ImVec4(0.95f, 0.78f, 0.35f, 1.f)
                                                                               : ImGui::GetStyle().Colors[ImGuiCol_Text];
                RowShade(i);
                ImGui::PushStyleColor(ImGuiCol_Text, colour);
                ImGui::TextUnformatted(message.text.c_str());
                ImGui::PopStyleColor();
                ImGui::PushID(i);
                if (ImGui::BeginPopupContextItem("copyLine"))
                {
                    if (ImGui::MenuItem("Copy"))
                        ImGui::SetClipboardText(message.text.c_str());
                    ImGui::EndPopup();
                }
                ImGui::PopID();
                if (message.count > 1)
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("(x%u)", message.count);
                }
            }
        // Follow new messages while scrolled to the bottom, as Unity's Console does.
        const uint64_t last = m_console.LastSerial();
        if (last != m_consoleSeen && atBottom)
            ImGui::SetScrollHereY(1.f);
        m_consoleSeen = last;
        ImGui::EndChild();
        ImGui::End();
    }

    // ---- Stats (over the Scene view) ------------------------------------------------------------

    void Editor::DrawSceneStats(const ImVec2& origin, const ImVec2& size)
    {
        // Over the Scene's top right corner (2026-10-20: "I am starting to need some indicator
        // of frametime/framerate in the scene view when maximized"): seen maximized and while playing,
        // scrolling when taller than the view.
        const float pad = 8.f * m_scale;
        const float width = std::min(520.f * m_scale, size.x - 2.f * pad);
        if (width < 120.f * m_scale || size.y < 80.f * m_scale)
            return;
        ImGui::SetCursorScreenPos(ImVec2(origin.x + size.x - width - pad, origin.y + pad));
        ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.f), ImVec2(width, size.y - 2.f * pad));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(18, 20, 24, 215));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.f * m_scale);
        if (ImGui::BeginChild("##sceneStats", ImVec2(width, 0.f),
                ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding))
        {
            // While playing: physics (docs/plans/physics.md, PH1), measured on the CPU each frame: a row
            // of the CPU's list.
            PhysicsLine physicsLine;
            const GameRuntime* runtime = m_viewer.Runtime();
            const bool playing = runtime && runtime->Playing();
            if (playing)
            {
                const PhysicsWorld::Stats& physics = runtime->Physics().LastStats();
                physicsLine = { physics.milliseconds, physics.steps, physics.bodies, physics.moving };
            }
            DrawStatsPanel(m_viewer.Stats(), m_viewer.GetProfiler(), playing ? &physicsLine : nullptr);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    void Editor::DrawPreviewedMaterial(flecs::entity instance)
    {
        // A Material Preview (2026-11-22): the material its Materials hold, itself, to change here: as the
        // Explorer's Inspector shows it (the file changes; every object using it shows the change).
        if (!instance.has<MaterialPreview>())
            return;
        const MaterialSlots* slots = instance.try_get<MaterialSlots>();
        Guid material;
        if (slots)
            for (const auto& [slot, guid] : slots->slots)
                if (!guid.IsNull())
                {
                    material = guid;
                    break;
                }
        const AssetRecord* record = material.IsNull() || !m_viewer.Assets() ? nullptr : m_viewer.Assets()->Find(material);
        if (!record)
        {
            ImGui::TextDisabled("Material Preview: pick a material in its Materials.");
            return;
        }
        ImGui::PushID("previewed");
        if (widgets::ComponentHeader(("Material: " + ToUtf8(FromUtf8(record->path).stem())).c_str(), widgets::Origin::Prefab))
            DrawMaterialInspector(*record);
        ImGui::PopID();
        ImGui::Separator();
    }

    std::string Editor::PreviewedMaterialPath(flecs::entity instance) const
    {
        if (!instance || !instance.has<MaterialPreview>() || !m_viewer.Assets())
            return {};
        if (const MaterialSlots* slots = instance.try_get<MaterialSlots>())
            for (const auto& [slot, guid] : slots->slots)
                if (const AssetRecord* record = guid.IsNull() ? nullptr : m_viewer.Assets()->Find(guid))
                    return record->path;
        return {};
    }

    std::string Editor::PreviewedMaterialDragged() const
    {
        // A Hierarchy row being dragged that is a Material Preview (2026-11-22: "dragging those onto the prefab
        // material slots should populate its materials"): its material's path; else empty.
        const ImGuiPayload* payload = ImGui::GetDragDropPayload();
        if (!payload || !payload->IsDataType(kInstancePayload) || !m_scene)
            return {};
        const std::string id(static_cast<const char*>(payload->Data), size_t(payload->DataSize));
        return PreviewedMaterialPath(m_scene->Document().Find(id));
    }
}
