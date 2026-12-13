// RayEngine - decals: the grid a hit finds its decals from (DecalGrid.h).

#include "scene/DecalGrid.h"

#include "../../shaders/DecalParameters.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>

using namespace donut::math;

namespace ray
{
    namespace
    {
        struct Cell
        {
            int x, y, z;
            bool operator<(const Cell& o) const { return std::tie(x, y, z) < std::tie(o.x, o.y, o.z); }
        };

        int CellOf(float v) { return int(std::floor(v / float(DECAL_CELL_SIZE))); }

        // A cell's place fits the table's 16 bits an axis (about 65 km each way from the origin).
        bool InRange(const Cell& c)
        {
            return c.x >= -32768 && c.x < 32768 && c.y >= -32768 && c.y < 32768 && c.z >= -32768 && c.z < 32768;
        }

        uint32_t KeyXZ(const Cell& c) { return uint32_t(c.x + 32768) | (uint32_t(c.z + 32768) << 16); }
        uint32_t KeyY(const Cell& c) { return uint32_t(c.y + 32768); }

        // Every cell in a table of `slots`, each within DECAL_MAX_PROBES of its hash's slot; false when one doesn't fit.
        bool Fill(const std::map<Cell, std::vector<uint32_t>>& cells, const std::vector<uint32_t>& starts, uint32_t slots,
            std::vector<uint32_t>& table)
        {
            table.assign(size_t(slots) * DECAL_SLOT_UINTS, 0u);
            size_t n = 0;
            for (const auto& [cell, list] : cells)
            {
                const uint32_t home = DecalCellHash(cell.x, cell.y, cell.z) & (slots - 1);
                bool placed = false;
                for (uint32_t probe = 0; probe < uint32_t(DECAL_MAX_PROBES) && !placed; ++probe)
                {
                    uint32_t* slot = &table[size_t((home + probe) & (slots - 1)) * DECAL_SLOT_UINTS];
                    if ((slot[1] >> 16) != 0u)
                        continue;
                    slot[0] = KeyXZ(cell);
                    slot[1] = KeyY(cell) | (uint32_t(std::min<size_t>(list.size(), 65535)) << 16);
                    slot[2] = starts[n];
                    placed = true;
                }
                if (!placed)
                    return false;
                ++n;
            }
            return true;
        }

        bool Inside(const float* record, const float3& p, float3& local)
        {
            local.x = record[0] * p.x + record[1] * p.y + record[2] * p.z + record[3];
            local.y = record[4] * p.x + record[5] * p.y + record[6] * p.z + record[7];
            local.z = record[8] * p.x + record[9] * p.y + record[10] * p.z + record[11];
            return std::abs(local.x) <= 0.5f && std::abs(local.y) <= 0.5f && std::abs(local.z) <= 0.5f;
        }
    }

    uint32_t DecalCellHash(int x, int y, int z)
    {
        return (uint32_t(x) * 73856093u) ^ (uint32_t(y) * 19349663u) ^ (uint32_t(z) * 83492791u);
    }

    DecalGridData BuildDecalGrid(const std::vector<DecalInput>& decals)
    {
        DecalGridData grid;
        grid.decals = uint32_t(decals.size());
        grid.records.assign(decals.size() * DECAL_RECORD_FLOATS, 0.f);
        std::map<Cell, std::vector<uint32_t>> cells;
        std::vector<uint32_t> large;
        for (size_t i = 0; i < decals.size(); ++i)
        {
            const DecalInput& decal = decals[i];
            float* record = &grid.records[i * DECAL_RECORD_FLOATS];
            record[12] = float(decal.material);
            record[13] = decal.opacity;
            record[14] = std::cos(std::clamp(decal.angleFadeDegrees, 0.f, 90.f) * 3.14159265f / 180.f);
            // A box of no size (a zero scale) holds nothing: its rows stay 0 with a place outside (never inside).
            const float volume = determinant(decal.boxToWorld.m_linear);
            if (!(std::abs(volume) > 1e-12f))
            {
                record[3] = record[7] = record[11] = 2.f;
                continue;
            }
            // World to box: local = world * L + T (donut's row vectors), so row r is L's column r, then T's r.
            const affine3 toBox = inverse(decal.boxToWorld);
            for (int r = 0; r < 3; ++r)
            {
                record[r * 4 + 0] = toBox.m_linear.row0[r];
                record[r * 4 + 1] = toBox.m_linear.row1[r];
                record[r * 4 + 2] = toBox.m_linear.row2[r];
                record[r * 4 + 3] = toBox.m_translation[r];
            }
            // The cells its box's bounds touch (a turned box touches a few it doesn't reach: harmless,
            // each hit tests the box itself).
            float3 low(1e30f), high(-1e30f);
            for (int corner = 0; corner < 8; ++corner)
            {
                const float3 local((corner & 1) ? 0.5f : -0.5f, (corner & 2) ? 0.5f : -0.5f, (corner & 4) ? 0.5f : -0.5f);
                const float3 world = decal.boxToWorld.transformPoint(local);
                low = min(low, world);
                high = max(high, world);
            }
            const Cell a = { CellOf(low.x), CellOf(low.y), CellOf(low.z) };
            const Cell b = { CellOf(high.x), CellOf(high.y), CellOf(high.z) };
            const double count = double(b.x - a.x + 1) * double(b.y - a.y + 1) * double(b.z - a.z + 1);
            if (count > double(DECAL_MAX_CELLS) || !InRange(a) || !InRange(b))
            {
                large.push_back(uint32_t(i));   // (too far out for the table's 16 bits: read everywhere too)
                continue;
            }
            for (int z = a.z; z <= b.z; ++z)
                for (int y = a.y; y <= b.y; ++y)
                    for (int x = a.x; x <= b.x; ++x)
                        cells[{ x, y, z }].push_back(uint32_t(i));
        }

        // Each list with what's on top first (the higher Priority; the same: the later given): a hit
        // keeps the first DECAL_MAX_AT_POINT that hold its point and draws them last to first.
        const auto onTopFirst = [&](uint32_t a, uint32_t b) {
            return decals[a].priority != decals[b].priority ? decals[a].priority > decals[b].priority : a > b;
        };
        std::sort(large.begin(), large.end(), onTopFirst);
        for (auto& [cell, list] : cells)
            std::sort(list.begin(), list.end(), onTopFirst);
        grid.largeLeftOut = large.size() > size_t(DECAL_MAX_LARGE) ? uint32_t(large.size() - DECAL_MAX_LARGE) : 0u;
        large.resize(std::min<size_t>(large.size(), DECAL_MAX_LARGE));
        grid.largeCount = uint32_t(large.size());
        grid.indices = large;
        std::vector<uint32_t> starts;
        starts.reserve(cells.size());
        for (const auto& [cell, list] : cells)
        {
            starts.push_back(uint32_t(grid.indices.size()));
            grid.indices.insert(grid.indices.end(), list.begin(), list.end());
            grid.mostInCell = std::max(grid.mostInCell, uint32_t(list.size()));
        }
        if (cells.empty())
            return grid;   // (no table: tableMask 0 and an empty table mean "no cells")

        // At most half full, and grown until every cell is within the probes a hit makes.
        uint32_t slots = 16;
        while (slots < cells.size() * 2)
            slots *= 2;
        while (!Fill(cells, starts, slots, grid.table))
            slots *= 2;
        grid.tableMask = slots - 1;
        return grid;
    }

