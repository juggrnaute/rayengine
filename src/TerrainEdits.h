// RayEngine - a terrain's hand edits (terrain T2, decision 0007): what sculpting changed, in
// memory and in the terrain's data file beside the scene, and the brushes that change it. Plain
// data, no GPU, so the tests cover it.
//
// A terrain's height is its height steps (worked out from its settings, never saved) plus its
// sculpting, a change in metres at every height sample. The sculpting lives in a data file named by
// the Terrain's `data` field, kept beside the scene: `Scenes/<scene>.scene.terrain/<data>.bin`.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ray
{
    // ---- The data file (decision 0007) ----------------------------------------------------------
    // A header (the magic word "RTER", a version, the height resolution it was written at, the
    // chunk size), then chunks, each one kind of edit for one square of 64 by 64 height samples:
    // untouched squares take no space. Chunk kinds this version doesn't know are kept as they are
    // when the file is written again. Little-endian throughout.
    inline constexpr uint32_t kTerrainDataVersion = 1;
    inline constexpr int kTerrainChunkSamples = 64;
    inline constexpr size_t kTerrainMaxLayerId = 256;         // bytes in a painted layer's id
    inline constexpr size_t kTerrainMaxPaintedLayers = 32;    // layers painted in one file (deleted ones' kept too)
    inline constexpr size_t kTerrainMaxPaintTexels = size_t(16) * 4096 * 4096;   // all of them together (1 GB in memory)
    enum class TerrainChunkKind : uint32_t
    {
        Sculpt = 1,     // float32 metres per sample, the square's samples row by row (fewer at the far edges)
        // T4b: a layer's painting, a change from -1 to 1 added to its rules' weight (decision 0008),
        // for one square of 64 by 64 weight texels. Payload: the texels a side it was painted at
        // (uint32, the Splat Resolution then), the layer's id (uint32 length, then its bytes), then
        // one int8 per texel row by row (-127 to 127 for -1 to 1; fewer at the far edges).
        LayerPaint = 2,
        // T6c: a tree type's hand edits (decision 0010): the trees placed by hand and the rules'
        // spots erased. One chunk per tree type (square 0, 0). Payload: the type's id (uint32
        // length, then its bytes), the placed count (uint32) then each (float32 x, z metres from the
        // terrain's corner, scale, turn in radians), the erased count (uint32) then each (uint32
        // square column, row: the type's Spacing squares).
        TreeEdits = 3,
    };
    inline constexpr size_t kTerrainMaxPlacedTrees = 1000000;    // per type
    inline constexpr size_t kTerrainMaxErasedTrees = 4000000;    // per type

    // A chunk this version doesn't read, kept whole.
    struct TerrainRawChunk
    {
        uint32_t kind = 0;
        uint32_t flags = 0;
        uint32_t chunkX = 0, chunkZ = 0;
        std::vector<uint8_t> payload;
    };

    // One layer's painting (T4b): a change from -1 to 1 per weight texel, added to the weight its
    // rules give and kept between 0 and 1 (decision 0008). Kept in memory as floats, so slow strokes
    // build up; written to the file at 1/127 steps.
    struct TerrainLayerPaint
    {
        int resolution = 0;             // weight texels a side it was painted at (the Splat Resolution)
        std::vector<float> values;      // resolution x resolution, row 0 along the -Z edge (empty: none)

        // At another resolution (the Splat Resolution changed): read between texel centres.
        [[nodiscard]] std::vector<float> At(int otherResolution) const;
    };

    // One tree type's hand edits (T6c): trees placed by hand (where they stand, their size and
    // turn; their height follows the ground), and the rules' spots erased (by Spacing square:
    // column << 32 | row), so a rule tree erased stays gone whatever the rules do.
    struct TerrainTreeEdits
    {
        struct Placed
        {
            float x = 0.f, z = 0.f;         // metres from the terrain's corner
            float scale = 1.f;
            float yaw = 0.f;                // radians
            friend bool operator==(const Placed&, const Placed&) = default;
        };
        std::vector<Placed> placed;
        std::set<uint64_t> erased;
        [[nodiscard]] bool Empty() const { return placed.empty() && erased.empty(); }
        friend bool operator==(const TerrainTreeEdits&, const TerrainTreeEdits&) = default;
    };
    inline uint64_t TreeSquareKey(int column, int row) { return (uint64_t(uint32_t(column)) << 32) | uint32_t(row); }

    // One terrain's hand edits, as the data file holds them.
    struct TerrainEdits
    {
        int resolution = 0;             // height samples along each side (0: none yet)
        std::vector<float> sculpt;      // metres added to the steps' height, resolution x resolution (empty: none)
        // Painting by layer id (the layer list entry's `id`: reordering layers keeps it on the
        // right one; a deleted layer's is kept, so undoing the delete brings it back).
        std::map<std::string, TerrainLayerPaint> paint;
        // T6c: each tree type's hand edits, by its `id`.
        std::map<std::string, TerrainTreeEdits> trees;
        std::vector<TerrainRawChunk> unknown;

        // The sculpting at another resolution (the terrain's Heightmap Resolution changed): read
        // between samples. Empty stays empty.
        [[nodiscard]] std::vector<float> SculptAt(int otherResolution) const;
        [[nodiscard]] bool Empty() const { return sculpt.empty() && paint.empty() && trees.empty() && unknown.empty(); }
    };

    // The file's bytes for these edits, and back. Reading fails (with the reason) on a file that
    // isn't one, or was written by a newer version.
    std::vector<uint8_t> WriteTerrainData(const TerrainEdits& edits);
    bool ReadTerrainData(const std::vector<uint8_t>& bytes, TerrainEdits& edits, std::string& error);

    // Where a scene keeps its terrains' data files: "<scene file>.terrain", beside it.
    std::filesystem::path TerrainDataFolder(const std::filesystem::path& sceneFile);
    // A new data file name (12 hex digits, as list entries' IDs).
    std::string NewTerrainDataId();

    // ---- The edits in memory --------------------------------------------------------------------
    // A square of height samples (inclusive minimum, exclusive maximum).
    struct SampleRect
    {
        int x0 = 0, z0 = 0, x1 = 0, z1 = 0;
        [[nodiscard]] bool Empty() const { return x1 <= x0 || z1 <= z0; }
        [[nodiscard]] SampleRect Union(const SampleRect& other) const;
    };

    // Every terrain's edits the editor holds, by data name: read from their files when first
    // needed, changed by sculpting, written when the scene is saved. Changes are counted
    // (Revision) and the changed samples gathered until taken (TakeChanges), so the viewer can
    // update just the tiles they touch. One for the editor (Terrains()); tests make their own.
    class TerrainEditStore
    {
    public:
        // A terrain's edits: loaded from `folder` (its data file) the first time, empty if there is
        // none. Null for an empty name. A file that can't be read is reported once in `warning`.
        TerrainEdits* Get(const std::string& data, const std::filesystem::path& folder, std::string* warning = nullptr);
        [[nodiscard]] const TerrainEdits* Find(const std::string& data) const;
        // A copy of another terrain's edits under a new name (copy on write: decision 0007).
        TerrainEdits& Clone(const std::string& from, const std::string& to);
        // Replaces the sculpting in `rect` (resolution x resolution layout, sized to it if empty)
        // with `values` (rect-sized, row by row), and notes the change.
        void SetSculpt(const std::string& data, int resolution, const SampleRect& rect, const std::vector<float>& values);
        // The sculpting in `rect` (zeros where there is none).
        [[nodiscard]] std::vector<float> Sculpt(const std::string& data, int resolution, const SampleRect& rect) const;
        // T4b: replaces a layer's painting in `texels` (resolution x resolution weight texels; an
        // earlier resolution's painting is resampled to it first) with `values` (rect-sized, row by
        // row, -1 to 1), and notes the change.
        void SetPaint(const std::string& data, const std::string& layer, int resolution, const SampleRect& texels,
            const std::vector<float>& values);
        // A layer's painting in `texels` at `resolution` (zeros where there is none).
        [[nodiscard]] std::vector<float> Paint(const std::string& data, const std::string& layer, int resolution,
            const SampleRect& texels) const;

        // Changes since the last call: each data name with the samples changed.
        std::map<std::string, SampleRect> TakeChanges();
        // Painting changed since the last call: each data name with the layers painted (every layer
        // when `all`: the data was cloned, or its unsaved edits dropped).
        struct PaintChange
        {
            std::set<std::string> layers;
            SampleRect texels;          // the texels painted, at `resolution`
            int resolution = 0;
            bool all = false;
        };
        std::map<std::string, PaintChange> TakePaintChanges();
        // T6c: replaces a tree type's hand edits (empty ones are dropped), noting the change in
        // [x0, x1) x [z0, z1) metres (the brush's square).
        void SetTrees(const std::string& data, const std::string& type, const TerrainTreeEdits& edits,
            float x0, float z0, float x1, float z1);
        // A tree type's hand edits (none: empty).
        [[nodiscard]] TerrainTreeEdits Trees(const std::string& data, const std::string& type) const;
        // Trees changed since the last call: each data name with the square changed (`all`: the data
        // was cloned, or its unsaved edits dropped).
        struct TreeChange
        {
            float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
            bool all = false;
        };
        std::map<std::string, TreeChange> TakeTreeChanges();
        [[nodiscard]] uint64_t Revision(const std::string& data) const;
        // Its file exists but couldn't be read (a newer engine's, or damaged): it is never written
        // over, so sculpting such a terrain gives it new data instead (copy on write).
        [[nodiscard]] bool Unreadable(const std::string& data) const;

        // Writes every changed terrain whose name is in `names` into `folder` (as files
        // "<name>.bin", each written to a temporary file then renamed over the old one), and
        // removes the folder's data files no name in `names` refers to (a deleted or duplicated-
        // then-undone terrain's). An empty folder is removed. False with the reason on failure.
        bool Save(const std::filesystem::path& folder, const std::vector<std::string>& names, std::string& error);
        // Forgets changes never saved: the next Get reads the file again.
        void DiscardUnsaved();
        // Forgets everything (another scene opened, or the scene reloaded without keeping its
        // edits): data names are only unique within one scene's folder (a duplicated scene's
        // folder has the same names), and files may have changed on disk (a git pull).
        void Clear();

    private:
        struct Entry
        {
            TerrainEdits edits;
            uint64_t revision = 1;
            bool dirty = false;
            bool loaded = false;
            bool unreadable = false;    // its file couldn't be read: never written over (Save skips it)
        };
        std::map<std::string, Entry> m_entries;
        std::map<std::string, SampleRect> m_changes;
        std::map<std::string, PaintChange> m_paintChanges;
        std::map<std::string, TreeChange> m_treeChanges;
    };
    TerrainEditStore& Terrains();

    // ---- Brushes ---------------------------------------------------------------------------------
    enum class SculptTool
    {
        Raise,      // up (Shift: down), most in the middle
        Smooth,     // towards the average of the neighbours
        Flatten,    // towards the height under the brush where the stroke began
        SetHeight,  // towards a chosen height
        Paint,      // T4b: a layer's painting, not the height (ApplyPaint; ApplyBrush leaves the height)
        PaintGrass, // T7b: a grass type's density painting (as Paint, under GrassPaintKey)
        Trees,      // T6c: a tree type's trees placed, erased or restored (ApplyTreeBrush)
    };
    // T7b (decision 0009): a grass type's painting is kept with the layers', by this name ("grass:"
    // and the type's id), so neither can take the other's.
    inline std::string GrassPaintKey(const std::string& grassId) { return "grass:" + grassId; }
    struct SculptBrush
    {
        SculptTool tool = SculptTool::Raise;
        float radius = 25.f;            // metres
        float strength = 0.5f;          // 0 to 1
        float falloff = 0.5f;           // how much of the radius softens towards the edge (0 hard, 1 all of it)
        float height = 100.f;           // Set Height: metres above the terrain's entity
        bool invert = false;            // Raise: lower instead (Shift)
    };
    // How much of the brush reaches a point `distance` metres from its centre (1 in the middle, 0 at
    // and beyond the radius).
    float BrushWeight(const SculptBrush& brush, float distance);

    // A terrain's layout for the brushes: its size and resolution.
    struct TerrainGrid
    {
        float width = 1000.f, length = 1000.f, height = 600.f;
        int resolution = 513;
        [[nodiscard]] float StepX() const { return width / float(resolution - 1); }
        [[nodiscard]] float StepZ() const { return length / float(resolution - 1); }
        // The samples a circle of `radius` metres at `centre` (terrain metres, x and z) covers, one
        // more around (normals there change too), kept inside the terrain.
        [[nodiscard]] SampleRect Around(donut::math::float2 centre, float radius) const;
    };

    // One dab of a brush at `centre` (terrain metres) lasting `seconds`: the new sculpting in `rect`
    // (rect-sized), from the terrain's heights without sculpting (`base`) and with it (`sculpt`), both
    // resolution x resolution. `target`: Flatten's height (the height under the stroke's start).
    std::vector<float> ApplyBrush(const SculptBrush& brush, const TerrainGrid& grid, const std::vector<float>& base,
        const std::vector<float>& sculpt, donut::math::float2 centre, float seconds, float target, const SampleRect& rect);

    // ---- The paint brush (T4b) -----------------------------------------------------------------------
    // What a dab does to one layer's painting: more of the layer, less of it, or back towards none
    // (the rules alone).
    enum class PaintDirection { More, Less, Clear };
    // The weight texels (resolution x resolution over width x length metres; texel centres) a
    // circle of `radius` metres at `centre` (terrain metres) reaches, one more around.
    SampleRect PaintTexels(float width, float length, int resolution, donut::math::float2 centre, float radius);
    // One dab of the paint brush at `centre` lasting `seconds`: a layer's new painting in `texels`
    // (rect-sized), from what it is there now (`current`, rect-sized). Full strength paints a layer
    // fully in about half a second; kept between -1 and 1.
    std::vector<float> ApplyPaint(const SculptBrush& brush, float width, float length, int resolution,
        const std::vector<float>& current, donut::math::float2 centre, float seconds, const SampleRect& texels, PaintDirection direction);
    // The layers a paint dab changes and how, for painting layer `painted` of `count` (stacked:
    // each covers the ones before it). More of it: it goes up and every layer above it down, so it
    // shows even where a layer above would cover it (the first layer, under all, only by the others
    // going down). `less` (Shift): it alone goes down. `clear`: every layer back towards its rules.
    // (The first layer has no weight of its own, so it is never in the list.)
    std::vector<std::pair<int, PaintDirection>> PaintPlan(int painted, int count, bool less, bool clear);

    // The weight a layer shows: its rules' (0 to 255) with its painting (-1 to 1) added, kept within 0 to 255.
    inline uint8_t PaintedWeight(uint8_t rules, float paint)
    {
        const float w = float(rules) + paint * 255.f;
        return uint8_t(w <= 0.f ? 0 : w >= 255.f ? 255 : int(w + 0.5f));
    }

    // Where a ray first meets a heightfield (heights resolution x resolution, terrain metres from its
    // corner at `origin`), if it does within `maxDistance`.
    std::optional<donut::math::float3> RayHitTerrain(const TerrainGrid& grid, const std::vector<float>& heights,
        const donut::math::float3& origin, const donut::math::float3& rayOrigin, const donut::math::float3& direction,
        float maxDistance = 1.0e5f);
    // The height at terrain metres (x, z), read between samples (0 outside).
    float HeightAt(const TerrainGrid& grid, const std::vector<float>& heights, donut::math::float2 at);
}
