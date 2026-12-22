// RayEngine - prefab edit mode in the editor (Milestone 1, step 8a): opening and leaving, the
// breadcrumb bar, baking the preview's edits into the prefab, and the prefab's own structural
// edits. The model (what a bake or an edit does to the files and the scene) is PrefabStage.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "SystemWords.h"

#include "Viewer.h"
#include "editor/EditorTheme.h"
#include "editor/EditorWidgets.h"

#include <donut/core/log.h>
#include <imgui_internal.h>
#include <algorithm>

using namespace donut;
using namespace donut::math;

namespace ray
{
    void Editor::OpenPrefab(const Guid& prefab)
    {
        if (!m_scene && !InPrefabMode())
            return;
        const std::string path = m_viewer.AssetPath(prefab);
        if (path.empty() || !BuiltinPrefabName(prefab).empty())
        {
            log::warning("That prefab has no file in the project to open.");
            return;
        }
        if (InPrefabMode())
        {
            if (m_prefabStage->PrefabGuid() == prefab)
                return;
            BakePrefabEdits(true);
            if (PrefabUnsaved())
            {
                log::warning("Save %s first (" RAY_CTRL "+S), or turn Auto Save back on, before opening another prefab.",
                    m_prefabStage->Path().c_str());
                return;
            }
            m_sceneChangedByPrefab = m_prefabStage->TakeSceneChanged() || m_sceneChangedByPrefab;
            m_prefabStage.reset();
        }
        else
        {
            // The scene's editor state waits aside until prefab mode is left.
            m_sceneStash = std::move(m_scene);
            m_historyStash = std::move(m_history);
            m_history = CommandHistory();
            m_sceneChangedByPrefab = false;
        }

        OpenPrefabAgain(prefab);
        if (InPrefabMode())
            log::info("Prefab mode: %s%s", path.c_str(), m_prefabAutoSave ? " (Auto Save on)" : "");
    }

    void Editor::RequestLeavePrefab(size_t levels)
    {
        if (!InPrefabMode())
            return;
        BakePrefabEdits(true);
        if (PrefabUnsaved())
        {
            m_pending = Pending::LeavePrefab;
            m_leaveLevels = levels;
            m_openPrompt = true;
            return;
        }
        LeavePrefab(levels);
    }

    void Editor::LeavePrefab(size_t levels)
    {
        if (!InPrefabMode())
            return;
        BakePrefabEdits(true);
        m_sceneChangedByPrefab = m_prefabStage->TakeSceneChanged() || m_sceneChangedByPrefab;
        m_prefabStage.reset();
        levels = std::min(levels, m_prefabTrail.size());
        m_prefabTrail.resize(m_prefabTrail.size() - levels);
        if (!m_prefabTrail.empty())
        {
            // Back to an outer prefab: opened again (its stage is made anew).
            const PrefabLevel outer = m_prefabTrail.back();
            m_prefabTrail.pop_back();
            m_scene.reset();   // (the stage's; the scene's waits aside)
            OpenPrefabAgain(outer.guid);
            return;
        }
        m_viewer.CloseStage();
        m_scene = std::move(m_sceneStash);
        m_history = std::move(m_historyStash);
        m_historyStash = CommandHistory();
        if (m_sceneChangedByPrefab)
            m_history.MarkUnsaved();   // the prefab's deletions took overrides from the scene
        m_sceneChangedByPrefab = false;
        if (m_scene)
            m_scene->SetSelection(m_scene->Selection());   // same IDs: views of them refresh
        m_entriesVersion = 0;
        m_hierarchyDirty = true;
        m_renamingInstance.clear();
        log::info("Prefab mode closed.");
    }