    std::vector<uint32_t> PackDecalGrid(const DecalGridData& grid)
    {
        std::vector<uint32_t> words(DECAL_HEADER_UINTS, 0u);
        words[0] = uint32_t(words.size() * 4);
        for (float value : grid.records)
        {
            uint32_t bits;
            std::memcpy(&bits, &value, sizeof(bits));
            words.push_back(bits);
        }
        words[1] = uint32_t(words.size() * 4);
        words.insert(words.end(), grid.table.begin(), grid.table.end());
        words[2] = grid.tableMask;
        words[3] = uint32_t(words.size() * 4);
        words.insert(words.end(), grid.indices.begin(), grid.indices.end());
        words[4] = grid.largeCount;
        words[5] = grid.table.empty() ? 0u : 1u;
        words[6] = grid.decals;
        return words;
    }

    float3 DecalBoxPoint(const DecalGridData& grid, uint32_t index, const float3& point)
    {
        float3 local;
        Inside(&grid.records[size_t(index) * DECAL_RECORD_FLOATS], point, local);
        return local;
    }

    std::vector<uint32_t> DecalsAt(const DecalGridData& grid, const float3& point)
    {
        // Gathered as the shader does: the large list, then the cell's, each with what's on top first.
        std::vector<uint32_t> large, inCell;
        float3 local;
        auto take = [&](std::vector<uint32_t>& found, uint32_t first, uint32_t count) {
            for (uint32_t i = 0; i < count && i < uint32_t(DECAL_MAX_LIST) && large.size() + inCell.size() < size_t(DECAL_MAX_AT_POINT); ++i)
            {
                const uint32_t index = grid.indices[first + i];
                if (Inside(&grid.records[size_t(index) * DECAL_RECORD_FLOATS], point, local))
                    found.push_back(index);
            }
        };
        take(large, 0, grid.largeCount);
        const Cell cell = { CellOf(point.x), CellOf(point.y), CellOf(point.z) };
        if (!grid.table.empty() && InRange(cell))
        {
            const uint32_t home = DecalCellHash(cell.x, cell.y, cell.z) & grid.tableMask;
            for (uint32_t probe = 0; probe < uint32_t(DECAL_MAX_PROBES); ++probe)
            {
                const uint32_t* slot = &grid.table[size_t((home + probe) & grid.tableMask) * DECAL_SLOT_UINTS];
                const uint32_t count = slot[1] >> 16;
                if (count == 0u)
                    break;   // (an empty slot: the cell isn't in the table)
                if (slot[0] == KeyXZ(cell) && (slot[1] & 0xFFFFu) == KeyY(cell))
                {
                    take(inCell, slot[2], count);
                    break;
                }
            }
        }
        // Drawn: the large ones under the cell's, each from the bottom up.
        std::vector<uint32_t> drawn(large.rbegin(), large.rend());
        drawn.insert(drawn.end(), inCell.rbegin(), inCell.rend());
        return drawn;
    }

    float3x3 DecalAxesOn(const float3& normal, float turnDegrees)
    {
        const float3 n = dot(normal, normal) > 1e-8f ? normalize(normal) : float3(0.f, 1.f, 0.f);
        const float3 z = -n;
        const float3 towards = std::abs(n.y) > 0.99f ? float3(0.f, 0.f, -1.f) : float3(0.f, 1.f, 0.f);
        const float3 x = normalize(cross(towards, z));
        const float3 y = cross(z, x);
        // Turned about the way it projects.
        const float turn = turnDegrees * 3.14159265f / 180.f;
        return float3x3(x * std::cos(turn) + y * std::sin(turn), y * std::cos(turn) - x * std::sin(turn), z);
    }
}
