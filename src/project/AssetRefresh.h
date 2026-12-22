// RayEngine - what an asset change means for the view (the editor watching Assets/): nothing, the
// meshes uploaded again, the prefabs read again, or the scene loaded again. Kept apart from the
// viewer so it's tested: moving, renaming and deleting assets in the Explorer held the editor for a
// second or two each time while every mesh and texture was uploaded again (2026-10-27).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetDatabase.h"

namespace ray
{
    // In order of how much is redone (the viewer's own Refresh has the same order).
    enum class AssetRefresh { None = 0, RenderMeshes = 1, Prefabs = 2, Everything = 3 };

    struct AssetRefreshNeed
    {
        AssetRefresh refresh = AssetRefresh::None;
        bool texturesStale = false;     // the texture cache's copy is read again at the next rebuild
    };

    // For one event of an asset of `type`. `drawn`: the asset is among what's drawn now (a mesh,
    // material or texture). `prefabMode`: a prefab is open in prefab edit mode. `unread`: a prefab the
    // open scene doesn't know. The open scene's own file is the viewer's to judge.
    // - Moved or renamed: nothing (everything refers to assets by GUID, and what's on the GPU stays
    //   right), but a prefab followed in prefab edit mode, or one the scene couldn't read before (looked
    //   for at its old path: the Import Assistant's Finish names the pack's folder as the scene opens).
    // - A mesh, material or texture removed, changed or with its sidecar changed: the meshes again if
    //   it's drawn; else nothing (a changed texture is still read again at the next rebuild).
    // - Added: the meshes again (it may be one a scene was missing: a deletion undone).
    // - A prefab: read again; removed, the scene again.
    AssetRefreshNeed RefreshForAssetEvent(const AssetEvent& event, AssetType type, bool drawn, bool prefabMode, bool unread = false);
}
