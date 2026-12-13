// RayEngine - the editor's tools on a prefab instance in the scene (2026-11-18): Apply Overrides
// to Prefab, Revert All Overrides, Unpack Prefab. Each is one undo step.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/EditorScene.h"
#include "editor/PrefabUnpack.h"
#include "scene/SceneFiles.h"

#include <donut/core/log.h>

#include <set>
#include <unordered_map>

using namespace donut;

namespace ray
{
    // A scene line that is an instance of one of the project's prefabs (not a part, an Empty, the
    // engine's own, or a missing prefab), else null with the Console saying why.
    flecs::entity Editor::ProjectPrefabInstance(const std::string& id, const char* what)
    {
        if (!m_scene || RefuseWhilePlaying(what))
            return {};
        const flecs::entity line = m_scene->Document().Find(id);
        if (!line)
            return {};
        if (SceneDocument::IsPart(line))
        {
            log::warning("%s: %s is part of its instance's prefab; select the instance itself.", what, SceneDocument::NameOf(line).c_str());
            return {};
        }
        const InstanceInfo* info = line.try_get<InstanceInfo>();
        if (!info || !BuiltinPrefabName(info->prefab).empty())
        {
            log::warning("%s: %s isn't an instance of a prefab.", what, SceneDocument::NameOf(line).c_str());
            return {};
        }
        if (line.has<PrefabMissing>() || m_viewer.AssetPath(info->prefab).empty())
        {
            log::warning("%s: %s's prefab isn't in the project.", what, SceneDocument::NameOf(line).c_str());
            return {};
        }
        return line;
    }

    bool Editor::WritePrefabAsset(const Guid& prefab, const PrefabFileData& data)
    {
        const std::string path = m_viewer.AssetPath(prefab);
        if (path.empty() || !m_viewer.WritePrefabFile(path, data))
            return false;
        m_touchedAssets.push_back(path);
        if (m_scene)
        {
            m_scene->Document().SetPrefab(prefab, path, data);   // (at once; the reload that follows reads the same file)
            for (const std::string& warning : m_scene->Document().TakeWarnings())
                log::warning("%s", warning.c_str());
        }
        return true;
    }

    void Editor::ApplyPrefabOverrides(const std::string& id)
    {
        // Unity's Overrides > Apply All: every change the instance makes (fields, components added and
        // removed, its parts' changes, nested prefabs swapped, objects placed inside it) becomes the
        // prefab's, so every instance of it, in every scene, has them. The instance's own place, name and
        // parent stay its own. Then it changes nothing.
        const flecs::entity line = ProjectPrefabInstance(id, "Apply Overrides");
        if (!line)
            return;
        SceneDocument& document = m_scene->Document();
        const Guid prefab = line.get<InstanceInfo>().prefab;
        const std::string path = m_viewer.AssetPath(prefab);
        const std::vector<flecs::entity> inside = document.Descendants(line);
        if (document.GetEdits(line).Empty() && inside.empty())
        {
            log::info("Apply Overrides: %s changes nothing in %s.", SceneDocument::NameOf(line).c_str(), path.c_str());
            return;
        }
        PrefabFileData before, after;
        std::string error;
        if (!m_viewer.ReadPrefabFile(path, before) || !document.FoldIntoPrefab(line, before, after, error))
        {
            log::warning("Couldn't apply %s's changes to %s: %s.", SceneDocument::NameOf(line).c_str(), path.c_str(),
                error.empty() ? "the prefab can't be read" : error.c_str());
            return;
        }
        const SceneDocument::Snapshot was = document.TakeSnapshot(line);
        std::vector<SceneDocument::Snapshot> below;
        for (const flecs::entity& e : inside)
            below.push_back(document.TakeSnapshot(e));
        SceneDocument::Snapshot clean;
        clean.order = was.order;
        clean.data.id = was.data.id;
        clean.data.prefab = prefab;
        clean.data.prefabPath = path;
        clean.data.parent = was.data.parent;
        clean.data.name = was.data.name;
        clean.data.active = was.data.active;
        clean.data.position = was.data.position;
        clean.data.rotation = was.data.rotation;
        clean.data.scale = was.data.scale;
        const std::string name = SceneDocument::NameOf(line);
        auto replace = std::make_unique<ReplaceInstanceCommand>("Apply Overrides", was, std::move(below), clean);
        Execute(std::make_unique<ApplyToPrefabCommand>("Apply " + name + "'s Overrides to " + document.PrefabName(prefab), prefab,
            std::move(before), std::move(after), [this](const Guid& guid, const PrefabFileData& data) { return WritePrefabAsset(guid, data); },
            std::move(replace)));
        log::info("Applied %s's changes to %s: every instance of it has them now.", name.c_str(), path.c_str());
    }

