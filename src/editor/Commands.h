// RayEngine - editor commands. Every change the editor makes goes through a command: selecting,
// moving, setting a field, overriding, placing, deleting. The UI only creates commands; undo and
// redo walk the history; the agents' MCP server (after Milestone 1) will create the same commands.
//
// Commands name instances by their stable scene ID ("a91f03c7"), not by ECS entity, so they still
// apply after the instance has been deleted and restored, or the scene reloaded in place.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/EditorScene.h"

#include <json/json.h>
#include <cstdint>
#include <map>
#include <tuple>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "TerrainEdits.h"

namespace ray
{
    class Command
    {
    public:
        virtual ~Command() = default;

        // For the Edit menu: "Undo Move 3 instances".
        [[nodiscard]] virtual std::string Name() const = 0;
        // What it does as data (name and arguments), for logs and, later, agents.
        [[nodiscard]] virtual Json::Value Describe() const = 0;

        // Applies the change. False if there was nothing to do (it isn't kept in the history).
        virtual bool Do(EditorScene& scene) = 0;
        virtual void Undo(EditorScene& scene) = 0;

        // False for changes that don't touch the scene file (selection), so they don't count as
        // unsaved changes.
        [[nodiscard]] virtual bool ChangesScene() const { return true; }

        // A continuous gesture (dragging a gizmo or a field) sends many commands with the same
        // non-zero merge key; they become one undo step. Absorb takes the newer command's end state
        // (false if it can't, e.g. a different kind of command: then it stays a separate step).
        [[nodiscard]] virtual uint64_t MergeKey() const { return 0; }
        virtual bool Absorb(const Command& newer) { (void)newer; return false; }
    };

    class CommandHistory
    {
    public:
        // Runs the command and records it (or merges it into the last one: see Command::MergeKey).
        // Returns false if it changed nothing.
        bool Execute(std::unique_ptr<Command> command, EditorScene& scene);
        bool Undo(EditorScene& scene);
        bool Redo(EditorScene& scene);

        // Ends the current gesture: the next command starts a new undo step even with the same key.
        void EndGesture() { m_gestureOpen = false; }
        [[nodiscard]] bool GestureOpen() const { return m_gestureOpen; }

        // Prefab edit mode: the steps after the first `mark` (edits of the preview instance) are
        // replaced by one step that stands for all of them (the prefab file's new version), which
        // the caller has already applied. Redo is cleared.
        void ReplaceSince(size_t mark, std::unique_ptr<Command> applied);
        // Whether any step after the first `mark` changes the scene (not just the selection).
        [[nodiscard]] bool ChangesSince(size_t mark) const;
        // Forgets the steps after the first `mark` without undoing them (prefab mode: what they did
        // was folded into the prefab, or reset).
        void DropSince(size_t mark);

        [[nodiscard]] const Command* NextUndo() const { return m_undo.empty() ? nullptr : m_undo.back().command.get(); }
        [[nodiscard]] const Command* NextRedo() const { return m_redo.empty() ? nullptr : m_redo.back().command.get(); }
        [[nodiscard]] size_t UndoCount() const { return m_undo.size(); }

        // Unsaved changes: the scene differs from when MarkSaved was last called (undoing back to
        // that point makes it clean again, as in Unity).
        [[nodiscard]] bool HasUnsavedChanges() const { return SceneState() != m_savedState; }
        void MarkSaved() { m_savedState = SceneState(); }
        // The scene differs from its file however far you undo (it was reloaded with unsaved
        // changes kept, see Viewer::ReloadedWithUnsavedChanges).
        void MarkUnsaved() { m_savedState = UINT64_MAX; }

        void Clear();

    private:
        struct Entry
        {
            std::unique_ptr<Command> command;
            uint64_t serial = 0;    // identifies the scene state after this command
        };
        [[nodiscard]] uint64_t SceneState() const;

        std::vector<Entry> m_undo;
        std::vector<Entry> m_redo;
        uint64_t m_nextSerial = 1;
        uint64_t m_savedState = 0;
        bool m_gestureOpen = false;
    };

    // ---- The commands -----------------------------------------------------------------------

    // Replaces the selection (instance IDs; the last one is the "active" one the Inspector shows).
    class SelectCommand : public Command
    {
    public:
        explicit SelectCommand(std::vector<std::string> ids) : m_after(std::move(ids)) {}
        std::string Name() const override { return "Selection Change"; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        std::vector<std::string> m_before;
        std::vector<std::string> m_after;
    };

