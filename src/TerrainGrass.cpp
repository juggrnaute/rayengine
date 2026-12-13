// RayEngine - a terrain's grass (terrain T7, decision 0009).
// Copyright (c) 2026 RayEngine contributors.

#include "TerrainGrass.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <atomic>
#include <system_error>
#include <thread>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr float kRadians = 0.01745329f;

        uint64_t Mix(uint64_t x)
        {
            x += 0x9e3779b97f4a7c15ull;
            x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
            x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
            return x ^ (x >> 31);
        }

        // 0 to 1 (never 1), the k-th number of `key`.
        float Chance(uint64_t key, uint32_t k)
        {
            return float(Mix(key ^ (uint64_t(k + 1) * 0xd1b54a32d192ed03ull)) >> 40) * (1.f / 16777216.f);
        }

        // Runs job(0 .. count - 1) on the computer's cores, one item at a time each (a tile is big
        // enough work to be worth a thread: about a millisecond).
        void EachOnCores(size_t count, const std::function<void(size_t)>& job)
        {
            const size_t threads = std::min<size_t>(std::max(std::thread::hardware_concurrency(), 1u), count);
            std::atomic<size_t> next{ 0 };
            auto worker = [&] {
                for (size_t i; (i = next.fetch_add(1)) < count;)
                    job(i);
            };
            std::vector<std::thread> pool;
            pool.reserve(threads);
            try
            {
                for (size_t i = 1; i < threads; ++i)
                    pool.emplace_back(worker);
            }
            catch (const std::system_error&)
            {
                // (No more threads to be had: the ones made, and this one, do the rest.)
            }
            worker();
            for (std::thread& thread : pool)
                thread.join();
        }

        uint64_t TileKey(uint32_t seed, int tx, int tz)
        {
            return Mix((uint64_t(seed) << 32) ^ Mix((uint64_t(uint32_t(tx)) << 32) | uint32_t(tz)));
        }
    }

    GrassKind ReadGrassKind(const Json::Value& entry,
        const std::function<const HeightImage*(const std::string& guid)>& image,
        const std::function<const HeightImage*(const std::string& layerId)>& layer, std::vector<std::string>* unknown)
    {
        auto number = [&](const char* field, float fallback) { return entry[field].isNumeric() ? entry[field].asFloat() : fallback; };
        GrassKind kind;
        kind.id = entry["id"].isString() ? entry["id"].asString() : std::string();
        // The scatter's seed: its id's (so two types never grow in the same spots) and its Seed.
        uint32_t hash = 2166136261u;
        for (char c : kind.id)
            hash = (hash ^ uint8_t(c)) * 16777619u;
        kind.seed = hash ^ (uint32_t(std::clamp(number("seed", 0.f), 0.f, 1.0e9f)) * 0x9e3779b1u);
        kind.density = std::clamp(number("density", 2.f), 0.f, kGrassMaxDensity);
        if (entry["enabled"].isBool() && !entry["enabled"].asBool())
            kind.density = 0.f;   // (switched off: grows nothing, its settings kept)
        kind.minScale = std::max(number("minScale", 0.8f), 0.01f);
        kind.maxScale = std::max(number("maxScale", 1.2f), 0.01f);
        if (kind.maxScale < kind.minScale)
            std::swap(kind.minScale, kind.maxScale);
        kind.followSlope = std::clamp(number("followSlope", 0.5f), 0.f, 1.f);
        if (entry.isMember("spacing"))   // (a tree type)
            kind.spacing = std::clamp(number("spacing", 10.f), 1.f, 1000.f);
        ReadRuleFilters(entry["rules"], kind.rule, image, layer, unknown);
        // No rules (or none this engine can read): everywhere, so a new type shows at once.
        bool any = false;
        for (const RuleFilter& f : kind.rule.filters)
            any = any || (f.input != RuleInput::Unknown && !(f.input == RuleInput::Map && !f.map));
        if (!any)
        {
            kind.rule.filters.clear();
            kind.rule.coversAll = true;
        }
        // (Noise read no finer than a quarter metre: finer octaves wouldn't move a clump.)
        for (RuleFilter& f : kind.rule.filters)
            f.noise.spacing = 0.25f;
        return kind;
    }

    namespace
    {
        // A clump at (x, z) metres if its rules (and painting) let it grow there: its height, size,
        // turn and chances from `key`.
        bool PlaceClump(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights, float x, float z,
            uint64_t key, uint32_t spot, GrassClump& clump)
        {
            if (x < 0.f || z < 0.f || x >= shape.width || z >= shape.length)
                return false;
            const float u = x / shape.width, v = z / shape.length;
            // The rules' result with its painting on top (T7b), as a layer's (decision 0008).
            float grows = kind.rule.coversAll ? 1.f : EvaluateRule(kind.rule, shape, heights, u, v);
            if (kind.paint)
                grows = std::clamp(grows + SamplePaint(*kind.paint, u, v), 0.f, 1.f);
            if (grows < 1.f && Chance(key, 2) >= grows)
                return false;
            const GroundAt ground = SampleGround(shape, heights, u, v);
            clump.position = float3(x, ground.height, z);
            clump.scale = kind.minScale + (kind.maxScale - kind.minScale) * Chance(key, 3);
            clump.showChance = Chance(key, 4);
            clump.spot = spot;
            // Upright, leaning part way to the ground's normal, turned at random about its own up.
            const float slope = ground.slope * kRadians, facing = ground.direction * kRadians;
            const float3 normal(std::sin(facing) * std::sin(slope), std::cos(slope), -std::cos(facing) * std::sin(slope));
            const float3 up = normalize(lerp(float3(0.f, 1.f, 0.f), normal, kind.followSlope));
            const quat yaw = rotationQuat(float3(0.f, 1.f, 0.f), Chance(key, 5) * 6.2831853f);
            const float3 axis = cross(float3(0.f, 1.f, 0.f), up);
            const float sine = length(axis);
            clump.rotation = sine > 1e-5f ? rotationQuat(axis / sine, std::atan2(sine, up.y)) * yaw : yaw;
            return true;
        }

        // A tree square's key and its tree's spot (somewhere inside it, never at its edge).
        uint64_t SquareKey(const GrassKind& kind, int cx, int cz)
        {
            return TileKey(kind.seed ^ 0x7a3c9e1bu, cx, cz);
        }
        float2 SquareSpot(const GrassKind& kind, int cx, int cz)
        {
            const uint64_t key = SquareKey(kind, cx, cz);
            return float2((float(cx) + 0.1f + 0.8f * Chance(key, 0)) * kind.spacing, (float(cz) + 0.1f + 0.8f * Chance(key, 1)) * kind.spacing);
        }

        // Trees (T6b): one spot in each Spacing-sized cell of a grid over the whole terrain, somewhere
        // inside it (never at its edge, so neighbours never touch), keyed by the cell alone: a tree's
        // spot is the same whatever the tiles, the rules or the ground. A tile takes the cells whose
        // spot falls in it.
        void MakeSpacedClumps(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights,
            int tx, int tz, std::vector<GrassClump>& out)
        {
            const float cell = kind.spacing;
            const float x0 = float(tx) * kGrassTileSize, z0 = float(tz) * kGrassTileSize;
            const int cx0 = int(std::floor(x0 / cell)) - 1, cx1 = int(std::floor((x0 + kGrassTileSize) / cell)) + 1;
            const int cz0 = int(std::floor(z0 / cell)) - 1, cz1 = int(std::floor((z0 + kGrassTileSize) / cell)) + 1;
            for (int cz = cz0; cz <= cz1; ++cz)
                for (int cx = cx0; cx <= cx1; ++cx)
                {
                    if (cx < 0 || cz < 0)
                        continue;
                    if (kind.treeEdits && kind.treeEdits->erased.count(TreeSquareKey(cx, cz)))
                        continue;   // (erased by hand: T6c)
                    const uint64_t key = SquareKey(kind, cx, cz);
                    const float2 spot = SquareSpot(kind, cx, cz);
                    const float x = spot.x, z = spot.y;
                    if (x < x0 || x >= x0 + kGrassTileSize || z < z0 || z >= z0 + kGrassTileSize)
                        continue;   // (another tile's)
                    GrassClump clump;
                    if (PlaceClump(kind, shape, heights, x, z, key, uint32_t(cz) * 65536u + uint32_t(cx), clump))
                        out.push_back(clump);
                }
            // Trees placed by hand (T6c) in this tile: where they were put, whatever the rules; their
            // height follows the ground.
            if (kind.treeEdits)
                for (size_t i = 0; i < kind.treeEdits->placed.size(); ++i)
                {
                    const TerrainTreeEdits::Placed& tree = kind.treeEdits->placed[i];
                    if (tree.x < x0 || tree.x >= x0 + kGrassTileSize || tree.z < z0 || tree.z >= z0 + kGrassTileSize
                        || tree.x >= shape.width || tree.z >= shape.length)
                        continue;
                    const float u = tree.x / shape.width, v = tree.z / shape.length;
                    const GroundAt ground = SampleGround(shape, heights, u, v);
                    GrassClump clump;
                    clump.position = float3(tree.x, ground.height, tree.z);
                    clump.scale = tree.scale;
                    clump.showChance = 0.f;
                    clump.spot = 0x80000000u | uint32_t(i);
                    const float slope = ground.slope * kRadians, facing = ground.direction * kRadians;
                    const float3 normal(std::sin(facing) * std::sin(slope), std::cos(slope), -std::cos(facing) * std::sin(slope));
                    const float3 up = normalize(lerp(float3(0.f, 1.f, 0.f), normal, kind.followSlope));
                    const quat yaw = rotationQuat(float3(0.f, 1.f, 0.f), tree.yaw);
                    const float3 axis = cross(float3(0.f, 1.f, 0.f), up);
                    const float sine = length(axis);
                    clump.rotation = sine > 1e-5f ? rotationQuat(axis / sine, std::atan2(sine, up.y)) * yaw : yaw;
                    out.push_back(clump);
                }
        }
    }

    void MakeGrassClumps(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights,
        int tx, int tz, std::vector<GrassClump>& out)
    {
        out.clear();
        if (kind.density <= 0.f || shape.width <= 0.f || shape.length <= 0.f)
            return;
        if (kind.spacing > 0.f)
        {
            MakeSpacedClumps(kind, shape, heights, tx, tz, out);
            return;
        }
        const uint64_t tileKey = TileKey(kind.seed, tx, tz);
        const float expected = kind.density * kGrassTileSize * kGrassTileSize;
        const uint32_t spots = uint32_t(expected) + (Chance(tileKey, 0) < expected - std::floor(expected) ? 1u : 0u);
        out.reserve(size_t(float(spots) * 0.5f));
        for (uint32_t spot = 0; spot < spots; ++spot)
        {
            const uint64_t key = Mix(tileKey ^ (uint64_t(spot) * 0x9e3779b97f4a7c15ull));
            const float x = (float(tx) + Chance(key, 0)) * kGrassTileSize;
            const float z = (float(tz) + Chance(key, 1)) * kGrassTileSize;
            GrassClump clump;
            if (PlaceClump(kind, shape, heights, x, z, key, spot, clump))
                out.push_back(clump);
        }
    }

    float SamplePaint(const TerrainLayerPaint& paint, float u, float v)
    {
        const int n = paint.resolution;
        if (n < 1 || paint.values.size() != size_t(n) * size_t(n))
            return 0.f;
        // Texel centres at (i + 0.5) / n, as the brush paints them.
        const float x = std::clamp(u * float(n) - 0.5f, 0.f, float(n - 1));
        const float z = std::clamp(v * float(n) - 0.5f, 0.f, float(n - 1));
        const int x0 = std::min(int(x), n - 1), z0 = std::min(int(z), n - 1);
        const int x1 = std::min(x0 + 1, n - 1), z1 = std::min(z0 + 1, n - 1);
        const float fx = x - float(x0), fz = z - float(z0);
        auto at = [&](int px, int pz) { return paint.values[size_t(pz) * size_t(n) + size_t(px)]; };
        const float a = at(x0, z0) + (at(x1, z0) - at(x0, z0)) * fx;
        const float b = at(x0, z1) + (at(x1, z1) - at(x0, z1)) * fx;
        return a + (b - a) * fz;
    }

    float GrassThinning(float distance, float detailDistance)
    {
        if (detailDistance <= 0.f)
            return 0.f;
        const float from = kGrassThinFrom * detailDistance;
        if (distance <= from)
            return 1.f;
        return std::clamp((detailDistance - distance) / (detailDistance - from), 0.f, 1.f);
    }

    namespace
    {
        // Widening in steps of a tenth (each a change of transform as the camera moves): the step
        // for a widening, and back.
        constexpr float kWidenStep = 1.1f;
        uint8_t WidenStep(float widen) { return uint8_t(std::clamp(std::lround(std::log(std::max(widen, 1.f)) / std::log(kWidenStep)), 0l, 255l)); }
        float WidenOf(uint8_t step) { return std::pow(kWidenStep, float(step)); }
    }

    float GrassKeep(float distance, const GrassReach& reach, float* widen)
    {
        float keep = GrassThinning(distance, reach.distance);
        float wider = 1.f;
        if (reach.thinFrom > 0.f && reach.maxWiden > 1.f && distance > reach.thinFrom)
        {
            wider = std::min(distance / reach.thinFrom, reach.maxWiden);
            keep *= 1.f / (wider * wider);
        }
        if (widen)
            *widen = wider;
        return keep;
    }

    int GrassField::TilesX() const { return std::max(int(std::ceil(m_shape.width / kGrassTileSize)), 1); }
    int GrassField::TilesZ() const { return std::max(int(std::ceil(m_shape.length / kGrassTileSize)), 1); }

    void GrassField::Set(std::vector<GrassKind> kinds, const TerrainShape& shape, const std::vector<float>* heights, std::vector<GrassChange>& changes)
    {
        const bool keep = kinds.size() == m_kinds.size() && shape.width == m_shape.width && shape.length == m_shape.length;
        if (!keep)
            Clear(changes);
        m_kinds = std::move(kinds);
        m_shape = shape;
        m_heights = heights;
        m_pools.resize(m_kinds.size());
        InvalidateAll();
        m_changed = true;
    }

    void GrassField::SetHeights(const std::vector<float>* heights)
    {
        m_heights = heights;
        InvalidateAll();
    }

    void GrassField::Invalidate(float x0, float z0, float x1, float z1)
    {
        for (auto& [index, tile] : m_tiles)
        {
            const float tx0 = float(tile.tx) * kGrassTileSize, tz0 = float(tile.tz) * kGrassTileSize;
            if (tx0 < x1 && tx0 + kGrassTileSize > x0 && tz0 < z1 && tz0 + kGrassTileSize > z0)
                tile.stale = true;
        }
    }

    void GrassField::InvalidateAll()
    {
        for (auto& [index, tile] : m_tiles)
            tile.stale = true;
    }

    uint32_t GrassField::Take(uint32_t kind)
    {
        Pool& pool = m_pools[kind];
        if (!pool.free.empty())
        {
            const uint32_t slot = pool.free.back();
            pool.free.pop_back();
            return slot;
        }
        return pool.count++;
    }

    void GrassField::HideTile(Tile& tile, std::vector<GrassChange>& changes)
    {
        for (size_t k = 0; k < tile.slots.size(); ++k)
            for (uint32_t& slot : tile.slots[k])
                if (slot != kGrassNoSlot)
                {
                    changes.push_back({ uint32_t(k), slot, false, {} });
                    if (k < m_pools.size())
                    {
                        m_pools[k].free.push_back(slot);
                        --m_pools[k].shown;
                    }
                    slot = kGrassNoSlot;
                    --m_shown;
                }
        tile.allShown = false;
    }

    void GrassField::AllClumps(uint32_t kind, std::vector<GrassClump>& out) const
    {
        if (kind >= m_kinds.size() || !m_heights)
            return;
        std::vector<GrassClump> tile;
        for (int tz = 0; tz < TilesZ(); ++tz)
            for (int tx = 0; tx < TilesX(); ++tx)
            {
                MakeGrassClumps(m_kinds[kind], m_shape, *m_heights, tx, tz, tile);
                out.insert(out.end(), tile.begin(), tile.end());
            }
    }

    void GrassField::MakeTile(Tile& tile)
    {
        tile.clumps.assign(m_kinds.size(), {});
        tile.slots.assign(m_kinds.size(), {});
        tile.widened.assign(m_kinds.size(), {});
        tile.shownEnd.assign(m_kinds.size(), 0);
        tile.minY = 1e30f;
        tile.maxY = -1e30f;
        for (size_t k = 0; k < m_kinds.size(); ++k)
        {
            MakeGrassClumps(m_kinds[k], m_shape, *m_heights, tile.tx, tile.tz, tile.clumps[k]);
            std::sort(tile.clumps[k].begin(), tile.clumps[k].end(),
                [](const GrassClump& a, const GrassClump& b) { return a.showChance < b.showChance; });
            tile.slots[k].assign(tile.clumps[k].size(), kGrassNoSlot);
            tile.widened[k].assign(tile.clumps[k].size(), 0);
            for (const GrassClump& clump : tile.clumps[k])
            {
                tile.minY = std::min(tile.minY, clump.position.y);
                tile.maxY = std::max(tile.maxY, clump.position.y);
            }
        }
        if (tile.minY > tile.maxY)
            tile.minY = tile.maxY = 0.f;
        tile.stale = false;
        tile.allShown = false;
    }

    void GrassField::Shrink(uint32_t kind, std::vector<GrassChange>& changes)
    {
        if (kind >= m_pools.size())
            return;
        Pool& pool = m_pools[kind];
        const uint32_t target = uint32_t(pool.shown);
        // The free slots below the target take the clumps above it.
        std::vector<uint32_t> low;
        for (uint32_t slot : pool.free)
            if (slot < target)
                low.push_back(slot);
        for (auto& [index, tile] : m_tiles)
            if (kind < tile.slots.size())
                for (size_t c = 0; c < tile.slots[kind].size(); ++c)
                {
                    uint32_t& slot = tile.slots[kind][c];
                    if (slot == kGrassNoSlot || slot < target || low.empty())
                        continue;
                    changes.push_back({ kind, slot, false, {} });
                    slot = low.back();
                    low.pop_back();
                    GrassClump clump = tile.clumps[kind][c];
                    clump.widen = WidenOf(tile.widened[kind][c]);
                    changes.push_back({ kind, slot, true, clump });
                }
        pool.count = target;
        pool.free.clear();
    }

    void GrassField::Clear(std::vector<GrassChange>& changes)
    {
        for (auto& [index, tile] : m_tiles)
            HideTile(tile, changes);
        m_tiles.clear();
        m_stored = 0;
        m_changed = true;
    }

    bool GrassField::Update(const float3& camera, const GrassReach& reach, double budgetMs, std::vector<GrassChange>& changes)
    {
        const float detailDistance = reach.distance;
        if (!m_heights || m_kinds.empty() || detailDistance <= 0.f)
        {
            if (!m_tiles.empty())
                Clear(changes);
            return false;
        }
        using Clock = std::chrono::steady_clock;
        const Clock::time_point start = Clock::now();
        const float range = detailDistance;
        // A tile's nearest and farthest horizontal distance from the camera.
        auto near = [&](int tx, int tz) {
            const float x0 = float(tx) * kGrassTileSize, z0 = float(tz) * kGrassTileSize;
            const float dx = std::max({ x0 - camera.x, 0.f, camera.x - (x0 + kGrassTileSize) });
            const float dz = std::max({ z0 - camera.z, 0.f, camera.z - (z0 + kGrassTileSize) });
            return std::sqrt(dx * dx + dz * dz);
        };
        auto far = [&](int tx, int tz) {
            const float x0 = float(tx) * kGrassTileSize, z0 = float(tz) * kGrassTileSize;
            const float dx = std::max(std::abs(camera.x - x0), std::abs(camera.x - (x0 + kGrassTileSize)));
            const float dz = std::max(std::abs(camera.z - z0), std::abs(camera.z - (z0 + kGrassTileSize)));
            return std::sqrt(dx * dx + dz * dz);
        };

        // Tiles out of range go.
        for (auto it = m_tiles.begin(); it != m_tiles.end();)
            if (near(it->second.tx, it->second.tz) > range)
            {
                HideTile(it->second, changes);
                for (const auto& clumps : it->second.clumps)
                    m_stored -= clumps.size();
                it = m_tiles.erase(it);
                m_changed = true;
            }
            else
                ++it;

        // Tiles in range that are missing or stale, nearest first, as many as the budget allows.
        const int tilesX = TilesX(), tilesZ = TilesZ();
        const int x0 = std::clamp(int(std::floor((camera.x - range) / kGrassTileSize)), 0, tilesX - 1);
        const int x1 = std::clamp(int(std::floor((camera.x + range) / kGrassTileSize)), 0, tilesX - 1);
        const int z0 = std::clamp(int(std::floor((camera.z - range) / kGrassTileSize)), 0, tilesZ - 1);
        const int z1 = std::clamp(int(std::floor((camera.z + range) / kGrassTileSize)), 0, tilesZ - 1);
        std::vector<std::pair<float, uint64_t>> wanted;
        if (camera.x + range >= 0.f && camera.z + range >= 0.f && camera.x - range <= m_shape.width && camera.z - range <= m_shape.length)
            for (int tz = z0; tz <= z1; ++tz)
                for (int tx = x0; tx <= x1; ++tx)
                {
                    const float d = near(tx, tz);
                    if (d > range)
                        continue;
                    const uint64_t index = uint64_t(tz) * uint64_t(tilesX) + uint64_t(tx);
                    const auto found = m_tiles.find(index);
                    if (found == m_tiles.end() || found->second.stale)
                        wanted.push_back({ d, index });
                }
        std::sort(wanted.begin(), wanted.end());
        // Made a batch at a time on the computer's cores (each tile's clumps on their own), until the
        // budget is spent; then the slots of the tiles they replace are freed for them.
        size_t made = 0;
        m_full = false;
        const size_t batch = std::max<size_t>(std::thread::hardware_concurrency(), 4);
        while (made < wanted.size())
        {
            if (made > 0 && std::chrono::duration<double, std::milli>(Clock::now() - start).count() > budgetMs)
                break;
            if (m_stored >= kGrassMaxStored)
            {
                m_full = true;
                wanted.resize(made);   // (not pending: they wait for room, as the camera moves)
                break;
            }
            const size_t count = std::min(batch, wanted.size() - made);
            std::vector<Tile> fresh(count);
            for (size_t t = 0; t < count; ++t)
            {
                const uint64_t index = wanted[made + t].second;
                fresh[t].tx = int(index % uint64_t(tilesX));
                fresh[t].tz = int(index / uint64_t(tilesX));
            }
            EachOnCores(count, [&](size_t t) { MakeTile(fresh[t]); });
            for (size_t t = 0; t < count; ++t)
            {
                Tile& tile = m_tiles[wanted[made + t].second];
                HideTile(tile, changes);   // (a stale one's old clumps: their slots are taken again below)
                for (const auto& clumps : tile.clumps)
                    m_stored -= clumps.size();
                tile = std::move(fresh[t]);
                for (const auto& clumps : tile.clumps)
                    m_stored += clumps.size();
            }
            made += count;
            m_changed = true;
        }
        const bool pending = made < wanted.size();

        // Which clumps show: only worth a look when the camera moved or tiles changed, and then only
        // in tiles not wholly inside the full band (where everything shows).
        const bool moved = length(camera - m_lastCamera) > 0.5f || detailDistance != m_lastReach.distance
            || reach.thinFrom != m_lastReach.thinFrom || reach.maxWiden != m_lastReach.maxWiden;
        if (!moved && !m_changed)
            return pending;
        // Everything shows (unwidened) closer than this.
        float full = kGrassThinFrom * range;
        if (reach.thinFrom > 0.f && reach.maxWiden > 1.f)
            full = std::min(full, reach.thinFrom);
        // Clumps that go are taken out first, so the ones that come take their slots: the pool stays
        // at about the most shown at once.
        struct Coming { Tile* tile; uint32_t kind; uint32_t clump; uint8_t step; };
        std::vector<Coming> coming;
        for (auto& [index, tile] : m_tiles)
        {
            const float up = std::max(std::abs(camera.y - tile.minY), std::abs(camera.y - tile.maxY));
            const float farthest = std::sqrt(far(tile.tx, tile.tz) * far(tile.tx, tile.tz) + up * up);
            const bool inside = farthest <= full;
            if (inside && tile.allShown)
                continue;
            // The most that can show anywhere in the tile (at its nearest point): clumps whose show
            // chance is past it stay hidden, unlooked at.
            const float keepMost = inside ? 1.f : GrassKeep(near(tile.tx, tile.tz), reach);
            for (size_t k = 0; k < tile.clumps.size(); ++k)
            {
                const std::vector<GrassClump>& clumps = tile.clumps[k];
                size_t looked = 0;
                for (; looked < clumps.size() && (inside || clumps[looked].showChance < keepMost); ++looked)
                {
                    const GrassClump& clump = clumps[looked];
                    uint32_t& slot = tile.slots[k][looked];
                    float widen = 1.f;
                    const bool show = inside || clump.showChance < GrassKeep(length(clump.position - camera), reach, &widen);
                    const uint8_t step = show ? WidenStep(widen) : 0;
                    if (show && (slot == kGrassNoSlot || step != tile.widened[k][looked]))
                        coming.push_back({ &tile, uint32_t(k), uint32_t(looked), step });   // (new, or wider or narrower now)
                    else if (!show && slot != kGrassNoSlot)
                    {
                        changes.push_back({ uint32_t(k), slot, false, {} });
                        m_pools[k].free.push_back(slot);
                        --m_pools[k].shown;
                        slot = kGrassNoSlot;
                        --m_shown;
                    }
                }
                // Those past it that showed before (the camera moved away): hidden.
                for (size_t c = looked; c < tile.shownEnd[k]; ++c)
                    if (uint32_t& slot = tile.slots[k][c]; slot != kGrassNoSlot)
                    {
                        changes.push_back({ uint32_t(k), slot, false, {} });
                        m_pools[k].free.push_back(slot);
                        --m_pools[k].shown;
                        slot = kGrassNoSlot;
                        --m_shown;
                    }
                tile.shownEnd[k] = uint32_t(looked);
            }
            tile.allShown = inside;
        }
        for (const Coming& c : coming)
        {
            uint32_t& slot = c.tile->slots[c.kind][c.clump];
            if (slot == kGrassNoSlot)
            {
                slot = Take(c.kind);
                ++m_pools[c.kind].shown;
                ++m_shown;
            }
            c.tile->widened[c.kind][c.clump] = c.step;
            GrassClump clump = c.tile->clumps[c.kind][c.clump];
            clump.widen = WidenOf(c.step);
            changes.push_back({ c.kind, slot, true, clump });
        }
        m_lastCamera = camera;
        m_lastReach = reach;
        m_changed = false;
        return pending;
    }

    TerrainTreeEdits ApplyTreeBrush(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights,
        const TerrainTreeEdits& edits, float2 centre, float radius, TreeBrush mode, uint32_t attempts, uint64_t seed)
    {
        TerrainTreeEdits out = edits;
        if (kind.spacing <= 0.f || radius <= 0.f)
            return out;
        GrassKind standing = kind;
        standing.treeEdits = &edits;
        const float reach = radius + kind.spacing;
        auto inside = [&](float2 p) { return lengthSquared(p - centre) <= radius * radius; };

        // The placed trees in the circle go, for Erase and Restore.
        if (mode != TreeBrush::Place)
            out.placed.erase(std::remove_if(out.placed.begin(), out.placed.end(),
                [&](const TerrainTreeEdits::Placed& tree) { return inside(float2(tree.x, tree.z)); }), out.placed.end());

        const int cx0 = std::max(int(std::floor((centre.x - reach) / kind.spacing)), 0);
        const int cx1 = int(std::floor((centre.x + reach) / kind.spacing));
        const int cz0 = std::max(int(std::floor((centre.y - reach) / kind.spacing)), 0);
        const int cz1 = int(std::floor((centre.y + reach) / kind.spacing));
        if (mode == TreeBrush::Erase || mode == TreeBrush::Restore)
        {
            for (int cz = cz0; cz <= cz1; ++cz)
                for (int cx = cx0; cx <= cx1; ++cx)
                {
                    if (!inside(SquareSpot(kind, cx, cz)))
                        continue;
                    if (mode == TreeBrush::Restore)
                        out.erased.erase(TreeSquareKey(cx, cz));
                    else
                    {
                        // Only where the rules stand a tree (so the file holds only real erasures).
                        GrassKind rulesOnly = kind;
                        rulesOnly.treeEdits = nullptr;
                        GrassClump clump;
                        const float2 spot = SquareSpot(kind, cx, cz);
                        if (PlaceClump(rulesOnly, shape, heights, spot.x, spot.y, SquareKey(kind, cx, cz), 0, clump))
                            out.erased.insert(TreeSquareKey(cx, cz));
                    }
                }
            return out;
        }

        // Place: the trees standing near the brush now (rules and hand), then new ones far enough
        // from all of them.
        std::vector<float2> near;
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx)
            {
                if (edits.erased.count(TreeSquareKey(cx, cz)))
                    continue;
                GrassKind rulesOnly = kind;
                rulesOnly.treeEdits = nullptr;
                GrassClump clump;
                const float2 spot = SquareSpot(kind, cx, cz);
                if (PlaceClump(rulesOnly, shape, heights, spot.x, spot.y, SquareKey(kind, cx, cz), 0, clump))
                    near.push_back(spot);
            }
        for (const TerrainTreeEdits::Placed& tree : edits.placed)
            if (lengthSquared(float2(tree.x, tree.z) - centre) <= reach * reach)
                near.push_back(float2(tree.x, tree.z));
        const float apart = 0.7f * kind.spacing;
        for (uint32_t a = 0; a < attempts && out.placed.size() < kTerrainMaxPlacedTrees; ++a)
        {
            const uint64_t key = Mix(seed ^ (uint64_t(a + 1) * 0x9e3779b97f4a7c15ull));
            // A uniform spot in the circle.
            const float r = radius * std::sqrt(Chance(key, 0)), turn = 6.2831853f * Chance(key, 1);
            const float2 p = centre + r * float2(std::cos(turn), std::sin(turn));
            if (p.x < 0.f || p.y < 0.f || p.x >= shape.width || p.y >= shape.length)
                continue;
            bool clear = true;
            for (const float2& q : near)
                clear = clear && lengthSquared(p - q) >= apart * apart;
            if (!clear)
                continue;
            TerrainTreeEdits::Placed tree;
            tree.x = p.x;
            tree.z = p.y;
            tree.scale = kind.minScale + (kind.maxScale - kind.minScale) * Chance(key, 2);
            tree.yaw = 6.2831853f * Chance(key, 3);
            out.placed.push_back(tree);
            near.push_back(p);
        }
        return out;
    }
}