    void Editor::OpenPrefabAgain(const Guid& prefab)
    {
        // The stage for one prefab, the scene's editor state already aside: a fresh stage document
        // with the preview, its own selection and undo history.
        m_prefabStage.reset();
        const std::string path = m_viewer.AssetPath(prefab);
        PrefabFileData data;
        SceneDocument* stage = !path.empty() && m_viewer.ReadPrefabFile(path, data) ? m_viewer.OpenStage() : nullptr;
        if (!stage)
        {
            log::error("Couldn't open %s in prefab mode (see the Console above); back to the scene.", path.c_str());
            m_prefabTrail.clear();
            m_viewer.CloseStage();
            AbandonPrefabMode();
            return;
        }
        m_prefabStage = std::make_unique<PrefabStage>(m_viewer.World(), *stage, m_viewer.Document(), prefab, path, data,
            [this](const Guid& written, const std::string& file, const PrefabFileData& version) {
                if (!m_viewer.WritePrefabFile(file, version))
                    return false;
                m_touchedAssets.push_back(file);
                NoteDraftEdited(written);   // (an import's draft edited in prefab mode: its materials carried into a remake)
                return true;
            },
            [this](const Guid& guid, const PrefabDeletion& deletion, size_t& files) {
                return m_viewer.CountDeletedReferences(guid, deletion, files);
            });
        m_prefabStage->SetAutoSave(m_prefabAutoSave);
        for (const std::string& warning : stage->TakeWarnings())
            log::warning("Prefab mode: %s", warning.c_str());
        m_scene = std::make_unique<EditorScene>(m_viewer.World(), *stage);
        m_scene->SetSelection({ m_prefabStage->PreviewId() });
        m_history.Clear();
        m_bakeMark = 0;
        m_prefabTrail.push_back({ prefab, path });
        m_entriesVersion = 0;
        m_expanded.clear();
        m_expanded.insert(m_prefabStage->PreviewId());
        m_hierarchyDirty = true;
        m_renamingInstance.clear();
        m_viewer.FrameStage();
    }

    void Editor::AbandonPrefabMode()
    {
        // The viewer cleared the world (a reload from scratch), stage and all: nothing to bake.
        m_prefabStage.reset();
        m_prefabTrail.clear();
        if (m_sceneStash)
        {
            m_scene = std::move(m_sceneStash);
            m_history = std::move(m_historyStash);
            m_historyStash = CommandHistory();
        }
        m_entriesVersion = 0;
        m_hierarchyDirty = true;
        m_renamingInstance.clear();
    }

    void Editor::BakePrefabEdits(bool force)
    {
        if (!InPrefabMode() || !m_scene)
            return;
        // (The UI view's drags too: baked every frame of one, the prefab was rebuilt each frame and its
        // UI vanished until the mouse let go. 2026-11-09.)
        if (!force && (ImGui::IsAnyItemActive() || m_gizmoDragging || m_drag != Drag::None || m_uiDrag != UiDrag::None))
            return;   // mid-gesture: baked when it ends
        if (!m_previewId.empty())
            return;   // a prefab being dragged in: placed (then baked) when dropped
        SceneDocument& stage = m_prefabStage->StageDocument();
        const std::string& preview = m_prefabStage->PreviewId();
        // Anything placed at the top level (dropped in the Scene, pasted) goes inside the prefab.
        for (flecs::entity line : stage.InstancesInOrder())
            if (line.get<InstanceInfo>().id != preview && stage.ParentAddress(line).empty())
                stage.SetParent(line, preview, true);
        if (!m_history.ChangesSince(m_bakeMark))
        {
            // Only steps that leave the prefab alone (selection, a material edited in the asset
            // Inspector): they stay in the history, and a later bake mustn't fold them away.
            m_bakeMark = m_history.UndoCount();
            return;
        }
        std::string error;
        std::unique_ptr<Command> step = m_prefabStage->Bake(*m_scene, error);
        if (step)
        {
            const std::string report = static_cast<const PrefabEditCommand*>(step.get())->Report();
            if (!report.empty())
                log::warning("%s: %s.", m_prefabStage->Path().c_str(), report.c_str());
            m_history.ReplaceSince(m_bakeMark, std::move(step));
        }
        else
        {
            if (!error.empty())
                log::warning("Prefab mode: %s; that change was undone.", error.c_str());
            m_history.DropSince(m_bakeMark);
        }
        m_bakeMark = m_history.UndoCount();
        m_scene->DropMissingFromSelection();
        m_sceneChangedByPrefab = m_prefabStage->TakeSceneChanged() || m_sceneChangedByPrefab;
    }

    void Editor::SavePrefab()
    {
        if (!InPrefabMode())
            return;
        BakePrefabEdits(true);
        if (m_prefabStage->Save())
            log::info("Saved %s.", m_prefabStage->Path().c_str());
    }

    std::optional<std::string> Editor::PrefabEntityOf(const std::string& address) const
    {
        if (!InPrefabMode())
            return std::nullopt;
        const std::string& preview = m_prefabStage->PreviewId();
        if (address == preview)
            return std::string();
        if (address.rfind(preview + "/", 0) != 0)
            return std::nullopt;
        const std::string key = address.substr(preview.size() + 1);
        if (key.find('/') != std::string::npos || FindPrefabEntity(m_prefabStage->Data(), key) < 0)
            return std::nullopt;   // something a nested prefab (or a variant's base) brings
        return key;
    }

