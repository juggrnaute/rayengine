// RayEngine - the Import Assistant's preview, one copy (2026-11-22: "it really needs to be foolproof"):
// a change made to a draft prefab's instance in the preview becomes one undo step that writes the change into
// the prefab file and leaves the instance with no changes of its own; its undo puts the file back and the
// instance as it was before the change. No GPU: tested (tests/EditorTests.cpp).
#pragma once

#include "editor/Commands.h"
#include "scene/SceneDocument.h"

#include <memory>
#include <string>
#include <vector>

namespace ray
{
    // A draft's instance with no changes of its own (its overrides, added and removed components left out), and
    // what was placed inside it: what an edit's undo puts back.
    struct CleanInstance
    {
        SceneDocument::Snapshot line;
        std::vector<SceneDocument::Snapshot> below;
    };
    CleanInstance CleanInstanceOf(const SceneDocument& document, flecs::entity line);

    // The step for `line`'s changes: `before` is its prefab file as it is, `was` the instance before the change.
    // Not done yet (the caller does it, then puts it in the history in place of the change's own steps). Null with
    // `error` set if the change can't be folded in.
    std::unique_ptr<Command> DraftEditStep(SceneDocument& document, flecs::entity line, const std::string& prefabPath,
        PrefabFileData before, const CleanInstance& was, ApplyToPrefabCommand::Write write, std::string& error);
}
