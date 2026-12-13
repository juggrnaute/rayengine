// RayEngine - prefab edit mode's model.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/PrefabStage.h"

#include <unordered_map>

namespace ray
{
    PrefabStage::PrefabStage(SceneWorld& world, SceneDocument& stage, SceneDocument* scene, const Guid& prefab, const std::string& path,
        const PrefabFileData& data, WriteFile write, CountElsewhere countElsewhere)
        : m_world(&world), m_stage(&stage), m_scene(scene), m_prefab(prefab), m_path(path), m_data(data), m_write(std::move(write)),
          m_countElsewhere(std::move(countElsewhere))
    {
        m_stage->SetPrefab(m_prefab, m_path, m_data);
        RebuildPreview();
    }

    void PrefabStage::RebuildPreview()
    {
        // The same ID every time, at the origin: the prefab's own view of itself.
        if (flecs::entity preview = m_stage->FindInstance(m_previewId))
            m_stage->RemoveInstance(preview);
        SceneDocument::Snapshot snapshot;
        snapshot.data.id = m_previewId;
        snapshot.data.prefab = m_prefab;
        snapshot.data.prefabPath = m_path;
        m_stage->RestoreInstance(snapshot);
        m_world->UpdateTransforms();
    }

    std::vector<PrefabStage::SceneEdits> PrefabStage::Apply(const PrefabFileData& data, std::string* report)
    {
        const PrefabDeletion deletion = DiffPrefabs(m_data, data);
        m_data = data;
        m_stage->SetPrefab(m_prefab, m_path, m_data);
        RebuildPreview();

        // What a deletion takes away in the open scene (counted before it goes) and elsewhere.
        std::vector<SceneEdits> before;
        size_t count = 0, files = 0;
        if (!deletion.Empty() && m_scene)
        {
            // Scene lines hung inside other lines, by what they hang under (relative to that line).
            std::unordered_map<std::string, std::vector<std::string>> hung;
            for (flecs::entity line : m_scene->InstancesInOrder())
            {
                const std::string parent = m_scene->ParentAddress(line);
                const size_t slash = parent.find('/');
                if (slash != std::string::npos)
                    hung[parent.substr(0, slash)].push_back(parent.substr(slash + 1));
            }
            size_t here = 0;
            for (flecs::entity line : m_scene->InstancesInOrder())
            {
                const InstanceInfo& info = line.get<InstanceInfo>();
                const auto parents = hung.find(info.id);
                const InstanceEdits edits = m_scene->GetEdits(line);
                const size_t n = m_scene->CountDeletedReferences(m_prefab, deletion, info.prefab, edits,
                    parents != hung.end() ? parents->second : std::vector<std::string>());
                if (line.has<InstanceDetails>())
                    before.push_back({ info.id, edits });
                here += n;
            }
            count += here;
            files += here > 0 ? 1 : 0;
        }
        if (!deletion.Empty() && m_countElsewhere)
        {
            size_t elsewhereFiles = 0;
            count += m_countElsewhere(m_prefab, deletion, elsewhereFiles);
            files += elsewhereFiles;
        }
        if (report)
            *report = count == 0 ? std::string()
                : "Removes " + std::to_string(count) + " override" + (count == 1 ? "" : "s") + " in " + std::to_string(files) + " scene"
                    + (files == 1 ? "" : "s") + " and prefabs (undo brings them back)";

        if (!m_autoSave)
        {
            m_unsaved = true;
            return {};
        }
        if (m_write)
            m_write(m_prefab, m_path, m_data);
        m_unsaved = false;
        if (!m_scene)
            return {};
        m_scene->SetPrefab(m_prefab, m_path, m_data);
        // Only the lines whose changes this took away are kept, for undo.
        std::vector<SceneEdits> changed;
        for (SceneEdits& line : before)
            if (const flecs::entity entity = m_scene->FindInstance(line.id))
            {
                const InstanceEdits now = m_scene->GetEdits(entity);
                if (now.overrides != line.edits.overrides || now.added != line.edits.added || now.removed != line.edits.removed)
                    changed.push_back(std::move(line));
            }
        m_sceneChanged = m_sceneChanged || !changed.empty();
        return changed;
    }

