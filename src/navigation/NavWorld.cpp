// RayEngine - the navigation meshes of a scene (NavWorld.h).
// Copyright (c) 2026 RayEngine contributors.

#include "navigation/NavWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

using namespace donut::math;

namespace ray
{
    NavWorld::~NavWorld()
    {
        End();
    }

    unsigned NavWorld::DefaultThreads()
    {
        // Half the machine's threads, at most 6: the frame's own work keeps the rest.
        const unsigned machine = std::max(1u, std::thread::hardware_concurrency());
        return std::clamp(machine / 2u, 1u, 6u);
    }

    void NavWorld::Begin(std::vector<NavAgentType> types, const float3& min, const float3& max, unsigned threads)
    {
        End();
        m_types = std::move(types);
        m_padding = 0.f;
        for (const NavAgentType& type : m_types)
        {
            auto mesh = std::make_unique<NavMesh>(type);
            if (!mesh->Init(min, max))
                continue;
            m_padding = std::max(m_padding, NavTilePadding(type));
            m_meshes.push_back(std::move(mesh));
        }
        if (m_meshes.size() != m_types.size())
        {
            m_meshes.clear();   // (all or none: types and meshes keep the same places)
            return;
        }
        if (m_meshes.empty())
            return;
        m_queued.assign(size_t(m_meshes[0]->TilesX()) * size_t(m_meshes[0]->TilesZ()), 0);
        m_done.assign(m_queued.size(), 0);
        m_again.assign(m_queued.size(), 0);
        m_total = 0;
        for (int z = 0; z < m_meshes[0]->TilesZ(); ++z)
            for (int x = 0; x < m_meshes[0]->TilesX(); ++x)
                m_total += InArea(x, z) ? 1 : 0;
        m_stopping = false;
        for (unsigned i = 0; i < threads; ++i)
            m_workers.emplace_back([this] { Work(); });
    }

    void NavWorld::SetArea(const float3& centre, float radius)
    {
        m_areaCentre = centre;
        m_areaRadius = radius;
        if (m_meshes.empty())
            return;
        m_total = 0;
        size_t built = 0;
        for (int z = 0; z < m_meshes[0]->TilesZ(); ++z)
            for (int x = 0; x < m_meshes[0]->TilesX(); ++x)
                if (InArea(x, z))
                {
                    ++m_total;
                    built += m_done[size_t(z) * size_t(m_meshes[0]->TilesX()) + size_t(x)] ? 1 : 0;
                }
        m_built = built;
    }

    void NavWorld::Changed(const float3& min, const float3& max)
    {
        if (m_meshes.empty())
            return;
        const NavMesh& grid = *m_meshes[0];
        for (int z = 0; z < grid.TilesZ(); ++z)
            for (int x = 0; x < grid.TilesX(); ++x)
            {
                // (With the tile's margin: what stands just outside a tile still shapes its edge.)
                float3 tileMin, tileMax;
                grid.TileBounds(x, z, m_padding, tileMin, tileMax);
                if (max.x < tileMin.x || min.x > tileMax.x || max.z < tileMin.z || min.z > tileMax.z)
                    continue;
                const size_t at = size_t(z) * size_t(grid.TilesX()) + size_t(x);
                if (!m_queued[at])
                    continue;   // (not handed out yet: it will see the world as it is then)
                if (m_done[at])
                {
                    m_done[at] = 0;
                    m_queued[at] = 0;
                    if (InArea(x, z) && m_built > 0)
                        --m_built;
                }
                else
                    // Being built now, from the world as it was: let that finish and go in (dropping it
                    // and starting over meant a collider moved every frame never got a tile built:
                    // 2026-11-25), then once more.
                    m_again[at] = 1;
            }
    }

    void NavWorld::SetWater(std::vector<NavWater> water)
    {
        m_water = std::make_shared<const std::vector<NavWater>>(std::move(water));
    }

    bool NavWorld::InArea(int x, int z) const
    {
        if (m_areaRadius <= 0.f || m_meshes.empty())
            return true;
        float3 min, max;
        m_meshes[0]->TileBounds(x, z, 0.f, min, max);
        const float dx = std::max({ min.x - m_areaCentre.x, 0.f, m_areaCentre.x - max.x });
        const float dz = std::max({ min.z - m_areaCentre.z, 0.f, m_areaCentre.z - max.z });
        return dx * dx + dz * dz <= m_areaRadius * m_areaRadius;
    }

    int NavWorld::TypeIndex(const std::string& name) const
    {
        for (size_t i = 0; i < m_types.size(); ++i)
            if (m_types[i].name == name)
                return int(i);
        return -1;
    }

