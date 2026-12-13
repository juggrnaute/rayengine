// RayEngine - what the editor works on: the open scene's document and world, and the selection.
// Commands (editor/Commands.h) change it; the UI reads it. No window or GPU, so it is covered by
// tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneDocument.h"

#include <string>
#include <vector>

namespace ray
{
    // Shift+click in a list: the rows from `anchor` (the last plain or Ctrl click) to `clicked`,
    // ending on `clicked` so it becomes the active one. The anchor stays put between Shift+clicks,
    // so a second Shift+click grows or shrinks the same range (as in Unity and Explorer). With no
    // usable anchor, just the clicked row.
    std::vector<std::string> SelectRange(const std::vector<std::string>& rows, const std::string& anchor, const std::string& clicked);

    // Search boxes (pickers, the Console): whether `text` contains `search`, ignoring case, as
    // Unity's searches do. An empty search matches everything.
    [[nodiscard]] bool ContainsIgnoringCase(const std::string& text, const std::string& search);

    // A click on a row of a list (the Hierarchy, the Explorer), as in Unity: a plain click selects
    // just that row; Ctrl (`toggle`) adds or removes it; Shift (`range`) selects the rows from the
    // anchor to it. `anchor` is updated (plain and Ctrl clicks move it; Shift clicks don't; if it
    // isn't part of the selection any more, the active row becomes the anchor).
    // Returns the new selection, the clicked row last (the active one) unless Ctrl removed it.
    std::vector<std::string> ClickSelection(const std::vector<std::string>& selection, const std::vector<std::string>& rows,
        std::string& anchor, const std::string& clicked, bool toggle, bool range);

    class EditorScene
    {
    public:
        EditorScene(SceneWorld& world, SceneDocument& document) : m_world(&world), m_document(&document) {}

        // The viewer replaces its document when it reloads a scene from scratch.
        void SetDocument(SceneDocument& document)
        {
            m_document = &document;
            ++m_selectionVersion;   // same IDs, new entities
        }

        [[nodiscard]] SceneWorld& World() const { return *m_world; }
        [[nodiscard]] SceneDocument& Document() const { return *m_document; }

        // Selected addresses, in the order they were selected; the last is the active one. Usually
        // scene lines' IDs ("a91f03c7"); a part of one (the torch of a wall) has the line's ID and
        // its place in the prefab ("a91f03c7/5e7a91c0"), see SceneDocument::Find.
        [[nodiscard]] const std::vector<std::string>& Selection() const { return m_selection; }
        void SetSelection(std::vector<std::string> ids)
        {
            m_selection = std::move(ids);
            ++m_selectionVersion;
        }
        // Changes whenever the selection does, so views of it (the outline) know when to update.
        [[nodiscard]] uint64_t SelectionVersion() const { return m_selectionVersion; }
        [[nodiscard]] bool IsSelected(const std::string& id) const;
        // The active instance (a scene line or a part), if it (still) exists.
        [[nodiscard]] flecs::entity ActiveInstance() const;
        // Forgets selected IDs whose instances no longer exist (after a reload).
        void DropMissingFromSelection();

    private:
        SceneWorld* m_world;
        SceneDocument* m_document;
        std::vector<std::string> m_selection;
        uint64_t m_selectionVersion = 1;
    };
}