    // Sets the placement (position, rotation, scale) of one or more instances.
    class SetPlacementCommand : public Command
    {
    public:
        struct Change
        {
            std::string id;
            SceneDocument::Placement before;
            SceneDocument::Placement after;
            // Optional: the entity `id` named when the change was made (a gizmo drag sends the
            // same 100,000 changes every frame; looking each ID up again was a large part of a
            // frame). Used only while that entity is alive, so a deleted and restored instance (a
            // new entity) is looked up by ID as usual.
            flecs::entity_t entity = 0;
        };
        // `gesture`: a non-zero number shared by every command of one drag (see MergeKey).
        // `verb`: what the Edit menu calls it ("Move", "Rotate", "Scale").
        SetPlacementCommand(std::vector<Change> changes, uint64_t gesture = 0, std::string verb = "Move")
            : m_changes(std::move(changes)), m_gesture(gesture), m_verb(std::move(verb)) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

    private:
        std::vector<Change> m_changes;
        uint64_t m_gesture;
        std::string m_verb;
    };

    // Overrides or reverts fields of instances' prefab components (the Inspector's edits). One
    // command can change several fields of several instances: an edit with many instances
    // selected applies to all of them, and "Revert" on a header reverts every field.
    class OverrideCommand : public Command
    {
    public:
        struct Change
        {
            std::string id;             // the instance
            std::string componentId;    // "MaterialSlots#c77e" (on that instance's prefab)
            std::string field;          // "Rock"
            Json::Value after;          // the new override; null = revert to the prefab's value
            Json::Value before = Json::Value();   // filled in by Do: the override it replaced (null: none)
        };
        // `label`: what the Edit menu calls the field ("Mesh", "Rock"). `gesture`: non-zero for a
        // drag of a number or colour, so the whole drag is one undo step (see MergeKey).
        OverrideCommand(std::vector<Change> changes, std::string label, uint64_t gesture = 0)
            : m_changes(std::move(changes)), m_label(std::move(label)), m_gesture(gesture) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

    private:
        static bool Apply(SceneDocument& document, flecs::entity instance, const std::string& componentId,
            const std::string& field, const Json::Value& value);

        std::vector<Change> m_changes;
        std::string m_label;
        uint64_t m_gesture = 0;
    };

    // Places one instance of a prefab (dragged in from the Explorer) and selects it, as Unity
    // does. Undo removes it and gives back the previous selection; redo brings back the same
    // instance (same ID), so later commands naming it still apply.
    class PlaceInstanceCommand : public Command
    {
    public:
        // `label`: what the Edit menu calls it ("Place Rock"). `parent`: an address to hang it under
        // (a prefab dropped on a Hierarchy row), its placement then relative to that. `name`: its
        // own name ("" = the prefab's).
        PlaceInstanceCommand(const Guid& prefab, const SceneDocument::Placement& placement, std::string label,
            std::string parent = "", std::string name = "")
            : m_prefab(prefab), m_placement(placement), m_label(std::move(label)), m_parent(std::move(parent)), m_name(std::move(name)) {}
        std::string Name() const override { return m_label; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // The placed instance's ID, once done.
        [[nodiscard]] const std::string& PlacedId() const { return m_snapshot.data.id; }

    private:
        Guid m_prefab;
        SceneDocument::Placement m_placement;
        std::string m_label;
        std::string m_parent;
        std::string m_name;
        SceneDocument::Snapshot m_snapshot;     // what was placed (empty ID until the first Do)
        std::vector<std::string> m_selectionBefore;
    };

    // Deletes instances (Delete key, or right-click > Delete), and everything hung under them (as
    // Unity deletes children). Each is kept as a snapshot, so undo restores exactly what was there
    // (overrides included) in the same place in the Hierarchy, and reselects what was selected.
    // Parts of a prefab (a wall's torch) can't be deleted on an instance; they are skipped.
    class DeleteInstancesCommand : public Command
    {
    public:
        explicit DeleteInstancesCommand(std::vector<std::string> ids) : m_ids(std::move(ids)) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // Selected parts left alone (for the Console), once done.
        [[nodiscard]] size_t SkippedParts() const { return m_skippedParts; }

    private:
        std::vector<std::string> m_ids;
        std::vector<SceneDocument::Snapshot> m_deleted;   // parents before their children
        size_t m_topCount = 0;                  // of those, the ones selected (not their children)
        size_t m_skippedParts = 0;
        std::vector<std::string> m_selectionBefore;
        std::string m_singleName;               // for "Delete Rock" when there is one
    };