    bool Editor::PrefabModeDelete()
    {
        PrefabFileData next = m_prefabStage->Data();
        std::vector<std::string> names;
        for (const std::string& address : m_scene->Selection())
        {
            const std::optional<std::string> entity = PrefabEntityOf(address);
            const flecs::entity found = m_scene->Document().Find(address);
            const std::string name = found ? SceneDocument::NameOf(found) : address;
            if (!entity)
            {
                log::warning("%s belongs to a nested prefab: switch it off here (" RAY_ALT "+Shift+A), or open that prefab to delete it.",
                    name.c_str());
                continue;
            }
            if (entity->empty())
            {
                log::warning("The prefab's root can't be deleted here (delete the prefab in the Explorer).");
                continue;
            }
            std::string error;
            if (FindPrefabEntity(next, *entity) >= 0 && DeletePrefabEntity(next, *entity, error))
                names.push_back(name);
        }
        if (names.empty())
            return true;
        auto step = m_prefabStage->Edit(names.size() == 1 ? "Delete " + names[0] : "Delete " + std::to_string(names.size()) + " entities",
            next, { m_prefabStage->PreviewId() });
        const PrefabEditCommand* edit = static_cast<const PrefabEditCommand*>(step.get());
        Execute(std::move(step));
        if (!edit->Report().empty())
            log::warning("%s: %s.", m_prefabStage->Path().c_str(), edit->Report().c_str());
        m_bakeMark = m_history.UndoCount();
        return true;
    }

    bool Editor::PrefabModeDuplicate()
    {
        PrefabFileData next = m_prefabStage->Data();
        std::vector<std::string> copies;
        for (const std::string& address : m_scene->Selection())
        {
            const std::optional<std::string> entity = PrefabEntityOf(address);
            if (!entity || entity->empty())
            {
                log::warning("Only the prefab's own children can be duplicated here (not its root, nor what a nested prefab brings).");
                continue;
            }
            std::string error;
            const std::string copy = DuplicatePrefabEntity(next, *entity, error);
            if (!copy.empty())
                copies.push_back(m_prefabStage->PreviewId() + "/" + copy);
        }
        if (copies.empty())
            return true;
        Execute(m_prefabStage->Edit(copies.size() == 1 ? "Duplicate" : "Duplicate " + std::to_string(copies.size()) + " entities", next,
            copies));
        m_bakeMark = m_history.UndoCount();
        return true;
    }

    bool Editor::PrefabModeMove(const std::vector<std::string>& ids, const std::string& parent)
    {
        SceneDocument& stage = m_prefabStage->StageDocument();
        const std::string& preview = m_prefabStage->PreviewId();
        const flecs::entity target = stage.Find(parent.empty() ? preview : parent);
        if (!target || SceneDocument::OwnerOf(target).get<InstanceInfo>().id != preview)
        {
            log::warning("Not moved: in prefab mode things go inside the prefab.");
            return false;
        }
        const std::string fileParent = parent.empty() || parent == preview ? std::string() : parent.substr(preview.size() + 1);
        const affine3 parentWorld = stage.WorldOf(target);
        PrefabFileData next = m_prefabStage->Data();
        std::vector<std::string> moved;
        for (const std::string& id : ids)
        {
            const std::optional<std::string> entity = PrefabEntityOf(id);
            const flecs::entity part = stage.Find(id);
            if (!entity || entity->empty() || !part)
            {
                log::warning("Only the prefab's own children can be moved (not its root, nor what a nested prefab brings).");
                continue;
            }
            // Where it is in the world stays (as Unity's reparenting).
            const affine3 local = stage.WorldOf(part) * inverse(parentWorld);
            float3 position, rotation, scale;
            DecomposeTransform(local, stage.GetPlacement(part).rotationDegrees, position, rotation, scale);
            std::string error;
            if (ReparentPrefabEntity(next, *entity, fileParent, position, rotation, scale, error))
                moved.push_back(id);
            else
                log::warning("Not moved: %s.", error.c_str());
        }
        if (moved.empty())
            return false;
        std::vector<std::string> selection;
        for (const std::string& id : moved)
            selection.push_back(preview + "/" + id.substr(preview.size() + 1));
        Execute(m_prefabStage->Edit(moved.size() == 1 ? "Move" : "Move " + std::to_string(moved.size()) + " entities", next, selection));
        m_bakeMark = m_history.UndoCount();
        m_expanded.insert(parent.empty() ? preview : parent);
        m_hierarchyDirty = true;
        return true;
    }

