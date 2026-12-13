// RayEngine - froxel fog, before the light pass (step F4e): per column of the grid, the farthest
// surface its pixels show, and the farthest of it and the eight columns around it, in metres along
// the camera's axis (the G-buffer's depth; the sky is very far). FogLight skips the cells behind
// the second (nobody sees them: the softening and the composite reach one column over) and keeps
// its sample points in front of the first.
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"

// The farthest depth over one column's pixels (the grid spans the screen evenly).
float ColumnFarthest(int2 column, uint2 screen)
{
    const int2 grid = int2(g_Fog.gridSize.xy);
    if (any(column < 0) || any(column >= grid))
        return 0.0;
    const uint2 lo = uint2(column) * screen / uint2(grid);
    const uint2 hi = max(uint2(column + 1) * screen / uint2(grid), lo + 1);
    float farthest = 0.0;
    for (uint y = lo.y; y < hi.y; ++y)
        for (uint x = lo.x; x < hi.x; ++x)
            farthest = max(farthest, t_ViewZ[uint2(x, y)]);
    return farthest;
}

// In two steps (2026-11-13: one step worked each column's eight neighbours out again, so every
// pixel of the screen was read nine times; about 0.1 ms on the RTX 5050 at 768 x 399). `main`: each
// column's own farthest, into a texture of its own. `Widen`: the farthest of it and the eight round
// it, read from that (t_TileDepth here: the first step's texture). The same numbers as before.
[numthreads(FOG_GROUP_XY, FOG_GROUP_XY, 1)]
void main(uint2 column : SV_DispatchThreadID)
{
    if (any(column >= g_Fog.gridSize.xy))
        return;
    uint2 screen;
    t_ViewZ.GetDimensions(screen.x, screen.y);
    const float own = ColumnFarthest(int2(column), screen);
    u_TileDepth[column] = float2(own, own);
}

[numthreads(FOG_GROUP_XY, FOG_GROUP_XY, 1)]
void Widen(uint2 column : SV_DispatchThreadID)
{
    if (any(column >= g_Fog.gridSize.xy))
        return;
    const int2 grid = int2(g_Fog.gridSize.xy);
    const float own = t_TileDepth[column].x;
    float near = own;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
        {
            const int2 at = int2(column) + int2(dx, dy);
            if (all(at >= 0) && all(at < grid))   // (off the grid: nothing, as before)
                near = max(near, t_TileDepth[at].x);
        }
    u_TileDepth[column] = float2(own, near);
}