    NavWorld::Result NavWorld::Build(const Job& job) const
    {
        Result result;
        result.x = job.x;
        result.z = job.z;
        result.tiles.reserve(m_meshes.size());
        for (const auto& mesh : m_meshes)
            result.tiles.push_back(mesh->MakeTile(job.x, job.z, *job.triangles, job.water ? *job.water : std::vector<NavWater>()));
        return result;
    }

    void NavWorld::Work()
    {
        for (;;)
        {
            Job job;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [this] { return m_stopping || !m_jobs.empty(); });
                if (m_stopping)
                    return;
                job = std::move(m_jobs.front());
                m_jobs.pop_front();
            }
            Result result = Build(job);
            std::lock_guard lock(m_mutex);
            m_results.push_back(std::move(result));
        }
    }

    void NavWorld::AddResults()
    {
        std::vector<Result> results;
        {
            std::lock_guard lock(m_mutex);
            results.swap(m_results);
        }
        for (const Result& result : results)
        {
            --m_pending;
            const size_t at = size_t(result.z) * size_t(m_meshes[0]->TilesX()) + size_t(result.x);
            for (size_t t = 0; t < result.tiles.size() && t < m_meshes.size(); ++t)
                m_meshes[t]->AddTile(result.tiles[t]);
            if (m_again[at])
            {
                m_again[at] = 0;
                m_queued[at] = 0;   // (changed while it was built: once more)
            }
            else if (!m_done[at])
            {
                m_done[at] = 1;
                m_built += InArea(result.x, result.z) ? 1 : 0;
            }
        }
    }

    void NavWorld::Update(const float3& focus, const Gather& gather, double budgetMs)
    {
        if (m_meshes.empty())
            return;
        AddResults();
        const auto started = std::chrono::steady_clock::now();
        const NavMesh& grid = *m_meshes[0];
        const size_t limit = m_workers.empty() ? 1 : m_workers.size() * 2;   // (jobs waiting at most: the rest wait for the next frame's nearest)
        while (m_pending < limit || m_workers.empty())
        {
            // The nearest tile not yet handed out (a scan: a few thousand tiles at most).
            int bestX = -1, bestZ = -1;
            float best = std::numeric_limits<float>::max();
            for (int z = 0; z < grid.TilesZ(); ++z)
                for (int x = 0; x < grid.TilesX(); ++x)
                {
                    if (m_queued[size_t(z) * size_t(grid.TilesX()) + size_t(x)] || !InArea(x, z))
                        continue;
                    float3 min, max;
                    grid.TileBounds(x, z, 0.f, min, max);
                    const float dx = (min.x + max.x) * 0.5f - focus.x, dz = (min.z + max.z) * 0.5f - focus.z;
                    const float d = dx * dx + dz * dz;
                    if (d < best)
                    {
                        best = d;
                        bestX = x;
                        bestZ = z;
                    }
                }
            if (bestX < 0)
                break;
            m_queued[size_t(bestZ) * size_t(grid.TilesX()) + size_t(bestX)] = 1;
            Job job;
            job.x = bestX;
            job.z = bestZ;
            job.triangles = std::make_shared<std::vector<float3>>();
            job.water = m_water;
            float3 min, max;
            grid.TileBounds(bestX, bestZ, m_padding, min, max);
            if (gather)
                gather(min, max, *job.triangles);
            ++m_pending;
            if (m_workers.empty())
            {
                Result result = Build(job);
                std::lock_guard lock(m_mutex);
                m_results.push_back(std::move(result));
            }
            else
            {
                std::lock_guard lock(m_mutex);
                m_jobs.push_back(std::move(job));
                m_wake.notify_one();
            }
            if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() >= budgetMs)
                break;
        }
        if (m_workers.empty())
            AddResults();
    }

    void NavWorld::Finish(const Gather& gather)
    {
        while (Running() && m_built < m_total)
        {
            const size_t before = m_built;
            Update(m_areaCentre, gather, std::numeric_limits<double>::max());
            if (!m_workers.empty())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            else if (m_built == before)
                break;
        }
    }

    void NavWorld::End()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stopping = true;
            m_jobs.clear();
        }
        m_wake.notify_all();
        for (std::thread& worker : m_workers)
            worker.join();
        m_workers.clear();
        m_results.clear();
        m_meshes.clear();
        m_types.clear();
        m_queued.clear();
        m_done.clear();
        m_again.clear();
        m_built = m_total = m_pending = 0;
        m_stopping = false;
    }
}