    // Copies instances (Ctrl+D in the Hierarchy or the Scene, as Unity's Duplicate): each copy has
    // the original's parent, placement, name and overrides and a new ID, with copies of what hangs
    // under it; the copies go at the end of the file and become the selection. Undo removes them;
    // redo brings back the same copies (same IDs). Parts of a prefab are skipped.
    class DuplicateInstancesCommand : public Command
    {
    public:
        explicit DuplicateInstancesCommand(std::vector<std::string> ids) : m_ids(std::move(ids)) {}
        // Ctrl+V: copies of what Ctrl+C took (snapshots of the copied lines and what hung under
        // them, parents first, so the originals may have changed or gone since). Named "Paste".
        explicit DuplicateInstancesCommand(std::vector<SceneDocument::Snapshot> sources)
            : m_sources(std::move(sources)), m_verb("Paste") {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::vector<std::string> m_ids;
        std::vector<SceneDocument::Snapshot> m_sources;  // Paste: what was copied
        std::string m_verb = "Duplicate";
        std::vector<SceneDocument::Snapshot> m_copies;   // made on the first Do, parents first
        std::vector<std::string> m_topCopies;            // the copies of what was selected (selected after)
        std::vector<std::string> m_selectionBefore;
    };

    // Switches instances on or off (Unity's SetActive; Alt+Shift+A, or the Inspector's checkbox).
    class SetActiveCommand : public Command
    {
    public:
        SetActiveCommand(std::vector<std::string> ids, bool active) : m_ids(std::move(ids)), m_active(active) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::vector<std::string> m_ids;
        bool m_active;
        std::vector<std::string> m_changed;   // the ones that weren't in that state already
    };

    // Swaps the prefab of instances (the Inspector's Prefab field, as Unity's Replace Prefab
    // Asset): each keeps its ID, placement, name and active state, and its overrides carried over
    // by component type (SceneDocument::CarryOverrides). In the Hierarchy it moves to the other
    // prefab's group.
    class ReplacePrefabCommand : public Command
    {
    public:
        ReplacePrefabCommand(std::vector<std::string> ids, const Guid& prefab, std::string prefabName)
            : m_ids(std::move(ids)), m_prefab(prefab), m_prefabName(std::move(prefabName)) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // Overrides that didn't fit the other prefab (for the Console), once done.
        [[nodiscard]] size_t DroppedOverrides() const { return m_dropped; }

    private:
        std::vector<std::string> m_ids;
        Guid m_prefab;
        std::string m_prefabName;
        struct Swap
        {
            SceneDocument::Snapshot before;
            SceneDocument::Snapshot after;
        };
        std::vector<Swap> m_swaps;   // worked out on the first Do
        size_t m_dropped = 0;
    };

    // Swaps a nested prefab inside instances for another (2026-10-12): this wall's Torch
    // becomes a Lantern, on these instances only. `parts` are addresses of parts that are nested
    // prefabs ("a91f03c7/5e7a91c0"). Stored as an override on each scene line ("5e7a91c0" :
    // { "prefab" : ... }, decision 0003); choosing the prefab's own nested prefab takes it out.
    // Overrides of the old part's own components carry over to the new one by type (as swapping an
    // instance's prefab does); the rest of what was changed inside it is left out and counted.
    // Instances placed inside the old part's contents go to the top level, where they stood.
    // One undo step, exact.
    class SwapNestedPrefabCommand : public Command
    {
    public:
        SwapNestedPrefabCommand(std::vector<std::string> parts, const Guid& prefab, std::string prefabName)
            : m_parts(std::move(parts)), m_prefab(prefab), m_prefabName(std::move(prefabName)) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        [[nodiscard]] size_t DroppedOverrides() const { return m_dropped; }
        [[nodiscard]] size_t MovedOut() const { return m_movedOut; }
        // Why nothing changed, when nothing did (see ParentInstancesCommand::ReportTo).
        void ReportTo(std::string* out) { m_report = out; }

    private:
        std::vector<std::string> m_parts;
        Guid m_prefab;
        std::string m_prefabName;
        std::string* m_report = nullptr;
        struct Line
        {
            SceneDocument::Snapshot before, after;
            std::vector<SceneDocument::Snapshot> belowBefore, belowAfter;   // instances placed inside it
        };
        std::vector<Line> m_lines;   // worked out on the first Do
        size_t m_dropped = 0;
        size_t m_movedOut = 0;
    };

