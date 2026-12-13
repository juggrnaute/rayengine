// RayEngine - the asset preview: until scene files exist (step 4), opening a project shows every
// mesh in Assets/ standing in a row on a grey floor, lit by a large light panel overhead (the
// only light, since the real-time renderer has no sky yet). Temporary; step 4 replaces it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MeshData.h"

#include <vector>

namespace ray
{
    struct PreviewStage
    {
        // Where to put each mesh's origin so the meshes stand side by side on the floor (y = 0),
        // in the order given, centred on x = 0, with a gap between neighbours.
        std::vector<donut::math::float3> positions;
        MeshData floor;     // grey quad under everything, facing up
        MeshData light;     // emissive quad above everything, facing down
        donut::math::box3 contents = donut::math::box3::empty();   // the meshes once placed, for framing the camera
    };

    // `bounds` are the meshes' own bounds (MeshData::bounds). An empty list still gives a floor and
    // a light, so an empty project shows something.
    PreviewStage BuildPreviewStage(const std::vector<donut::math::box3>& bounds, float gap = 0.5f);

    // Just the floor and light, around content already placed (the preview's row). Fills
    // stage.floor and stage.light. (Scenes don't get them: they build their own.)
    void BuildStageAround(const donut::math::box3& contents, PreviewStage& stage);
}