    void PrefabStage::RestoreSceneEdits(const std::vector<SceneEdits>& edits)
    {
        if (!m_scene)
            return;
        for (const SceneEdits& line : edits)
            if (const flecs::entity entity = m_scene->FindInstance(line.id))
                m_scene->SetEdits(entity, line.edits);
        m_sceneChanged = m_sceneChanged || !edits.empty();
    }

    bool PrefabStage::Save()
    {
        if (m_write && !m_write(m_prefab, m_path, m_data))
            return false;
        m_unsaved = false;
        if (m_scene)
            m_scene->SetPrefab(m_prefab, m_path, m_data);
        return true;
    }

    std::vector<std::string> PrefabStage::RemapSelection(const std::vector<std::string>& selection) const
    {
        // A line placed inside the preview became a part of it under its own ID.
        std::vector<std::string> out;
        for (const std::string& address : selection)
        {
            const size_t slash = address.find('/');
            const std::string first = slash == std::string::npos ? address : address.substr(0, slash);
            out.push_back(first == m_previewId ? address : m_previewId + "/" + address);
        }
        return out;
    }

    std::unique_ptr<Command> PrefabStage::Bake(EditorScene& scene, std::string& error)
    {
        const flecs::entity preview = Preview();
        if (!preview)
            return nullptr;
        PrefabFileData next;
        if (!m_stage->FoldIntoPrefab(preview, m_data, next, error))
        {
            RebuildPreview();   // nothing half-applied
            return nullptr;
        }
        if (FormatPrefabFile(next) == FormatPrefabFile(m_data))
        {
            // Nothing of the prefab's (the root moved, say: that's each instance's): back to clean.
            if (preview.has<InstanceDetails>() || !m_stage->Descendants(preview).empty())
                RebuildPreview();
            return nullptr;
        }
        const std::vector<std::string> selectionBefore = scene.Selection();
        const std::vector<std::string> selectionAfter = RemapSelection(selectionBefore);
        const PrefabFileData before = m_data;
        std::string report;
        std::vector<SceneEdits> sceneBefore = Apply(next, &report);
        auto command = std::make_unique<PrefabEditCommand>(*this, "Edit " + m_stage->PrefabName(m_prefab), before, next, selectionBefore,
            selectionAfter, true);
        command->SetApplied(std::move(sceneBefore), std::move(report));
        scene.SetSelection(selectionAfter);
        return command;
    }

    std::unique_ptr<Command> PrefabStage::Edit(const std::string& name, const PrefabFileData& next, std::vector<std::string> selectionAfter)
    {
        return std::make_unique<PrefabEditCommand>(*this, name, m_data, next, std::vector<std::string>(), std::move(selectionAfter), false);
    }

    // ---- PrefabEditCommand --------------------------------------------------------------------

    Json::Value PrefabEditCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "editPrefab";
        value["prefab"] = m_stage->PrefabGuid().ToString();
        value["path"] = m_stage->Path();
        return value;
    }

    bool PrefabEditCommand::Do(EditorScene& scene)
    {
        if (!m_applied && m_selectionBefore.empty())
            m_selectionBefore = scene.Selection();
        m_applied = false;
        m_sceneBefore = m_stage->Apply(m_after, &m_report);
        scene.SetSelection(m_selectionAfter);
        scene.DropMissingFromSelection();
        return true;
    }

    void PrefabEditCommand::Undo(EditorScene& scene)
    {
        m_stage->Apply(m_before);
        m_stage->RestoreSceneEdits(m_sceneBefore);
        scene.SetSelection(m_selectionBefore);
        scene.DropMissingFromSelection();
    }
}
