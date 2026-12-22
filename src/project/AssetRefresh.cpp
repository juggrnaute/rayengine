// RayEngine - what an asset change means for the view.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AssetRefresh.h"

namespace ray
{
    AssetRefreshNeed RefreshForAssetEvent(const AssetEvent& event, AssetType type, bool drawn, bool prefabMode, bool unread)
    {
        using Kind = AssetEvent::Kind;
        AssetRefreshNeed need;
        const bool moved = event.kind == Kind::Renamed;
        const bool rendered = type == AssetType::Mesh || type == AssetType::Material || type == AssetType::Texture;
        if (rendered && !moved && (event.kind == Kind::Added || drawn))
            need.refresh = AssetRefresh::RenderMeshes;
        if (type == AssetType::Prefab && (!moved || prefabMode || unread))
            need.refresh = event.kind == Kind::Removed ? AssetRefresh::Everything : AssetRefresh::Prefabs;
        if (type == AssetType::Texture && !moved && event.kind != Kind::SidecarChanged && (event.kind != Kind::Removed || drawn))
            need.texturesStale = true;
        return need;
    }
}
