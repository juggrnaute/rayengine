// RayEngine - the Import Assistant's preview: a draft's instance edited is its prefab edited.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/DraftEdits.h"

namespace ray
{
    CleanInstance CleanInstanceOf(const SceneDocument& document, flecs::entity line)
    {
        CleanInstance clean;
        clean.line = document.TakeSnapshot(line);
        clean.line.data.overrides.clear();
        clean.line.data.added.clear();
        clean.line.data.removed.clear();
        for (const flecs::entity& e : document.Descendants(line))
            clean.below.push_back(document.TakeSnapshot(e));
        return clean;
    }

    std::unique_ptr<Command> DraftEditStep(SceneDocument& document, flecs::entity line, const std::string& prefabPath,
        PrefabFileData before, const CleanInstance& was, ApplyToPrefabCommand::Write write, std::string& error)
    {
        PrefabFileData after;
        if (!document.FoldIntoPrefab(line, before, after, error))
            return nullptr;
        const SceneDocument::Snapshot now = document.TakeSnapshot(line);
        // Where it is stays the instance's own (placement isn't the prefab's); everything else is the prefab's now.
        SceneDocument::Snapshot clean;
        clean.order = now.order;
        clean.data.id = now.data.id;
        clean.data.prefab = now.data.prefab;
        clean.data.prefabPath = prefabPath;
        clean.data.parent = now.data.parent;
        clean.data.name = now.data.name;
        clean.data.active = now.data.active;
        clean.data.position = now.data.position;
        clean.data.rotation = now.data.rotation;
        clean.data.scale = now.data.scale;
        const std::string name = "Edit " + SceneDocument::NameOf(line);
        auto replace = std::make_unique<ReplaceInstanceCommand>(name, was.line, was.below, clean);
        return std::make_unique<ApplyToPrefabCommand>(name, now.data.prefab, std::move(before), std::move(after), std::move(write),
            std::move(replace));
    }
}
