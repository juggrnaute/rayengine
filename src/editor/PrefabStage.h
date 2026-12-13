// RayEngine - prefab edit mode's model (Milestone 1, step 8a), without a window or GPU so it is
// covered by tests.
//
// The prefab is shown as one instance of it (the preview) in a stage document of its own, in the
// same world as the scene (its entities tagged Stage; only they are drawn while the stage is open).
// Edits are made on the preview with the ordinary editor tools; when a gesture ends they are
// "baked": SceneDocument::FoldIntoPrefab turns what the preview changes into the prefab file's next
// version, the preview is made again from it (clean, looking the same), and the step goes in the
// stage's undo history as one PrefabEditCommand (both versions of the file). Structural edits of
// the prefab's own entities (delete, move, duplicate, reorder components) make the next version
// directly. With Auto Save (Unity's default) each version is written to the file at once and the
// scene's instances update; without it, only the stage follows until Save.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/Commands.h"
#include "scene/PrefabEditing.h"

#include <functional>
#include <memory>

namespace ray
{
    class PrefabStage
    {
    public:
        // Writes a version of the prefab to its file (with Auto Save, or on Save). False if it
        // couldn't (the Console says why).
        using WriteFile = std::function<bool(const Guid& guid, const std::string& path, const PrefabFileData& data)>;
        // Counts, outside the open scene (other scenes' files, other prefabs' files), the changes a
        // deletion from this prefab takes away; `files` gets how many files hold any.
        using CountElsewhere = std::function<size_t(const Guid& prefab, const PrefabDeletion& deletion, size_t& files)>;

        // `stage`: an empty document tagged as the stage, with the project's prefabs loaded. `scene`:
        // the open scene's document (may be null: no scene open).
        PrefabStage(SceneWorld& world, SceneDocument& stage, SceneDocument* scene, const Guid& prefab, const std::string& path,
            const PrefabFileData& data, WriteFile write, CountElsewhere countElsewhere = {});

        [[nodiscard]] const Guid& PrefabGuid() const { return m_prefab; }
        [[nodiscard]] const std::string& Path() const { return m_path; }
        [[nodiscard]] const PrefabFileData& Data() const { return m_data; }
        [[nodiscard]] SceneDocument& StageDocument() const { return *m_stage; }
        // The preview instance's scene ID (the Hierarchy's top row in prefab mode).
        [[nodiscard]] const std::string& PreviewId() const { return m_previewId; }
        [[nodiscard]] flecs::entity Preview() const { return m_stage->FindInstance(m_previewId); }

        void SetAutoSave(bool on) { m_autoSave = on; }
        [[nodiscard]] bool AutoSave() const { return m_autoSave; }
        // Without Auto Save: edits not written yet.
        [[nodiscard]] bool Unsaved() const { return m_unsaved; }
        // Writes the current version and updates the scene's instances (Ctrl+S without Auto Save).
        bool Save();

        // What the preview changes, as the prefab's next version: a step to record (already applied:
        // the preview is made again from it), or null if it changes nothing. `error` if it can't be
        // folded (then the preview is reset to the prefab, so nothing is half-applied).
        std::unique_ptr<Command> Bake(EditorScene& scene, std::string& error);
        // A step for a version made directly (a structural edit), not applied yet: run it through
        // the history.
        std::unique_ptr<Command> Edit(const std::string& name, const PrefabFileData& next, std::vector<std::string> selectionAfter);

        // Makes `data` the prefab's current version: the stage's prefab and its preview (made again,
        // clean), and with Auto Save the file and the scene's instances. Returns the scene lines whose
        // changes this took away (their changes before), for undo; `report` says how many changes
        // went, here and in other files, when something was deleted.
        struct SceneEdits
        {
            std::string id;
            InstanceEdits edits;
        };
        std::vector<SceneEdits> Apply(const PrefabFileData& data, std::string* report = nullptr);
        // Puts scene lines' changes back (undoing a deletion).
        void RestoreSceneEdits(const std::vector<SceneEdits>& edits);
        // Set when an Apply changed the scene's lines (overrides taken away): the scene has unsaved
        // changes. Cleared by reading.
        bool TakeSceneChanged() { return std::exchange(m_sceneChanged, false); }

        // The selection after a bake: instances placed inside the preview became parts of it.
        [[nodiscard]] std::vector<std::string> RemapSelection(const std::vector<std::string>& selection) const;

    private:
        void RebuildPreview();

        SceneWorld* m_world;
        SceneDocument* m_stage;
        SceneDocument* m_scene;
        Guid m_prefab;
        std::string m_path;
        PrefabFileData m_data;
        WriteFile m_write;
        CountElsewhere m_countElsewhere;
        std::string m_previewId = "00000001";
        bool m_autoSave = true;
        bool m_unsaved = false;
        bool m_sceneChanged = false;
    };

    // One version of the prefab replacing another (an undo step in prefab mode).
    class PrefabEditCommand : public Command
    {
    public:
        PrefabEditCommand(PrefabStage& stage, std::string name, PrefabFileData before, PrefabFileData after,
            std::vector<std::string> selectionBefore, std::vector<std::string> selectionAfter, bool applied)
            : m_stage(&stage), m_name(std::move(name)), m_before(std::move(before)), m_after(std::move(after)),
              m_selectionBefore(std::move(selectionBefore)), m_selectionAfter(std::move(selectionAfter)), m_applied(applied) {}
        std::string Name() const override { return m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // Changes taken away elsewhere by a deletion (for the Console), once done.
        [[nodiscard]] const std::string& Report() const { return m_report; }
        // The version the step leads to.
        [[nodiscard]] const PrefabFileData& After() const { return m_after; }
        // Marks the step as already applied (baked: the stage shows it).
        void SetApplied(std::vector<PrefabStage::SceneEdits> sceneBefore, std::string report)
        {
            m_sceneBefore = std::move(sceneBefore);
            m_report = std::move(report);
        }

    private:
        PrefabStage* m_stage;
        std::string m_name;
        PrefabFileData m_before;
        PrefabFileData m_after;
        std::vector<std::string> m_selectionBefore;
        std::vector<std::string> m_selectionAfter;
        std::vector<PrefabStage::SceneEdits> m_sceneBefore;
        std::string m_report;
        bool m_applied = false;
    };
}
