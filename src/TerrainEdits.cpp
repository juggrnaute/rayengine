// RayEngine - a terrain's hand edits.
// Copyright (c) 2026 RayEngine contributors.

#include "TerrainEdits.h"
#include "project/ContentFiles.h"

#include "project/Guid.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>
#include <set>
#include <utility>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr char kMagic[4] = { 'R', 'T', 'E', 'R' };

        void PutU32(std::vector<uint8_t>& out, uint32_t v)
        {
            for (int i = 0; i < 4; ++i)
                out.push_back(uint8_t(v >> (8 * i)));
        }
        bool GetU32(const std::vector<uint8_t>& in, size_t& at, uint32_t& v)
        {
            if (at + 4 > in.size())
                return false;
            v = uint32_t(in[at]) | uint32_t(in[at + 1]) << 8 | uint32_t(in[at + 2]) << 16 | uint32_t(in[at + 3]) << 24;
            at += 4;
            return true;
        }
        void PutF32(std::vector<uint8_t>& out, float f)
        {
            uint32_t v;
            std::memcpy(&v, &f, 4);
            PutU32(out, v);
        }

        // A chunk's samples: chunk (cx, cz) covers samples cx*64 .. cx*64+63, fewer at the far edges.
        void ChunkSpan(int resolution, int chunk, int& first, int& count)
        {
            first = chunk * kTerrainChunkSamples;
            count = std::max(0, std::min(kTerrainChunkSamples, resolution - first));
        }

        float Sample(const std::vector<float>& grid, int n, float x, float z)
        {
            x = std::clamp(x, 0.f, float(n - 1));
            z = std::clamp(z, 0.f, float(n - 1));
            const int x0 = std::min(int(x), n - 1), z0 = std::min(int(z), n - 1);
            const int x1 = std::min(x0 + 1, n - 1), z1 = std::min(z0 + 1, n - 1);
            const float fx = x - float(x0), fz = z - float(z0);
            auto at = [&](int px, int pz) { return grid[size_t(pz) * size_t(n) + size_t(px)]; };
            const float a = at(x0, z0) + (at(x1, z0) - at(x0, z0)) * fx;
            const float b = at(x0, z1) + (at(x1, z1) - at(x0, z1)) * fx;
            return a + (b - a) * fz;
        }
    }

    std::vector<float> TerrainEdits::SculptAt(int otherResolution) const
    {
        if (resolution < 2 || otherResolution < 2 || sculpt.size() != size_t(resolution) * size_t(resolution))
            return {};   // (none, or not the size it says: nothing rather than a read past its end)
        if (otherResolution == resolution)
            return sculpt;
        std::vector<float> out(size_t(otherResolution) * size_t(otherResolution));
        const float scale = float(resolution - 1) / float(otherResolution - 1);
        for (int z = 0; z < otherResolution; ++z)
            for (int x = 0; x < otherResolution; ++x)
                out[size_t(z) * size_t(otherResolution) + size_t(x)] = Sample(sculpt, resolution, float(x) * scale, float(z) * scale);
        return out;
    }

    std::vector<float> TerrainLayerPaint::At(int otherResolution) const
    {
        if (resolution < 1 || otherResolution < 1 || values.size() != size_t(resolution) * size_t(resolution))
            return {};
        if (otherResolution == resolution)
            return values;
        // Texel centres line up across sizes (a texel of 512 is two of 1024), not corners as height samples do.
        std::vector<float> out(size_t(otherResolution) * size_t(otherResolution));
        const float scale = float(resolution) / float(otherResolution);
        for (int z = 0; z < otherResolution; ++z)
            for (int x = 0; x < otherResolution; ++x)
                out[size_t(z) * size_t(otherResolution) + size_t(x)] =
                    Sample(values, resolution, (float(x) + 0.5f) * scale - 0.5f, (float(z) + 0.5f) * scale - 0.5f);
        return out;
    }

    namespace
    {
        int8_t QuantizePaint(float v)
        {
            return int8_t(std::lround(std::clamp(std::isfinite(v) ? v : 0.f, -1.f, 1.f) * 127.f));
        }
    }

    std::vector<uint8_t> WriteTerrainData(const TerrainEdits& edits)
    {
        std::vector<uint8_t> out(std::begin(kMagic), std::end(kMagic));
        PutU32(out, kTerrainDataVersion);
        PutU32(out, uint32_t(std::max(edits.resolution, 0)));
        PutU32(out, uint32_t(kTerrainChunkSamples));
        // The sculpting: only squares with any change in them.
        struct Chunk { int cx, cz; };
        std::vector<Chunk> chunks;
        const int n = edits.resolution;
        const int perSide = n > 0 ? (n + kTerrainChunkSamples - 1) / kTerrainChunkSamples : 0;
        if (!edits.sculpt.empty() && edits.sculpt.size() == size_t(n) * size_t(n))
            for (int cz = 0; cz < perSide; ++cz)
                for (int cx = 0; cx < perSide; ++cx)
                {
                    int x0, w, z0, h;
                    ChunkSpan(n, cx, x0, w);
                    ChunkSpan(n, cz, z0, h);
                    bool any = false;
                    for (int z = z0; z < z0 + h && !any; ++z)
                        for (int x = x0; x < x0 + w && !any; ++x)
                            any = edits.sculpt[size_t(z) * size_t(n) + size_t(x)] != 0.f;
                    if (any)
                        chunks.push_back({ cx, cz });
                }
        // The painting: each layer's squares with any change left after rounding to the file's steps.
        struct PaintChunk { const std::string* layer; const TerrainLayerPaint* paint; int cx, cz; };
        std::vector<PaintChunk> paintChunks;
        for (const auto& [layer, paint] : edits.paint)
        {
            const int r = paint.resolution;
            if (layer.empty() || layer.size() > kTerrainMaxLayerId || r < 1 || r > 8192 || paint.values.size() != size_t(r) * size_t(r))
                continue;   // (one the reader would refuse: left out rather than making the whole file unreadable)
            const int side = (r + kTerrainChunkSamples - 1) / kTerrainChunkSamples;
            for (int cz = 0; cz < side; ++cz)
                for (int cx = 0; cx < side; ++cx)
                {
                    int x0, w, z0, h;
                    ChunkSpan(r, cx, x0, w);
                    ChunkSpan(r, cz, z0, h);
                    bool any = false;
                    for (int z = z0; z < z0 + h && !any; ++z)
                        for (int x = x0; x < x0 + w && !any; ++x)
                            any = QuantizePaint(paint.values[size_t(z) * size_t(r) + size_t(x)]) != 0;
                    if (any)
                        paintChunks.push_back({ &layer, &paint, cx, cz });
                }
        }
        // The trees' hand edits: one chunk per type with any.
        std::vector<std::pair<const std::string*, const TerrainTreeEdits*>> treeChunks;
        for (const auto& [type, trees] : edits.trees)
            if (!type.empty() && type.size() <= kTerrainMaxLayerId && !trees.Empty() && trees.placed.size() <= kTerrainMaxPlacedTrees
                && trees.erased.size() <= kTerrainMaxErasedTrees)
                treeChunks.push_back({ &type, &trees });
        PutU32(out, uint32_t(chunks.size() + paintChunks.size() + treeChunks.size() + edits.unknown.size()));
        for (const Chunk& c : chunks)
        {
            int x0, w, z0, h;
            ChunkSpan(n, c.cx, x0, w);
            ChunkSpan(n, c.cz, z0, h);
            PutU32(out, uint32_t(TerrainChunkKind::Sculpt));
            PutU32(out, 0);   // flags (bit 0: compressed, later)
            PutU32(out, uint32_t(c.cx));
            PutU32(out, uint32_t(c.cz));
            PutU32(out, uint32_t(w * h * 4));
            for (int z = z0; z < z0 + h; ++z)
                for (int x = x0; x < x0 + w; ++x)
                    PutF32(out, edits.sculpt[size_t(z) * size_t(n) + size_t(x)]);
        }
        for (const PaintChunk& c : paintChunks)
        {
            const int r = c.paint->resolution;
            int x0, w, z0, h;
            ChunkSpan(r, c.cx, x0, w);
            ChunkSpan(r, c.cz, z0, h);
            PutU32(out, uint32_t(TerrainChunkKind::LayerPaint));
            PutU32(out, 0);
            PutU32(out, uint32_t(c.cx));
            PutU32(out, uint32_t(c.cz));
            PutU32(out, uint32_t(8 + c.layer->size() + size_t(w) * size_t(h)));
            PutU32(out, uint32_t(r));
            PutU32(out, uint32_t(c.layer->size()));
            out.insert(out.end(), c.layer->begin(), c.layer->end());
            for (int z = z0; z < z0 + h; ++z)
                for (int x = x0; x < x0 + w; ++x)
                    out.push_back(uint8_t(QuantizePaint(c.paint->values[size_t(z) * size_t(r) + size_t(x)])));
        }
        for (const auto& [type, trees] : treeChunks)
        {
            PutU32(out, uint32_t(TerrainChunkKind::TreeEdits));
            PutU32(out, 0);
            PutU32(out, 0);
            PutU32(out, 0);
            PutU32(out, uint32_t(4 + type->size() + 4 + trees->placed.size() * 16 + 4 + trees->erased.size() * 8));
            PutU32(out, uint32_t(type->size()));
            out.insert(out.end(), type->begin(), type->end());
            PutU32(out, uint32_t(trees->placed.size()));
            for (const TerrainTreeEdits::Placed& tree : trees->placed)
            {
                PutF32(out, tree.x);
                PutF32(out, tree.z);
                PutF32(out, tree.scale);
                PutF32(out, tree.yaw);
            }
            PutU32(out, uint32_t(trees->erased.size()));
            for (uint64_t key : trees->erased)
            {
                PutU32(out, uint32_t(key >> 32));
                PutU32(out, uint32_t(key & 0xffffffffu));
            }
        }
        for (const TerrainRawChunk& raw : edits.unknown)
        {
            PutU32(out, raw.kind);
            PutU32(out, raw.flags);
            PutU32(out, raw.chunkX);
            PutU32(out, raw.chunkZ);
            PutU32(out, uint32_t(raw.payload.size()));
            out.insert(out.end(), raw.payload.begin(), raw.payload.end());
        }
        return out;
    }

    bool ReadTerrainData(const std::vector<uint8_t>& bytes, TerrainEdits& edits, std::string& error)
    {
        edits = TerrainEdits();
        if (bytes.size() < 20 || std::memcmp(bytes.data(), kMagic, 4) != 0)
        {
            error = "not a terrain data file";
            return false;
        }
        size_t at = 4;
        uint32_t version = 0, resolution = 0, chunkSamples = 0, count = 0;
        GetU32(bytes, at, version);
        GetU32(bytes, at, resolution);
        GetU32(bytes, at, chunkSamples);
        GetU32(bytes, at, count);
        if (version > kTerrainDataVersion)
        {
            error = "written by a newer engine (version " + std::to_string(version) + ")";
            return false;
        }
        if (chunkSamples != uint32_t(kTerrainChunkSamples) || resolution > 8193 || resolution == 1)
        {
            error = "an unexpected layout";
            return false;
        }
        edits.resolution = int(resolution);
        const int n = int(resolution);
        size_t paintTexels = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            TerrainRawChunk chunk;
            uint32_t size = 0;
            if (!GetU32(bytes, at, chunk.kind) || !GetU32(bytes, at, chunk.flags) || !GetU32(bytes, at, chunk.chunkX)
                || !GetU32(bytes, at, chunk.chunkZ) || !GetU32(bytes, at, size) || at + size > bytes.size())
            {
                error = "cut short (chunk " + std::to_string(i + 1) + " of " + std::to_string(count) + ")";
                return false;
            }
            // A square past the far edge is a damaged file (never read as one before the start).
            auto squareInside = [](const TerrainRawChunk& c, uint32_t side) {
                const uint32_t squares = (side + uint32_t(kTerrainChunkSamples) - 1) / uint32_t(kTerrainChunkSamples);
                return c.chunkX < squares && c.chunkZ < squares;
            };
            if (chunk.kind == uint32_t(TerrainChunkKind::Sculpt) && chunk.flags == 0)
            {
                if (!squareInside(chunk, resolution))
                {
                    error = "a sculpting chunk outside the terrain";
                    return false;
                }
                int x0, w, z0, h;
                ChunkSpan(n, int(chunk.chunkX), x0, w);
                ChunkSpan(n, int(chunk.chunkZ), z0, h);
                if (w <= 0 || h <= 0 || size != uint32_t(w * h * 4))
                {
                    error = "a sculpting chunk of the wrong size";
                    return false;
                }
                if (edits.sculpt.empty())
                    edits.sculpt.assign(size_t(n) * size_t(n), 0.f);
                size_t p = at;
                for (int z = z0; z < z0 + h; ++z)
                    for (int x = x0; x < x0 + w; ++x)
                    {
                        uint32_t v = 0;
                        GetU32(bytes, p, v);
                        float f;
                        std::memcpy(&f, &v, 4);
                        edits.sculpt[size_t(z) * size_t(n) + size_t(x)] = std::isfinite(f) ? f : 0.f;
                    }
            }
            else if (chunk.kind == uint32_t(TerrainChunkKind::LayerPaint) && chunk.flags == 0)
            {
                size_t p = at;
                uint32_t r = 0, idLength = 0;
                GetU32(bytes, p, r);
                GetU32(bytes, p, idLength);
                int x0 = 0, w = 0, z0 = 0, h = 0;
                if (r >= 1 && r <= 8192 && squareInside(chunk, r))
                {
                    ChunkSpan(int(r), int(chunk.chunkX), x0, w);
                    ChunkSpan(int(r), int(chunk.chunkZ), z0, h);
                }
                if (r >= 1 && r <= 8192 && !squareInside(chunk, r))
                {
                    error = "a painting chunk outside the terrain";
                    return false;
                }
                if (size < 8 || idLength == 0 || idLength > kTerrainMaxLayerId || w <= 0 || h <= 0
                    || size_t(size) != 8 + size_t(idLength) + size_t(w) * size_t(h))
                {
                    error = "a painting chunk of the wrong size";
                    return false;
                }
                const std::string layer(bytes.begin() + std::ptrdiff_t(p), bytes.begin() + std::ptrdiff_t(p + idLength));
                p += idLength;
                if (!edits.paint.count(layer))
                {
                    // (A damaged file mustn't ask for gigabytes: a budget for all its layers.)
                    paintTexels += size_t(r) * size_t(r);
                    if (edits.paint.size() >= kTerrainMaxPaintedLayers || paintTexels > kTerrainMaxPaintTexels)
                    {
                        error = "more painting than a terrain can have";
                        return false;
                    }
                }
                TerrainLayerPaint& paint = edits.paint[layer];
                if (paint.resolution != int(r))
                {
                    if (paint.resolution != 0)
                    {
                        error = "a layer painted at two sizes";
                        return false;
                    }
                    paint.resolution = int(r);
                    paint.values.assign(size_t(r) * size_t(r), 0.f);
                }
                for (int z = z0; z < z0 + h; ++z)
                    for (int x = x0; x < x0 + w; ++x)
                        paint.values[size_t(z) * size_t(r) + size_t(x)] = std::max(float(int8_t(bytes[p++])) / 127.f, -1.f);
            }
            else if (chunk.kind == uint32_t(TerrainChunkKind::TreeEdits) && chunk.flags == 0)
            {
                size_t p = at;
                const size_t end = at + size;
                uint32_t idLength = 0, placed = 0, erased = 0;
                auto readFloat = [&](float& f) {
                    uint32_t v = 0;
                    GetU32(bytes, p, v);
                    std::memcpy(&f, &v, 4);
                    if (!std::isfinite(f))
                        f = 0.f;
                };
                bool ok = size >= 12 && GetU32(bytes, p, idLength) && idLength > 0 && idLength <= kTerrainMaxLayerId && p + idLength + 4 <= end;
                std::string type;
                if (ok)
                {
                    type.assign(bytes.begin() + std::ptrdiff_t(p), bytes.begin() + std::ptrdiff_t(p + idLength));
                    p += idLength;
                    GetU32(bytes, p, placed);
                    ok = placed <= kTerrainMaxPlacedTrees && p + size_t(placed) * 16 + 4 <= end;
                }
                TerrainTreeEdits trees;
                if (ok)
                {
                    trees.placed.resize(placed);
                    for (TerrainTreeEdits::Placed& tree : trees.placed)
                    {
                        readFloat(tree.x);
                        readFloat(tree.z);
                        readFloat(tree.scale);
                        readFloat(tree.yaw);
                    }
                    GetU32(bytes, p, erased);
                    ok = erased <= kTerrainMaxErasedTrees && p + size_t(erased) * 8 == end;
                }
                if (ok)
                    for (uint32_t e = 0; e < erased; ++e)
                    {
                        uint32_t column = 0, row = 0;
                        GetU32(bytes, p, column);
                        GetU32(bytes, p, row);
                        trees.erased.insert((uint64_t(column) << 32) | row);
                    }
                if (!ok || edits.trees.count(type))
                {
                    error = "a trees chunk of the wrong size";
                    return false;
                }
                edits.trees[type] = std::move(trees);
            }
            else
            {
                chunk.payload.assign(bytes.begin() + std::ptrdiff_t(at), bytes.begin() + std::ptrdiff_t(at + size));
                edits.unknown.push_back(std::move(chunk));   // (kept as it is: a newer engine's)
            }
            at += size;
        }
        return true;
    }

    std::filesystem::path TerrainDataFolder(const std::filesystem::path& sceneFile)
    {
        std::filesystem::path folder = sceneFile;
        folder += ".terrain";
        return folder;
    }

    std::string NewTerrainDataId()
    {
        return Guid::Generate().ToString().substr(0, 12);
    }

    SampleRect SampleRect::Union(const SampleRect& other) const
    {
        if (Empty())
            return other;
        if (other.Empty())
            return *this;
        return { std::min(x0, other.x0), std::min(z0, other.z0), std::max(x1, other.x1), std::max(z1, other.z1) };
    }

    // ---- The store ------------------------------------------------------------------------------

    TerrainEditStore& Terrains()
    {
        static TerrainEditStore store;
        return store;
    }

    TerrainEdits* TerrainEditStore::Get(const std::string& data, const std::filesystem::path& folder, std::string* warning)
    {
        if (data.empty())
            return nullptr;
        Entry& entry = m_entries[data];
        if (!entry.loaded)
        {
            entry.loaded = true;
            const std::filesystem::path file = folder / (data + ".bin");
            std::vector<uint8_t> bytes;
            if (ContentFiles::ReadBytes(file, bytes))   // (a built game's from its pack)
            {
                std::string error;
                bool read = false;
                try
                {
                    read = ReadTerrainData(bytes, entry.edits, error);
                }
                catch (const std::bad_alloc&)
                {
                    error = "too big to read";   // (a damaged file claiming huge painting)
                }
                if (!read)
                {
                    entry.edits = TerrainEdits();
                    entry.unreadable = true;
                    if (warning)
                        *warning = "couldn't read the terrain data " + file.filename().string() + " (" + error
                            + "); the terrain shows without its hand edits, and the file is left as it is";
                }
            }
            else if (warning && !folder.empty())
                *warning = "its data file " + data + ".bin is missing (not committed?); the terrain shows without its hand edits";
        }
        return &entry.edits;
    }

    const TerrainEdits* TerrainEditStore::Find(const std::string& data) const
    {
        const auto it = m_entries.find(data);
        return it != m_entries.end() ? &it->second.edits : nullptr;
    }

    TerrainEdits& TerrainEditStore::Clone(const std::string& from, const std::string& to)
    {
        Entry copy;
        if (const auto it = m_entries.find(from); it != m_entries.end())
            copy.edits = it->second.edits;
        copy.loaded = true;
        copy.dirty = true;
        Entry& entry = m_entries[to] = std::move(copy);
        if (entry.edits.resolution > 0)
            m_changes[to] = SampleRect{ 0, 0, entry.edits.resolution, entry.edits.resolution }.Union(m_changes[to]);
        m_paintChanges[to].all = true;
        m_treeChanges[to].all = true;
        return entry.edits;
    }

    void TerrainEditStore::SetSculpt(const std::string& data, int resolution, const SampleRect& rect, const std::vector<float>& values)
    {
        if (data.empty() || resolution < 2 || rect.Empty() || values.size() != size_t(rect.x1 - rect.x0) * size_t(rect.z1 - rect.z0))
            return;
        Entry& entry = m_entries[data];
        entry.loaded = true;
        TerrainEdits& edits = entry.edits;
        if (edits.resolution != resolution)
        {
            edits.sculpt = edits.SculptAt(resolution);
            edits.resolution = resolution;
        }
        if (edits.sculpt.empty())
            edits.sculpt.assign(size_t(resolution) * size_t(resolution), 0.f);
        const int w = rect.x1 - rect.x0;
        for (int z = rect.z0; z < rect.z1; ++z)
            std::copy_n(values.begin() + std::ptrdiff_t(size_t(z - rect.z0) * size_t(w)), w,
                edits.sculpt.begin() + std::ptrdiff_t(size_t(z) * size_t(resolution) + size_t(rect.x0)));
        ++entry.revision;
        entry.dirty = true;
        m_changes[data] = m_changes[data].Union(rect);
    }

    std::vector<float> TerrainEditStore::Sculpt(const std::string& data, int resolution, const SampleRect& rect) const
    {
        std::vector<float> out(size_t(std::max(rect.x1 - rect.x0, 0)) * size_t(std::max(rect.z1 - rect.z0, 0)), 0.f);
        const TerrainEdits* edits = Find(data);
        if (!edits || edits->sculpt.empty())
            return out;
        const std::vector<float> grid = edits->resolution == resolution ? std::vector<float>() : edits->SculptAt(resolution);
        const std::vector<float>& source = edits->resolution == resolution ? edits->sculpt : grid;
        if (resolution < 1 || source.size() != size_t(resolution) * size_t(resolution) || rect.x0 < 0 || rect.z0 < 0
            || rect.x1 > resolution || rect.z1 > resolution)
            return out;   // (none at this size, or a square outside it)
        const int w = rect.x1 - rect.x0;
        for (int z = rect.z0; z < rect.z1; ++z)
            for (int x = rect.x0; x < rect.x1; ++x)
                out[size_t(z - rect.z0) * size_t(w) + size_t(x - rect.x0)] = source[size_t(z) * size_t(resolution) + size_t(x)];
        return out;
    }

    void TerrainEditStore::SetPaint(const std::string& data, const std::string& layer, int resolution, const SampleRect& texels,
        const std::vector<float>& values)
    {
        if (data.empty() || layer.empty() || resolution < 1 || texels.Empty() || texels.x0 < 0 || texels.z0 < 0
            || texels.x1 > resolution || texels.z1 > resolution
            || values.size() != size_t(texels.x1 - texels.x0) * size_t(texels.z1 - texels.z0))
            return;
        Entry& entry = m_entries[data];
        entry.loaded = true;
        TerrainLayerPaint& paint = entry.edits.paint[layer];
        if (paint.resolution != resolution)
        {
            paint.values = paint.At(resolution);
            paint.resolution = resolution;
        }
        if (paint.values.empty())
            paint.values.assign(size_t(resolution) * size_t(resolution), 0.f);
        const int w = texels.x1 - texels.x0;
        for (int z = texels.z0; z < texels.z1; ++z)
            for (int x = texels.x0; x < texels.x1; ++x)
                paint.values[size_t(z) * size_t(resolution) + size_t(x)] =
                    std::clamp(values[size_t(z - texels.z0) * size_t(w) + size_t(x - texels.x0)], -1.f, 1.f);
        entry.dirty = true;   // (Revision is the heights': painting leaves the tiles alone)
        PaintChange& change = m_paintChanges[data];
        change.layers.insert(layer);
        if (change.resolution != resolution && !change.texels.Empty())
            change.all = true;   // (painted at two sizes between takes: rare, so everything)
        change.texels = change.texels.Union(texels);
        change.resolution = resolution;
    }

    std::vector<float> TerrainEditStore::Paint(const std::string& data, const std::string& layer, int resolution,
        const SampleRect& texels) const
    {
        std::vector<float> out(size_t(std::max(texels.x1 - texels.x0, 0)) * size_t(std::max(texels.z1 - texels.z0, 0)), 0.f);
        const TerrainEdits* edits = Find(data);
        if (!edits || texels.x0 < 0 || texels.z0 < 0 || texels.x1 > resolution || texels.z1 > resolution)
            return out;
        const auto it = edits->paint.find(layer);
        if (it == edits->paint.end())
            return out;
        const TerrainLayerPaint& paint = it->second;
        const int r = paint.resolution;
        if (r < 1 || paint.values.size() != size_t(r) * size_t(r))
            return out;
        // (At another resolution only the texels asked for are read between: a brush asks every frame.)
        const float scale = float(r) / float(resolution);
        const int w = texels.x1 - texels.x0;
        for (int z = texels.z0; z < texels.z1; ++z)
            for (int x = texels.x0; x < texels.x1; ++x)
                out[size_t(z - texels.z0) * size_t(w) + size_t(x - texels.x0)] = r == resolution
                    ? paint.values[size_t(z) * size_t(r) + size_t(x)]
                    : Sample(paint.values, r, (float(x) + 0.5f) * scale - 0.5f, (float(z) + 0.5f) * scale - 0.5f);
        return out;
    }

    std::map<std::string, SampleRect> TerrainEditStore::TakeChanges()
    {
        return std::exchange(m_changes, {});
    }

    std::map<std::string, TerrainEditStore::PaintChange> TerrainEditStore::TakePaintChanges()
    {
        return std::exchange(m_paintChanges, {});
    }

    void TerrainEditStore::SetTrees(const std::string& data, const std::string& type, const TerrainTreeEdits& edits,
        float x0, float z0, float x1, float z1)
    {
        if (data.empty() || type.empty())
            return;
        Entry& entry = m_entries[data];
        entry.loaded = true;
        if (edits.Empty())
            entry.edits.trees.erase(type);
        else
            entry.edits.trees[type] = edits;
        entry.dirty = true;
        ++entry.revision;
        TreeChange& change = m_treeChanges[data];
        change.x0 = std::min(change.x0, x0);
        change.z0 = std::min(change.z0, z0);
        change.x1 = std::max(change.x1, x1);
        change.z1 = std::max(change.z1, z1);
    }

    TerrainTreeEdits TerrainEditStore::Trees(const std::string& data, const std::string& type) const
    {
        const auto it = m_entries.find(data);
        if (it == m_entries.end())
            return {};
        const auto found = it->second.edits.trees.find(type);
        return found != it->second.edits.trees.end() ? found->second : TerrainTreeEdits();
    }

    std::map<std::string, TerrainEditStore::TreeChange> TerrainEditStore::TakeTreeChanges()
    {
        return std::exchange(m_treeChanges, {});
    }

    uint64_t TerrainEditStore::Revision(const std::string& data) const
    {
        const auto it = m_entries.find(data);
        return it != m_entries.end() ? it->second.revision : 0;
    }

    bool TerrainEditStore::Save(const std::filesystem::path& folder, const std::vector<std::string>& names, std::string& error)
    {
        std::error_code ec;
        const std::set<std::string> kept(names.begin(), names.end());
        for (const std::string& name : kept)
        {
            auto it = m_entries.find(name);
            if (it == m_entries.end() || it->second.unreadable)
                continue;
            const std::filesystem::path file = folder / (name + ".bin");
            // Written when changed, and when its file is gone though its edits aren't (a deleted
            // terrain's file removed by a save, then the delete undone and saved again).
            if (!it->second.dirty && (it->second.edits.Empty() || std::filesystem::exists(file, ec)))
                continue;
            std::filesystem::create_directories(folder, ec);
            std::filesystem::path temporary = file;
            temporary += ".tmp";
            const std::vector<uint8_t> bytes = WriteTerrainData(it->second.edits);
            {
                std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                if (!out)
                {
                    error = "couldn't write " + temporary.string();
                    return false;
                }
            }
            std::filesystem::rename(temporary, file, ec);
            if (ec)
            {
                error = "couldn't replace " + file.string() + " (" + ec.message() + ")";
                return false;
            }
            it->second.dirty = false;
        }
        // Data files nothing in the scene names any more.
        if (std::filesystem::is_directory(folder, ec))
        {
            std::vector<std::filesystem::path> unused;
            for (const auto& item : std::filesystem::directory_iterator(folder, ec))
                if (item.path().extension() == ".bin" && !kept.count(item.path().stem().string()))
                    unused.push_back(item.path());
            for (const std::filesystem::path& file : unused)
                std::filesystem::remove(file, ec);
            if (std::filesystem::is_empty(folder, ec))
                std::filesystem::remove(folder, ec);
        }
        return true;
    }

    bool TerrainEditStore::Unreadable(const std::string& data) const
    {
        const auto it = m_entries.find(data);
        return it != m_entries.end() && it->second.unreadable;
    }

    void TerrainEditStore::DiscardUnsaved()
    {
        for (auto it = m_entries.begin(); it != m_entries.end();)
        {
            if (it->second.dirty)
            {
                if (it->second.edits.resolution > 0)
                    m_changes[it->first] = SampleRect{ 0, 0, it->second.edits.resolution, it->second.edits.resolution };
                m_paintChanges[it->first].all = true;
                m_treeChanges[it->first].all = true;
                it = m_entries.erase(it);
            }
            else
                ++it;
        }
    }

    void TerrainEditStore::Clear()
    {
        m_entries.clear();
        m_changes.clear();
        m_paintChanges.clear();
        m_treeChanges.clear();
    }

    // ---- Brushes ---------------------------------------------------------------------------------

    float BrushWeight(const SculptBrush& brush, float distance)
    {
        if (!(brush.radius > 0.f) || distance >= brush.radius)
            return 0.f;
        const float inner = brush.radius * (1.f - std::clamp(brush.falloff, 0.f, 1.f));
        if (distance <= inner)
            return 1.f;
        const float t = (distance - inner) / std::max(brush.radius - inner, 1e-6f);
        return 1.f - t * t * (3.f - 2.f * t);
    }

    SampleRect TerrainGrid::Around(float2 centre, float radius) const
    {
        const int n = resolution;
        SampleRect r;
        r.x0 = std::clamp(int(std::floor((centre.x - radius) / StepX())) - 1, 0, n);
        r.z0 = std::clamp(int(std::floor((centre.y - radius) / StepZ())) - 1, 0, n);
        r.x1 = std::clamp(int(std::ceil((centre.x + radius) / StepX())) + 2, 0, n);
        r.z1 = std::clamp(int(std::ceil((centre.y + radius) / StepZ())) + 2, 0, n);
        return r;
    }

    std::vector<float> ApplyBrush(const SculptBrush& brush, const TerrainGrid& grid, const std::vector<float>& base,
        const std::vector<float>& sculpt, float2 centre, float seconds, float target, const SampleRect& rect)
    {
        const int n = grid.resolution;
        const int w = rect.x1 - rect.x0;
        std::vector<float> out(size_t(std::max(w, 0)) * size_t(std::max(rect.z1 - rect.z0, 0)), 0.f);
        if (rect.Empty() || base.size() != size_t(n) * size_t(n))
            return out;
        auto sculptAt = [&](int x, int z) { return sculpt.empty() ? 0.f : sculpt[size_t(z) * size_t(n) + size_t(x)]; };
        auto heightAt = [&](int x, int z) {
            x = std::clamp(x, 0, n - 1);
            z = std::clamp(z, 0, n - 1);
            return base[size_t(z) * size_t(n) + size_t(x)] + sculptAt(x, z);
        };
        const float strength = std::clamp(brush.strength, 0.f, 1.f);
        const float dt = std::max(seconds, 0.f);
        for (int z = rect.z0; z < rect.z1; ++z)
            for (int x = rect.x0; x < rect.x1; ++x)
            {
                const float h = heightAt(x, z);
                const float d = length(float2(float(x) * grid.StepX(), float(z) * grid.StepZ()) - centre);
                const float weight = BrushWeight(brush, d);
                float next = h;
                if (weight > 0.f)
                    switch (brush.tool)
                    {
                    case SculptTool::Raise:
                    {
                        // A quarter of the radius a second at full strength: big brushes build big shapes.
                        const float rate = std::max(brush.radius * 0.25f, 0.5f);
                        next = h + (brush.invert ? -1.f : 1.f) * rate * strength * weight * dt;
                        break;
                    }
                    case SculptTool::Smooth:
                    {
                        float sum = 0.f;
                        for (int dz = -1; dz <= 1; ++dz)
                            for (int dx = -1; dx <= 1; ++dx)
                                sum += heightAt(x + dx, z + dz);
                        next = h + (sum / 9.f - h) * std::min(1.f, strength * 12.f * dt) * weight;
                        break;
                    }
                    case SculptTool::Flatten:
                    case SculptTool::SetHeight:
                    {
                        const float goal = brush.tool == SculptTool::Flatten ? target : brush.height;
                        next = h + (goal - h) * std::min(1.f, strength * 6.f * dt) * weight;
                        break;
                    }
                    case SculptTool::Paint:
                    case SculptTool::PaintGrass:
                    case SculptTool::Trees:
                        break;
                    }
                next = std::clamp(next, 0.f, grid.height);
                out[size_t(z - rect.z0) * size_t(w) + size_t(x - rect.x0)] = next - base[size_t(z) * size_t(n) + size_t(x)];
            }
        return out;
    }

    SampleRect PaintTexels(float sizeX, float sizeZ, int resolution, float2 centre, float radius)
    {
        SampleRect r;
        if (resolution < 1 || !(sizeX > 0.f) || !(sizeZ > 0.f))
            return r;
        const float sx = sizeX / float(resolution), sz = sizeZ / float(resolution);
        r.x0 = std::clamp(int(std::floor((centre.x - radius) / sx - 0.5f)) - 1, 0, resolution);
        r.z0 = std::clamp(int(std::floor((centre.y - radius) / sz - 0.5f)) - 1, 0, resolution);
        r.x1 = std::clamp(int(std::ceil((centre.x + radius) / sx - 0.5f)) + 2, 0, resolution);
        r.z1 = std::clamp(int(std::ceil((centre.y + radius) / sz - 0.5f)) + 2, 0, resolution);
        return r;
    }

    std::vector<std::pair<int, PaintDirection>> PaintPlan(int painted, int count, bool less, bool clear)
    {
        std::vector<std::pair<int, PaintDirection>> plan;
        if (painted < 0 || painted >= count)
            return plan;
        if (clear)
        {
            for (int i = 1; i < count; ++i)
                plan.push_back({ i, PaintDirection::Clear });
            return plan;
        }
        if (painted > 0)
            plan.push_back({ painted, less ? PaintDirection::Less : PaintDirection::More });
        if (!less)
            for (int i = painted + 1; i < count; ++i)
                plan.push_back({ i, PaintDirection::Less });
        return plan;
    }

    std::vector<float> ApplyPaint(const SculptBrush& brush, float sizeX, float sizeZ, int resolution,
        const std::vector<float>& current, float2 centre, float seconds, const SampleRect& texels, PaintDirection direction)
    {
        const int w = std::max(texels.x1 - texels.x0, 0);
        std::vector<float> out = current;
        if (resolution < 1 || texels.Empty() || current.size() != size_t(w) * size_t(texels.z1 - texels.z0))
            return out;
        const float sx = sizeX / float(resolution), sz = sizeZ / float(resolution);
        // Two a second at full strength: a layer painted fully in half a second, gently at low strength.
        const float rate = 2.f * std::clamp(brush.strength, 0.f, 1.f) * std::max(seconds, 0.f);
        for (int z = texels.z0; z < texels.z1; ++z)
            for (int x = texels.x0; x < texels.x1; ++x)
            {
                const float d = length(float2((float(x) + 0.5f) * sx, (float(z) + 0.5f) * sz) - centre);
                const float amount = rate * BrushWeight(brush, d);
                if (amount <= 0.f)
                    continue;
                float& v = out[size_t(z - texels.z0) * size_t(w) + size_t(x - texels.x0)];
                switch (direction)
                {
                case PaintDirection::More: v += amount; break;
                case PaintDirection::Less: v -= amount; break;
                case PaintDirection::Clear: v = v > 0.f ? std::max(v - amount, 0.f) : std::min(v + amount, 0.f); break;
                }
                v = std::clamp(v, -1.f, 1.f);
            }
        return out;
    }

    float HeightAt(const TerrainGrid& grid, const std::vector<float>& heights, float2 at)
    {
        const int n = grid.resolution;
        if (heights.size() != size_t(n) * size_t(n) || at.x < 0.f || at.y < 0.f || at.x > grid.width || at.y > grid.length)
            return 0.f;
        return Sample(heights, n, at.x / grid.StepX(), at.y / grid.StepZ());
    }

    std::optional<float3> RayHitTerrain(const TerrainGrid& grid, const std::vector<float>& heights, const float3& origin,
        const float3& rayOrigin, const float3& direction, float maxDistance)
    {
        const int n = grid.resolution;
        if (heights.size() != size_t(n) * size_t(n) || n < 2 || !(dot(direction, direction) > 0.f))
            return std::nullopt;
        const float3 o = rayOrigin - origin;
        const float3 d = normalize(direction);
        // The terrain's box (a little taller than its Height, so a ray grazing the top still enters).
        const float3 lo(0.f, -1.f, 0.f), hi(grid.width, grid.height + 1.f, grid.length);
        float tEnter = 0.f, tExit = maxDistance;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float od = (&o.x)[axis], dd = (&d.x)[axis];
            const float l = (&lo.x)[axis], h = (&hi.x)[axis];
            if (std::abs(dd) < 1e-9f)
            {
                if (od < l || od > h)
                    return std::nullopt;
                continue;
            }
            float t0 = (l - od) / dd, t1 = (h - od) / dd;
            if (t0 > t1)
                std::swap(t0, t1);
            tEnter = std::max(tEnter, t0);
            tExit = std::min(tExit, t1);
        }
        if (tEnter > tExit)
            return std::nullopt;
        // Half a sample a step, then halving between the last two to place it exactly.
        const float step = 0.5f * std::min(grid.StepX(), grid.StepZ());
        auto below = [&](float t) {
            const float3 p = o + d * t;
            return p.y <= HeightAt(grid, heights, float2(p.x, p.z));
        };
        if (below(tEnter))
            return origin + o + d * tEnter;
        float previous = tEnter;
        const int maxSteps = 200000;
        int steps = 0;
        for (float t = tEnter + step; t <= tExit + step && steps < maxSteps; t += step, ++steps)
        {
            const float tc = std::min(t, tExit);
            if (below(tc))
            {
                float a = previous, b = tc;
                for (int i = 0; i < 24; ++i)
                {
                    const float m = 0.5f * (a + b);
                    (below(m) ? b : a) = m;
                }
                return origin + o + d * b;
            }
            previous = tc;
            if (tc >= tExit)
                break;
        }
        return std::nullopt;
    }
}
