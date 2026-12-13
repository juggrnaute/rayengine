// RayEngine - Unpack Prefab's new scene lines (EditorPrefabTools.cpp; 2026-11-18): an instance,
// its prefab's file with the instance's changes folded in (SceneDocument::FoldIntoPrefab), becomes
// plain objects. No ImGui, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneDocument.h"

#include <functional>
#include <string>
#include <vector>

namespace ray
{
    struct UnpackedLines
    {
        SceneDocument::Snapshot top;                 // the instance's own line, same ID: an Empty, or a variant's base
        std::vector<SceneDocument::Snapshot> below;  // parents first: the prefab's objects, then what was placed inside
    };

    // `was` and `inside`: the instance's snapshot and those of the lines placed inside it. `folded`: its
    // prefab's file with its changes in. `name`: the prefab's name (the Empty's, when the instance has
    // none of its own). `newId`: a scene line ID no line has. Fails (`error`) on a file with no root, or
    // objects hanging from each other in a loop.
    bool UnpackLines(const SceneDocument::Snapshot& was, const std::vector<SceneDocument::Snapshot>& inside, const PrefabFileData& folded,
        const std::string& name, uint32_t nextOrder, const std::function<std::string()>& newId, UnpackedLines& out, std::string& error);
}