    void Editor::RevertPrefabOverrides(const std::string& id)
    {
        // Unity's Overrides > Revert All: the instance's changes gone, the prefab's values again. Its
        // place, name and what was placed inside it stay.
        const flecs::entity line = ProjectPrefabInstance(id, "Revert All Overrides");
        if (!line)
            return;
        SceneDocument& document = m_scene->Document();
        if (document.GetEdits(line).Empty())
        {
            log::info("Revert All Overrides: %s changes nothing in its prefab.", SceneDocument::NameOf(line).c_str());
            return;
        }
        const SceneDocument::Snapshot was = document.TakeSnapshot(line);
        std::vector<SceneDocument::Snapshot> below;
        for (const flecs::entity& e : document.Descendants(line))
            below.push_back(document.TakeSnapshot(e));
        SceneDocument::Snapshot clean = was;
        clean.data.overrides.clear();
        clean.data.added.clear();
        clean.data.removed.clear();
        std::vector<SceneDocument::Snapshot> keep = below;
        Execute(std::make_unique<ReplaceInstanceCommand>("Revert All Overrides", was, std::move(below), clean, std::move(keep)));
    }

    void Editor::UnpackPrefab(const std::string& id)
    {
        // Unity's Unpack (one level, 2026-11-18: "Children prefabs remain prefabs"): the instance
        // becomes a plain Empty with its root's components; the prefab's objects become plain objects
        // under it, each nested prefab an instance of its own prefab (its changes kept); what was placed
        // inside it stays where it was. It looks the same and no longer follows the prefab. (A variant's
        // instance becomes an instance of the prefab it's a variant of, with the variant's changes.)
        const flecs::entity line = ProjectPrefabInstance(id, "Unpack Prefab");
        if (!line)
            return;
        SceneDocument& document = m_scene->Document();
        const Guid prefab = line.get<InstanceInfo>().prefab;
        const std::string path = m_viewer.AssetPath(prefab);
        PrefabFileData file, folded;
        std::string error;
        if (!m_viewer.ReadPrefabFile(path, file) || !document.FoldIntoPrefab(line, file, folded, error) || folded.entities.empty())
        {
            log::warning("Couldn't unpack %s: %s.", SceneDocument::NameOf(line).c_str(), error.empty() ? "its prefab can't be read" : error.c_str());
            return;
        }
        const SceneDocument::Snapshot was = document.TakeSnapshot(line);
        std::vector<SceneDocument::Snapshot> below;
        for (const flecs::entity& e : document.Descendants(line))
            below.push_back(document.TakeSnapshot(e));

        std::set<std::string> ids;
        auto newId = [&] {
            std::string made;
            do
                made = NewEntityId();
            while (document.Find(made) || !ids.insert(made).second);
            return made;
        };
        UnpackedLines lines;
        if (!UnpackLines(was, below, folded, document.PrefabName(prefab), document.NextOrder(), newId, lines, error))
        {
            log::warning("Couldn't unpack %s: %s.", SceneDocument::NameOf(line).c_str(), error.c_str());
            return;
        }
        const std::string name = lines.top.data.name;
        Execute(std::make_unique<ReplaceInstanceCommand>("Unpack " + name, was, std::move(below), std::move(lines.top), std::move(lines.below)));
        log::info("Unpacked %s: an Empty now, its objects plain objects under it (nested prefabs stay prefabs).", name.c_str());
    }
}