    // Replaces a scene line and everything placed inside it with one other line of the same ID
    // (dragging a Hierarchy row into the Explorer: the instance of the prefab just made from it,
    // 2026-10-12). Selects it. Undo brings back the line and what was inside it exactly (the
    // prefab file stays, as in Unity).
    class ReplaceInstanceCommand : public Command
    {
    public:
        // `afterBelow`: lines placed inside the new one (Unpack Prefab: its prefab's children, and what
        // was placed inside it, now hanging from them), parents before children.
        ReplaceInstanceCommand(std::string name, SceneDocument::Snapshot before, std::vector<SceneDocument::Snapshot> below,
            SceneDocument::Snapshot after, std::vector<SceneDocument::Snapshot> afterBelow = {})
            : m_name(std::move(name)), m_before(std::move(before)), m_below(std::move(below)), m_after(std::move(after)),
              m_afterBelow(std::move(afterBelow)) {}
        std::string Name() const override { return m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::string m_name;
        SceneDocument::Snapshot m_before;
        std::vector<SceneDocument::Snapshot> m_below;
        SceneDocument::Snapshot m_after;
        std::vector<SceneDocument::Snapshot> m_afterBelow;
        std::vector<std::string> m_selectionBefore;
    };

    // Apply Overrides to Prefab (2026-11-18): the prefab's file written with an instance's changes
    // folded in, then the instance replaced by a clean one of it (`replace`). Undo puts the file and the
    // instance back. `write` writes a prefab file (and tells the document); it can fail (read-only).
    class ApplyToPrefabCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& prefab, const PrefabFileData& data)>;
        ApplyToPrefabCommand(std::string name, Guid prefab, PrefabFileData before, PrefabFileData after, Write write,
            std::unique_ptr<ReplaceInstanceCommand> replace)
            : m_name(std::move(name)), m_prefab(prefab), m_before(std::move(before)), m_after(std::move(after)), m_write(std::move(write)),
              m_replace(std::move(replace)) {}
        std::string Name() const override { return m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::string m_name;
        Guid m_prefab;
        PrefabFileData m_before, m_after;
        Write m_write;
        std::unique_ptr<ReplaceInstanceCommand> m_replace;
    };

    // Several commands as one undo step, done in order and undone in reverse (the import preview's edits to
    // several drafts at once). Made of commands already done: Do runs them again only for a redo.
    class CommandGroup : public Command
    {
    public:
        CommandGroup(std::string name, std::vector<std::unique_ptr<Command>> steps) : m_name(std::move(name)), m_steps(std::move(steps)) {}
        std::string Name() const override { return m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::string m_name;
        std::vector<std::unique_ptr<Command>> m_steps;
    };

    // Moves instances to another place in the scene file's order (dragging rows in the Hierarchy):
    // they go, in their current order, just before or after `target`. One undo step.
    class ReorderInstancesCommand : public Command
    {
    public:
        ReorderInstancesCommand(std::vector<std::string> ids, std::string target, bool after)
            : m_ids(std::move(ids)), m_target(std::move(target)), m_after(after) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::vector<std::string> m_ids;
        std::string m_target;
        bool m_after;
        std::vector<std::pair<std::string, uint32_t>> m_before;   // the orders it changed, as they were
        std::vector<std::pair<std::string, uint32_t>> m_after_;   // and as it made them (for redo)
    };

    // Hangs instances under another one, or under a part of one (dragging Hierarchy rows onto a
    // row, as Unity), or back at the top level (`parent` ""). Each keeps its place in the world.
    // With a `sibling`, they go just before or after it among its siblings (dropping between rows);
    // without, they become the parent's last children. Parts of a prefab can't be moved; a parent
    // inside one of the moved instances is refused. One undo step.
    class ParentInstancesCommand : public Command
    {
    public:
        ParentInstancesCommand(std::vector<std::string> ids, std::string parent, std::string sibling = "", bool after = false)
            : m_ids(std::move(ids)), m_parent(std::move(parent)), m_sibling(std::move(sibling)), m_after(after) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // Why some or all weren't moved (for the Console). The history doesn't keep a command that
        // did nothing, so the editor passes a string of its own to be told.
        [[nodiscard]] const std::string& Refused() const { return m_refused; }
        void ReportTo(std::string* out) { m_report = out; }

    private:
        std::string* m_report = nullptr;
        struct State
        {
            std::string parent;
            SceneDocument::Placement placement;
            uint32_t order = 0;
        };
        struct Move
        {
            std::string id;
            State before;
            State after;
        };
        void Apply(EditorScene& scene, bool forward);

