// RayEngine - one agent type's navigation mesh (docs/plans/navigation.md, N1): where something of
// that size can walk, in square tiles built from the triangles of what it walks on (the scene's fixed
// colliders and terrain), and paths found on it. Recast builds a tile, Detour holds them and finds
// paths; both stay inside the .cpp. A tile's data can be made on any thread (MakeTile); adding it and
// every query are the owner's thread's.
//
// No GPU, so it is tested (tests/NavigationTests.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "navigation/NavAgentType.h"

#include <donut/core/math/math.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class dtNavMesh;

namespace ray
{
    // Every navigation mesh's tiles are this many metres a side, whatever the agent's size, so one
    // gathering of a tile's triangles serves every type.
    inline constexpr float kNavTileMetres = 16.f;

    // How finely a type's walkable ground is measured: a cell of half its radius (so 16 metres is a
    // whole number of cells), never finer than 5 cm or coarser than 50 cm; heights at half that.
    struct NavCells
    {
        float size = 0.15f;         // metres across a cell
        float height = 0.075f;      // metres a step of height
        int perTile = 107;          // cells along a tile's side
    };
    NavCells NavCellsFor(const NavAgentType& type);

    // A tile's built data, ready to add (made by MakeTile on any thread). Empty: nothing walkable.
    struct NavTileData
    {
        int x = 0, z = 0;
        std::shared_ptr<std::vector<uint8_t>> bytes;   // Detour's tile (null: none)
    };

    // A body of water (N2), for agent types with a Max Water Depth (NavAgentType::maxWaterDepth; none
    // by default: the ground under water is walked like any other): for those, ground more than that
    // depth below `level` inside it isn't walkable. `everywhere`: a sea, with
    // no edge; else a rectangle on the ground plane: `centre` (x, z), `axisX` (its width's way, a length
    // of 1; its length's way is square to it) and half its width and length.
    struct NavWater
    {
        float level = 0.f;
        bool everywhere = false;
        donut::math::float2 centre = { 0.f, 0.f };
        donut::math::float2 axisX = { 1.f, 0.f };
        donut::math::float2 halfSize = { 0.f, 0.f };
        [[nodiscard]] bool Covers(float x, float z) const;
    };
    class NavMesh
    {
    public:
        explicit NavMesh(const NavAgentType& type);
        ~NavMesh();
        NavMesh(const NavMesh&) = delete;
        NavMesh& operator=(const NavMesh&) = delete;

        // Room for every tile of the box from `min` to `max` (the world's fixed geometry); false if
        // Detour couldn't make it.
        bool Init(const donut::math::float3& min, const donut::math::float3& max);
        [[nodiscard]] const NavAgentType& Type() const { return m_type; }
        [[nodiscard]] int TilesX() const { return m_tilesX; }
        [[nodiscard]] int TilesZ() const { return m_tilesZ; }

        // A tile's box on the ground plane (y: the world's), and the same widened by what building it
        // looks at past its edges (`padding` metres: NavTilePadding).
        void TileBounds(int x, int z, float padding, donut::math::float3& min, donut::math::float3& max) const;

        // Builds tile (x, z) from `triangles` (three corners each, world space, counter-clockwise seen
        // from the side they face): the walkable part of them for this type. Any thread; reads only
        // what Init set.
        // Ground under `water` deeper than the type's Max Water Depth is left out (0: none is).
        [[nodiscard]] NavTileData MakeTile(int x, int z, const std::vector<donut::math::float3>& triangles,
            const std::vector<NavWater>& water = {}) const;
        // Puts a made tile in (replacing what was there); the owner's thread.
        void AddTile(const NavTileData& tile);
        void RemoveTile(int x, int z);
        [[nodiscard]] size_t TileCount() const;
        [[nodiscard]] size_t PolygonCount() const;

        // ---- Queries (the owner's thread) ----
        // The nearest walkable point within `reach` metres across and `reachUp` up and down; false if none.
        bool NearestPoint(const donut::math::float3& at, float reach, float reachUp, donut::math::float3& out) const;
        // A path from `from` to `to` (each snapped to the nearest walkable point within 2 m across, 4 m up
        // and down): its corners, `from`'s first and the last `to`'s or, if `to` can't be reached, the
        // nearest reachable point to it (`complete` false then). False if no path starts.
        bool FindPath(const donut::math::float3& from, const donut::math::float3& to, std::vector<donut::math::float3>& points,
            bool* complete = nullptr) const;
        // A walkable point picked at random within `radius` metres across of `centre`, among the ground
        // that can be walked to from it (`centre` snapped as FindPath's ends are); `random` gives numbers
        // from 0 up to 1. False if `centre` is near no ground.
        bool RandomPointNear(const donut::math::float3& centre, float radius, const std::function<float()>& random,
            donut::math::float3& out) const;
        // Every walkable polygon with a corner within `radius` metres across of `centre` (0: all), its
        // corners in order: for drawing.
        void ForEachPolygon(const donut::math::float3& centre, float radius,
            const std::function<void(const donut::math::float3* corners, int count)>& visit) const;

    private:
        NavAgentType m_type;
        NavCells m_cells;
        donut::math::float3 m_min = { 0.f, 0.f, 0.f }, m_max = { 0.f, 0.f, 0.f };
        int m_tilesX = 0, m_tilesZ = 0;
        struct Detour;
        std::unique_ptr<Detour> m_detour;

    public:
        // Detour's own mesh, for the crowd that walks on it (NavCrowd); null before Init.
        [[nodiscard]] dtNavMesh* DetourMesh() const;
    };

    // How far past a tile's edges building it looks, for a type: its radius' worth of cells and a few more.
    float NavTilePadding(const NavAgentType& type);
}
