// RayEngine - the navigation meshes of a scene (docs/plans/navigation.md, N1): one per agent type,
// built tile by tile in the background, the tiles nearest the camera first. Each frame the owner's
// thread gathers a few tiles' triangles (what agents walk on: physics/PhysicsWorld::FixedTriangles,
// within a time budget) and hands them to worker threads, which build every type's tile from them;
// finished tiles are added at the next Update. Nothing here knows about the scene: the triangles come
// from `Gather`.
//
// No GPU, so it is tested (tests/NavigationTests.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "navigation/NavMesh.h"

#include <donut/core/math/math.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ray
{
    class NavWorld
    {
    public:
        // The triangles (three corners each, world space) of what agents walk on inside a box.
        using Gather = std::function<void(const donut::math::float3& min, const donut::math::float3& max,
            std::vector<donut::math::float3>& triangles)>;

        NavWorld() = default;
        ~NavWorld();
        NavWorld(const NavWorld&) = delete;
        NavWorld& operator=(const NavWorld&) = delete;

        // Starts building `types`' meshes over the box from `min` to `max` (the scene's fixed
        // geometry), with `threads` workers (0: built on the owner's thread, within Update's budget).
        void Begin(std::vector<NavAgentType> types, const donut::math::float3& min, const donut::math::float3& max,
            unsigned threads = DefaultThreads());
        // The waters ground isn't walked under (before Begin: tiles already handed out keep what they had).
        void SetWater(std::vector<NavWater> water);
        // Only tiles within `radius` metres across of `centre` are built (the editor's view of it); 0: all.
        void SetArea(const donut::math::float3& centre, float radius);
        // A frame: finished tiles added; then tiles gathered, nearest `focus` first, until `budgetMs` of
        // this thread's time is spent (with no workers, built here too).
        void Update(const donut::math::float3& focus, const Gather& gather, double budgetMs);
        // What agents walk on changed inside this box (a fixed collider came, went or moved): the tiles
        // it touches are built again, in the background as the first time; each keeps what it had until
        // its new one is in. Ready() is false meanwhile. Outside the box given to Begin: nothing.
        // Something changing every frame (a collider moved by code) is followed a build behind: a tile
        // being built is finished and put in, then built once more.
        void Changed(const donut::math::float3& min, const donut::math::float3& max);
        // Every tile built now, on this thread (tests, and a game build's headless runs).
        void Finish(const Gather& gather);
        void End();

        [[nodiscard]] bool Running() const { return !m_meshes.empty(); }
        [[nodiscard]] const std::vector<NavAgentType>& Types() const { return m_types; }
        // A type's mesh by its place in Types(); null if none.
        [[nodiscard]] const NavMesh* Mesh(size_t type) const { return type < m_meshes.size() ? m_meshes[type].get() : nullptr; }
        // A type's place by name; -1 if none.
        [[nodiscard]] int TypeIndex(const std::string& name) const;
        // Tiles finished, and all there are to build (within the area).
        [[nodiscard]] size_t TilesBuilt() const { return m_built; }
        [[nodiscard]] size_t TilesTotal() const { return m_total; }
        [[nodiscard]] bool Ready() const { return Running() && m_built >= m_total; }

        static unsigned DefaultThreads();

    private:
        struct Job
        {
            int x = 0, z = 0;
            std::shared_ptr<std::vector<donut::math::float3>> triangles;
            std::shared_ptr<const std::vector<NavWater>> water;
        };
        struct Result
        {
            int x = 0, z = 0;
            std::vector<NavTileData> tiles;   // one per type, in order
        };
        void Work();
        void AddResults();
        Result Build(const Job& job) const;
        bool InArea(int x, int z) const;

        std::vector<NavAgentType> m_types;
        std::vector<std::unique_ptr<NavMesh>> m_meshes;
        float m_padding = 0.f;
        std::shared_ptr<const std::vector<NavWater>> m_water = std::make_shared<std::vector<NavWater>>();
        std::vector<char> m_queued;           // tiles x * z: handed out (or built)
        std::vector<char> m_done;             // built, as it is now
        std::vector<char> m_again;            // changed while being built: built once more when that's in
        donut::math::float3 m_areaCentre = { 0.f, 0.f, 0.f };
        float m_areaRadius = 0.f;
        size_t m_built = 0, m_total = 0, m_pending = 0;

        std::vector<std::thread> m_workers;
        std::mutex m_mutex;
        std::condition_variable m_wake;
        std::deque<Job> m_jobs;
        std::vector<Result> m_results;
        bool m_stopping = false;
    };
}