        std::vector<std::string> m_ids;
        std::string m_parent;
        std::string m_sibling;
        bool m_after;
        std::string m_parentName;
        std::vector<Move> m_moves;              // worked out on the first Do
        std::vector<std::pair<std::string, uint32_t>> m_orderBefore;   // others renumbered by a sibling drop
        std::vector<std::pair<std::string, uint32_t>> m_orderAfter;
        std::string m_refused;
    };

    // Renames an instance or a part (F2 in the Hierarchy, or the Inspector's name field). "" goes
    // back to the prefab's name. On a part it is an override.
    class RenameCommand : public Command
    {
    public:
        RenameCommand(std::string id, std::string name) : m_id(std::move(id)), m_after(std::move(name)) {}
        std::string Name() const override { return "Rename"; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;

    private:
        std::string m_id;
        std::string m_after;
        std::string m_before;
    };

    // Add Component, Remove Component and Restore on instances (the Inspector's button and header
    // menu). On an instance these are changes like overrides: an added component exists only on it;
    // a removed one of its prefab is listed as removed (and the overrides on it are erased: counted
    // in ErasedOverrides, brought back by undo); Restore takes the prefab's again. The component is
    // named by type ("MaterialSlots"), since different prefabs give it different IDs. One undo step
    // for every selected instance.
    class ComponentCommand : public Command
    {
    public:
        enum class Action { Add, Remove, Restore };
        ComponentCommand(Action action, std::vector<std::string> ids, std::string type, std::string label)
            : m_action(action), m_ids(std::move(ids)), m_type(std::move(type)), m_label(std::move(label)) {}
        std::string Name() const override;
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        [[nodiscard]] size_t ErasedOverrides() const { return m_erased; }
        // Why nothing changed, when nothing did (see ParentInstancesCommand::ReportTo).
        [[nodiscard]] const std::string& Refused() const { return m_refused; }
        void ReportTo(std::string* out) { m_report = out; }

    private:
        std::string* m_report = nullptr;
        Action m_action;
        std::vector<std::string> m_ids;
        std::string m_type;
        std::string m_label;
        // Each scene line's changes before and after (redo puts the same IDs back).
        std::vector<std::pair<std::string, std::pair<InstanceEdits, InstanceEdits>>> m_edits;
        size_t m_changed = 0;
        size_t m_erased = 0;
        std::string m_refused;
    };

    // Hierarchy > Create > Point Light, Water, Terrain... (2026-10-17; Unity's GameObject menu):
    // a Group placed at the origin (or under `parent`), named `name`, with a component of `type`
    // added at its defaults. One undo step for both.
    class CreateObjectCommand : public Command
    {
    public:
        CreateObjectCommand(const Guid& groupPrefab, std::string type, std::string name, std::string parent = "",
            const SceneDocument::Placement& placement = {})
            : m_place(groupPrefab, placement, "Create " + name, std::move(parent), name), m_type(std::move(type)),
              m_name(std::move(name)) {}
        std::string Name() const override { return "Create " + m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        [[nodiscard]] const std::string& PlacedId() const { return m_place.PlacedId(); }
        // The added component's fields to set (Add Socket: its Bone), in the same undo step.
        void SetFields(Json::Value fields) { m_fields = std::move(fields); }
        // Another component added too, with fields of its own (a UI Panel: its Rect and its Panel).
        void AlsoAdd(std::string type, std::string label, Json::Value fields = Json::Value())
        {
            m_more.push_back({ std::move(type), std::move(label), std::move(fields), nullptr });
        }

    private:
        bool SetFieldsOf(EditorScene& scene, const std::string& type, const Json::Value& fields);

        PlaceInstanceCommand m_place;
        Json::Value m_fields;
        std::unique_ptr<ComponentCommand> m_add;   // (made on the first Do, once the instance has an ID)
        struct More
        {
            std::string type, label;
            Json::Value fields;
            std::unique_ptr<ComponentCommand> add;
        };
        std::vector<More> m_more;
        std::string m_type;
        std::string m_name;
    };