    void Editor::PrefabModeReorder(const std::string& address, const std::string& moved, const std::string& before)
    {
        const std::optional<std::string> entity = PrefabEntityOf(address);
        if (!entity || moved == before)
            return;
        const int index = FindPrefabEntity(m_prefabStage->Data(), *entity);
        if (index < 0)
            return;
        // Dropped on a header: it takes that component's place (moving down, after it; up, before it).
        std::vector<std::string> order;
        for (const ComponentData& component : m_prefabStage->Data().entities[size_t(index)].components)
            order.push_back(component.id);
        const auto from = std::find(order.begin(), order.end(), moved);
        const auto to = std::find(order.begin(), order.end(), before);
        if (from == order.end() || to == order.end())
            return;
        const bool down = from < to;
        order.erase(from);
        auto at = std::find(order.begin(), order.end(), before);
        order.insert(down ? at + 1 : at, moved);
        PrefabFileData next = m_prefabStage->Data();
        std::string error;
        if (!OrderPrefabComponents(next, *entity, order, error))
        {
            log::warning("Not reordered: %s.", error.c_str());
            return;
        }
        Execute(m_prefabStage->Edit("Reorder Components", next, m_scene->Selection()));
        m_bakeMark = m_history.UndoCount();
    }

    void Editor::DrawPrefabBar()
    {
        // Unity's breadcrumb bar over the Scene view: back, the way in (Scene > Wall > Torch), and
        // Auto Save on the right.
        const float pad = 6.f * m_scale;
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + pad, ImGui::GetCursorPosY() + 4.f * m_scale));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.f * m_scale, 3.f * m_scale));
        if (ImGui::Button("<"))
            RequestLeavePrefab(1);
        ImGui::SetItemTooltip("Back one level (to the scene from the outermost prefab)");
        ImGui::SameLine(0.f, 8.f * m_scale);
        if (ImGui::SmallButton("Scene"))
            RequestLeavePrefab(m_prefabTrail.size());
        ImGui::SetItemTooltip("Back to the scene: %s", m_viewer.OpenScenePath().c_str());
        for (size_t i = 0; i < m_prefabTrail.size(); ++i)
        {
            ImGui::SameLine(0.f, 4.f * m_scale);
            ImGui::TextDisabled(">");
            ImGui::SameLine(0.f, 4.f * m_scale);
            const bool last = i + 1 == m_prefabTrail.size();
            std::string label = ToUtf8(FromUtf8(m_prefabTrail[i].path).stem());
            if (last && PrefabUnsaved())
                label += "*";
            ImGui::PushID(int(i));
            if (last)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, kPrefabTextColour);
                ImGui::TextUnformatted(label.c_str());
                ImGui::PopStyleColor();
            }
            else if (ImGui::SmallButton(label.c_str()))
                RequestLeavePrefab(m_prefabTrail.size() - 1 - i);
            ImGui::SetItemTooltip("%s", m_prefabTrail[i].path.c_str());
            ImGui::PopID();
        }
        // Right side: Auto Save, and Save when it's off.
        const float saveWidth = ImGui::CalcTextSize("Save").x + 16.f * m_scale;
        const float autoWidth = ImGui::GetFrameHeight() + ImGui::CalcTextSize("Auto Save").x + 8.f * m_scale;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12.f * m_scale,
            ImGui::GetWindowContentRegionMax().x - autoWidth - (m_prefabAutoSave ? 0.f : saveWidth + 6.f * m_scale) - pad));
        if (!m_prefabAutoSave)
        {
            ImGui::BeginDisabled(!PrefabUnsaved());
            if (ImGui::Button("Save"))
                SavePrefab();
            ImGui::EndDisabled();
            ImGui::SameLine(0.f, 6.f * m_scale);
        }
        if (ImGui::Checkbox("Auto Save", &m_prefabAutoSave))
        {
            m_prefabStage->SetAutoSave(m_prefabAutoSave);
            if (m_prefabAutoSave && PrefabUnsaved())
                SavePrefab();   // turned on with edits waiting: saved now, as Unity does
        }
        ImGui::SetItemTooltip("On: every edit is saved to the prefab at once and its instances update.\n"
                              "Off: " RAY_CTRL "+S (or Save) saves; leaving asks.");
        ImGui::PopStyleVar();
        ImGui::Separator();
    }
}
