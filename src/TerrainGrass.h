// RayEngine - a terrain's grass (terrain T7, decision 0009): where each clump grows, worked out
// from the grass types' rules in 16 m tiles around the camera, and which clumps show from where the
// camera is (thinning towards the Detail Distance). Plain data on the CPU, no GPU, so the tests
// cover it; the viewer turns what changes into its pool of grass entities.
//
// The same spot always grows the same clump: each tile tries a fixed list of spots per type, each
// spot's place, size, turn and chances from a hash of the type, its seed, the tile and the spot's
// number. A spot grows when its chance is below the rules' result there; it shows when its other
// chance is below how far into the thinning band it is. So raising the density adds clumps without
// moving the others, and a change under a brush only changes the tiles it touches.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "TerrainRules.h"

#include <donut/core/math/math.h>
#include <json/json.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    inline constexpr float kGrassTileSize = 16.f;           // metres a side
    inline constexpr float kGrassThinFrom = 0.7f;           // thinning starts at this share of the Detail Distance
    inline constexpr float kGrassMaxDensity = 100.f;        // clumps per square metre at most
    inline constexpr uint32_t kGrassNoSlot = UINT32_MAX;
    // Clumps a terrain keeps in its tiles at most (about 100 MB): past it, farther tiles aren't made
    // (Density and Detail Distance set far beyond what the GPU could draw would otherwise fill memory).
    inline constexpr size_t kGrassMaxStored = 3000000;

    // One grass type, ready to place (from a `grass` list entry).
    struct GrassKind
    {
        std::string id;
        uint32_t seed = 0;              // from its id and its Seed
        float density = 2.f;            // clumps per square metre where the rules say 1
        float minScale = 0.8f, maxScale = 1.2f;
        float followSlope = 0.5f;       // 0 upright, 1 leaning with the ground
        float spacing = 0.f;            // trees (T6b): one spot in each cell this many metres a side (0: by density)
        LayerRule rule;                 // no filters: everywhere (coversAll)
        // T7b: its painting (-1 to 1 added to the rules' result), at the resolution it was painted;
        // null: none. Kept by the terrain's edits (GrassField::SetPaint follows it).
        const TerrainLayerPaint* paint = nullptr;
        // T6c (trees): its hand edits, placed trees and erased squares; null: none.
        const TerrainTreeEdits* treeEdits = nullptr;
    };
    // A painting at (u, v), 0 to 1 across the terrain (v = 0 along its -Z edge), read between texels.
    float SamplePaint(const TerrainLayerPaint& paint, float u, float v);

    // A grass entry as the component holds it. `image(guid)`: a Map filter's image; `layer(id)`: how
    // much of that layer shows (null: gone). `unknown` collects inputs this engine doesn't know.
    GrassKind ReadGrassKind(const Json::Value& entry,
        const std::function<const HeightImage*(const std::string& guid)>& image,
        const std::function<const HeightImage*(const std::string& layerId)>& layer, std::vector<std::string>* unknown = nullptr);

    // One clump, in metres from the Terrain's corner (y: height above its position).
    struct GrassClump
    {
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::quat rotation = donut::math::quat::identity();
        float scale = 1.f;
        float showChance = 0.f;         // 0 to 1: shows while below the thinning there
        uint32_t spot = 0;              // its number in its tile (for tests and keys)
        float widen = 1.f;              // as shown: how much wider than its scale (far grass, GrassReach)
    };

    // The clumps of `kind` in tile (tx, tz) (tiles from the Terrain's corner, kGrassTileSize a side).
    void MakeGrassClumps(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights,
        int tx, int tz, std::vector<GrassClump>& out);

    // ---- T6c: the tree brushes -----------------------------------------------------------------
    // Place: adds up to `attempts` trees at random spots in the circle, each at least 0.7 Spacing
    // from every tree there (by the rules or by hand), whatever the rules say. Erase: the trees in
    // the circle go (the rules' spots erased, placed ones removed). Restore: back to the rules alone
    // in the circle (erased spots return, placed trees there go). `kind` is the tree type as it
    // stands (its rules; its treeEdits are ignored: `edits` is what it has now).
    enum class TreeBrush { Place, Erase, Restore };
    TerrainTreeEdits ApplyTreeBrush(const GrassKind& kind, const TerrainShape& shape, const std::vector<float>& heights,
        const TerrainTreeEdits& edits, donut::math::float2 centre, float radius, TreeBrush mode, uint32_t attempts, uint64_t seed);

    // How much grass shows at `distance` metres from the camera, 0 to 1: all of it to
    // kGrassThinFrom of the Detail Distance, then thinning to none at it.
    float GrassThinning(float distance, float detailDistance);

    // How far grass grows and how it thins (a Terrain's Detail Distance, Thin From, Widen Up To).
    // Past `thinFrom`, fewer clumps show, as the square of the distance (about as many to a patch of
    // screen as at `thinFrom`), each wider by as much (the ground stays covered), until they are
    // `maxWiden` times as wide; then the same share to the Detail Distance's edge, where they fade.
    struct GrassReach
    {
        float distance = 80.f;
        float thinFrom = 0.f;           // metres; 0: no thinning but the edge's
        float maxWiden = 1.f;           // 1: no thinning but the edge's
    };
    // The share of clumps showing at `distance`, 0 to 1, and how much wider they are.
    float GrassKeep(float distance, const GrassReach& reach, float* widen = nullptr);

    // Whether a terrain's grass and trees update this frame (2026-11-19). By default every frame
    // (`everyFrame`): smooth. Each clump that comes or goes as the camera travels is a jump, and any
    // jump builds the TLAS again (about 1.5 ms while flying in the author's grass field), so with View >
    // Debug > Measurements > Stream Grass in Steps they update only every kGrassStreamEvery seconds
    // while the camera travels: most of that build saved, but the far edge visibly steps (the author:
    // every frame, "smooth as butter", wins "by a country mile"; the TLAS build's peak is the same).
    // A setting for weak GPUs, later (docs/plans/performance.md, "Scaling down"). In steps it's still
    // every frame when the camera hasn't moved since the last update (painting, sculpting: at once),
    // something else changed there (`touched`), it's still being placed (`making`), or the camera
    // jumped (kGrassStreamJump metres).
    constexpr double kGrassStreamEvery = 0.25;
    constexpr float kGrassStreamJump = 50.f;
    inline bool GrassStreamsNow(float movedSinceLast, double secondsSinceLast, bool touched, bool making, bool everyFrame)
    {
        return everyFrame || touched || making || movedSinceLast <= 0.f || movedSinceLast >= kGrassStreamJump ||
            secondsSinceLast >= kGrassStreamEvery;
    }

    // How many clumps a type's pool holds, per part (2026-11-19). Each time it grows or shrinks, new
    // or removed entities rebuild the GPU scene's whole list (18 ms on main, more on the branch, in
    // the author's grass field), so while the camera travels it should do neither. It grew to exactly
    // what the field used when that was past a quarter more, so flying into denser grass grew it
    // again the next update: now it grows to half again what's used, and shrinks only past twice
    // what shows (for two seconds), back to half again what's used.
    // Every growth or shrink rebuilds the GPU scene's whole instance list (about 25 ms in a big scene: the
    // hitch flying fast over grass, 2026-11-22), so the pool doubles rather than growing by half (a
    // few growths, then none), and shrinks only well past what shows, once the camera has stood still a while
    // (GrassPoolMayShrink: never in the middle of a flight, where the next tile might want it back).
    inline size_t GrassPoolGrowTo(size_t slots, size_t pool) { return std::max(slots, pool) * 2 + 512; }
    inline bool GrassPoolTooBig(size_t pool, size_t shown) { return pool > shown * 3 + 2048; }
    inline size_t GrassPoolKeep(size_t slots) { return slots * 2 + 512; }
    // Whether an oversized pool may shrink now: too big for `secondsTooBig` and the camera still for
    // `secondsStill`, both at least `settle`; a type switched off (`off`) gives its pool up at once.
    inline bool GrassPoolMayShrink(bool off, double secondsTooBig, double secondsStill, double settle = 2.0)
    {
        return off || (secondsTooBig >= settle && secondsStill >= settle);
    }

    // A clump to show in (or take out of) a slot of its type's pool.
    struct GrassChange
    {
        uint32_t kind = 0;
        uint32_t slot = 0;
        bool show = false;              // false: hide the slot (it's free again)
        GrassClump clump;
    };

    // A terrain's grass around the camera: its tiles, which clumps show, and the pool slots they
    // show in (per type; a slot is reused once its clump is gone, so the pool only grows to the
    // most shown at once).
    class GrassField
    {
    public:
        // New types or rules, or new heights (the vector is kept by pointer: it must outlive the
        // field or the next Set). Every tile is made again on the next Update; with as many types on
        // a terrain of the same size, what shows stays until then (a drag on a rule doesn't blink),
        // else it's hidden at once (into `changes`).
        void Set(std::vector<GrassKind> kinds, const TerrainShape& shape, const std::vector<float>* heights, std::vector<GrassChange>& changes);
        // Other heights of the same shape (a sculpted terrain given its own data, new height steps):
        // every tile made again, what shows staying until then.
        void SetHeights(const std::vector<float>* heights);
        // A type's painting (T7b), where the terrain's edits keep it now (null: none). Only the tiles
        // where it changes are made again (Invalidate); this just points at it.
        void SetPaint(uint32_t kind, const TerrainLayerPaint* paint)
        {
            if (kind < m_kinds.size())
                m_kinds[kind].paint = paint;
        }
        void SetTreeEdits(uint32_t kind, const TerrainTreeEdits* edits)
        {
            if (kind < m_kinds.size())
                m_kinds[kind].treeEdits = edits;
        }
        [[nodiscard]] const GrassKind* Kind(uint32_t kind) const { return kind < m_kinds.size() ? &m_kinds[kind] : nullptr; }
        [[nodiscard]] const std::vector<float>* Heights() const { return m_heights; }
        // The heights or layers changed within [x0, x1) x [z0, z1) metres: those tiles are made again
        // on the next Update (their old clumps show until then).
        void Invalidate(float x0, float z0, float x1, float z1);
        void InvalidateAll();

        // Brings the tiles near `camera` (metres from the Terrain's corner) up to date, making at most
        // `budgetMs` of new ones (nearest first), and appends what changed to `changes`. True when
        // tiles are still to be made (call again next frame).
        bool Update(const donut::math::float3& camera, const GrassReach& reach, double budgetMs, std::vector<GrassChange>& changes);
        // Packs type `kind`'s shown clumps into its lowest slots (moving the ones above, into
        // `changes`), so the pool can shrink to SlotCount(kind) (after a walk back from far grass).
        void Shrink(uint32_t kind, std::vector<GrassChange>& changes);
        // Hides everything (the slots stay, free).
        void Clear(std::vector<GrassChange>& changes);

        // Every clump of type `kind` on the whole terrain, wherever the camera is (physics PH3b: each
        // tree's collider), appended to `out`, in metres from the Terrain's corner. As many as grow
        // there by its rules and edits, thinning ignored.
        void AllClumps(uint32_t kind, std::vector<GrassClump>& out) const;

        [[nodiscard]] size_t KindCount() const { return m_kinds.size(); }
        // Slots type `kind` has used at most (the pool to have).
        [[nodiscard]] uint32_t SlotCount(uint32_t kind) const { return kind < m_pools.size() ? m_pools[kind].count : 0; }
        // Clumps shown now, over all types, and of one type.
        [[nodiscard]] size_t ShownCount() const { return m_shown; }
        [[nodiscard]] size_t ShownCount(uint32_t kind) const { return kind < m_pools.size() ? m_pools[kind].shown : 0; }
        [[nodiscard]] size_t TileCount() const { return m_tiles.size(); }
        // Whether tiles in range were left unmade for kGrassMaxStored (the grass ends short of the
        // Detail Distance).
        [[nodiscard]] bool Full() const { return m_full; }

    private:
        struct Tile
        {
            int tx = 0, tz = 0;
            std::vector<std::vector<GrassClump>> clumps;    // per type
            std::vector<std::vector<uint32_t>> slots;       // per type, per clump: its slot or kGrassNoSlot
            std::vector<std::vector<uint8_t>> widened;      // per type, per clump: its widening step as shown
            std::vector<uint32_t> shownEnd;                 // per type: no clump at or past this one shows
            // (Clumps are kept in order of their show chance, so a far tile looks only at the few that
            // could show there.)
            float minY = 0.f, maxY = 0.f;
            bool stale = false;                             // made again on the next Update
            bool allShown = false;                          // every clump shows (wholly inside the full band)
        };
        struct Pool
        {
            uint32_t count = 0;
            size_t shown = 0;
            std::vector<uint32_t> free;
        };
        uint32_t Take(uint32_t kind);
        void HideTile(Tile& tile, std::vector<GrassChange>& changes);
        void MakeTile(Tile& tile);
        [[nodiscard]] int TilesX() const;
        [[nodiscard]] int TilesZ() const;

        std::vector<GrassKind> m_kinds;
        TerrainShape m_shape;
        const std::vector<float>* m_heights = nullptr;
        std::unordered_map<uint64_t, Tile> m_tiles;         // by tz * TilesX + tx
        std::vector<Pool> m_pools;
        size_t m_shown = 0;
        size_t m_stored = 0;                                // clumps in all tiles
        bool m_full = false;
        donut::math::float3 m_lastCamera = { 1e30f, 1e30f, 1e30f };
        GrassReach m_lastReach = { -1.f, -1.f, -1.f };
        bool m_changed = true;                              // tiles changed since the last full pass
    };
}