    // Several objects made at once, one undo step (Create > Recipes, U4d: a recipe's objects): a tree
    // of Empties (Groups), each with its components and fields, as a prefab file describes them
    // (`objects`, its root first), but made as scene lines of their own, not a prefab (the author,
    // 2026-11-13: "just have them as regular empties in a scene ... allows the dev to turn them into
    // prefabs later if desired"). An object field "~/<id>" naming another of them becomes a
    // reference to that object. The root goes under `parent` ("" the top) at `placement`, named
    // `name`; it is selected. Another object naming no parent goes at the top, where it says.
    class CreateObjectsCommand : public Command
    {
    public:
        CreateObjectsCommand(const Guid& groupPrefab, PrefabFileData objects, std::string name, std::string parent = "",
            const SceneDocument::Placement& placement = {});
        std::string Name() const override { return "Create " + m_name; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        // The root's ID, once done.
        [[nodiscard]] std::string PlacedId() const { return m_made.empty() ? std::string() : m_made.front()->PlacedId(); }

    private:
        Guid m_group;
        PrefabFileData m_objects;
        std::string m_name;
        std::string m_parent;
        SceneDocument::Placement m_placement;
        std::vector<std::unique_ptr<CreateObjectCommand>> m_made;   // one per object, in order (made on the first Do)
        size_t m_done = 0;   // how many of them the last Do made
    };

    // A dab of a sculpting brush on a terrain (terrain T2): the new sculpting in a square of its
    // height samples, and what was there before. The dabs of one stroke share a gesture, so a
    // stroke is one undo step. A stroke on a terrain whose data isn't its own alone (none yet, a
    // duplicate's, its prefab's) first gives it its own: `newData` names a copy of `fromData`,
    // and the Terrain's Data field is set to it (decision 0007: copy on write).
    // T4b: a dab of the paint brush is the same with `layer` set: the new painting of that layer in
    // a square of weight texels (`resolution` is then the Splat Resolution). A paint dab changes
    // several layers (the one painted and those above it), one command per layer, sharing the
    // stroke's gesture.
    class SculptCommand : public Command
    {
    public:
        struct Dab
        {
            std::string instance;       // the Terrain's instance
            std::string componentId;    // its Terrain component
            std::string data;           // the data the dab changes
            int resolution = 0;         // the terrain's height samples a side (painting: weight texels)
            std::string layer;          // painting: the layer's id (empty: sculpting)
            SampleRect rect;
            std::vector<float> before, after;   // rect-sized
            std::string fromData;       // set on a stroke's first dab when the data is made: copied from this
            bool makesData = false;
        };
        // The dab is kept as the squares of 64 by 64 samples it touches (the data file's), so a
        // long stroke holds only the squares it crossed, not the box around all of them.
        SculptCommand(Dab dab, uint64_t gesture, TerrainEditStore& store = Terrains());
        std::string Name() const override { return m_layer.empty() ? "Sculpt Terrain" : "Paint Terrain"; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

    private:
        struct Square
        {
            SampleRect rect;                    // its samples (fewer at the terrain's far edges)
            std::vector<float> before, after;   // the whole square's
        };
        std::string m_instance, m_componentId, m_data, m_fromData, m_layer;
        int m_resolution = 0;
        bool m_makesData = false;
        bool m_paints = false;                              // a paint stroke (its squares are layers' texels)
        std::map<std::tuple<std::string, int, int>, Square> m_squares;   // by layer (empty: sculpting), square column and row
        uint64_t m_gesture;
        TerrainEditStore* m_store;
        std::unique_ptr<OverrideCommand> m_dataField;   // the Data field set to the new data (a stroke's first dab)
        bool m_cloned = false;
    };

    // A dab of a tree brush on a terrain (T6c): a tree type's hand edits before and after, and the
    // square of terrain they changed (metres). The dabs of one stroke share a gesture (one undo
    // step); a first dab on data that isn't the terrain's own makes its own first (copy on write,
    // as SculptCommand).
    class TreeEditCommand : public Command
    {
    public:
        struct Dab
        {
            std::string instance, componentId, data, type;
            TerrainTreeEdits before, after;
            float x0 = 0.f, z0 = 0.f, x1 = 0.f, z1 = 0.f;
            std::string fromData;
            bool makesData = false;
        };
        TreeEditCommand(Dab dab, uint64_t gesture, TerrainEditStore& store = Terrains())
            : m_dab(std::move(dab)), m_gesture(gesture), m_store(&store) {}
        std::string Name() const override { return "Edit Trees"; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

    private:
        Dab m_dab;
        uint64_t m_gesture;
        TerrainEditStore* m_store;
        std::unique_ptr<OverrideCommand> m_dataField;
        bool m_cloned = false;
    };

    // A name for a new Group no instance has: "Group", then "Group 1", "Group 2" (as the Explorer
    // numbers copies).
    std::string UniqueInstanceName(const SceneDocument& document, const std::string& base);
}
