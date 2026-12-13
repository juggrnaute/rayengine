// RayEngine - one agent type's navigation mesh (NavMesh.h). A tile is built the usual Recast way:
// the triangles rasterized into columns of cells, the walkable tops kept where the agent fits (its
// height clear above, its radius from any edge), those grouped into regions, outlined and made into
// convex polygons, with a finer mesh of heights over them (so a path's points sit on the ground).
// Copyright (c) 2026 RayEngine contributors.

#include "navigation/NavMesh.h"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr unsigned short kWalkable = 1;   // (polygon flag: walkable ground)
        constexpr int kMaxPathPolygons = 4096;
        constexpr int kMaxPathPoints = 512;

        // Recast's output owned and freed with it.
        struct Built
        {
            rcHeightfield* heights = rcAllocHeightfield();
            rcCompactHeightfield* compact = rcAllocCompactHeightfield();
            rcContourSet* contours = rcAllocContourSet();
            rcPolyMesh* polygons = rcAllocPolyMesh();
            rcPolyMeshDetail* detail = rcAllocPolyMeshDetail();
            ~Built()
            {
                rcFreeHeightField(heights);
                rcFreeCompactHeightfield(compact);
                rcFreeContourSet(contours);
                rcFreePolyMesh(polygons);
                rcFreePolyMeshDetail(detail);
            }
        };

        int NextPowerOfTwo(int n)
        {
            int p = 1;
            while (p < n)
                p <<= 1;
            return p;
        }
    }

    NavCells NavCellsFor(const NavAgentType& type)
    {
        NavCells cells;
        const float wanted = std::clamp(type.radius * 0.5f, 0.05f, 0.5f);
        cells.perTile = std::max(1, int(std::lround(kNavTileMetres / wanted)));
        cells.size = kNavTileMetres / float(cells.perTile);
        cells.height = cells.size * 0.5f;
        return cells;
    }

    float NavTilePadding(const NavAgentType& type)
    {
        const NavCells cells = NavCellsFor(type);
        return (std::ceil(type.radius / cells.size) + 3.f) * cells.size;
    }

    struct NavMesh::Detour
    {
        dtNavMesh* mesh = dtAllocNavMesh();
        dtNavMeshQuery* query = dtAllocNavMeshQuery();
        dtQueryFilter filter;
        ~Detour()
        {
            dtFreeNavMeshQuery(query);
            dtFreeNavMesh(mesh);
        }
    };

    NavMesh::NavMesh(const NavAgentType& type)
        : m_type(type), m_cells(NavCellsFor(type))
    {
    }

    NavMesh::~NavMesh() = default;

    bool NavMesh::Init(const float3& min, const float3& max)
    {
        m_detour = std::make_unique<Detour>();
        m_min = min;
        m_max = max;
        m_tilesX = std::max(1, int(std::ceil((max.x - min.x) / kNavTileMetres)));
        m_tilesZ = std::max(1, int(std::ceil((max.z - min.z) / kNavTileMetres)));
        dtNavMeshParams params{};
        params.orig[0] = min.x;
        params.orig[1] = min.y;
        params.orig[2] = min.z;
        params.tileWidth = kNavTileMetres;
        params.tileHeight = kNavTileMetres;
        params.maxTiles = NextPowerOfTwo(m_tilesX * m_tilesZ);
        params.maxPolys = 1 << 16;
        if (dtStatusFailed(m_detour->mesh->init(&params)) || dtStatusFailed(m_detour->query->init(m_detour->mesh, 4096)))
        {
            m_detour.reset();
            return false;
        }
        m_detour->filter.setIncludeFlags(kWalkable);
        m_detour->filter.setExcludeFlags(0);
        return true;
    }

    void NavMesh::TileBounds(int x, int z, float padding, float3& min, float3& max) const
    {
        min = float3(m_min.x + float(x) * kNavTileMetres - padding, m_min.y, m_min.z + float(z) * kNavTileMetres - padding);
        max = float3(m_min.x + float(x + 1) * kNavTileMetres + padding, m_max.y, m_min.z + float(z + 1) * kNavTileMetres + padding);
    }

    dtNavMesh* NavMesh::DetourMesh() const
    {
        return m_detour ? m_detour->mesh : nullptr;
    }

    bool NavWater::Covers(float x, float z) const
    {
        if (everywhere)
            return true;
        const float dx = x - centre.x, dz = z - centre.y;
        const float along = dx * axisX.x + dz * axisX.y;
        const float across = -dx * axisX.y + dz * axisX.x;
        return std::abs(along) <= halfSize.x && std::abs(across) <= halfSize.y;
    }

    NavTileData NavMesh::MakeTile(int x, int z, const std::vector<float3>& triangles, const std::vector<NavWater>& water) const
    {
        NavTileData out;
        out.x = x;
        out.z = z;
        if (triangles.size() < 3 || !m_detour)
            return out;

        rcConfig config{};
        config.cs = m_cells.size;
        config.ch = m_cells.height;
        config.walkableSlopeAngle = std::clamp(m_type.maxSlope, 0.f, 89.f);
        config.walkableHeight = std::max(3, int(std::ceil(m_type.height / config.ch)));
        config.walkableClimb = std::max(0, int(std::floor(m_type.stepHeight / config.ch)));
        config.walkableRadius = std::max(0, int(std::ceil(m_type.radius / config.cs)));
        config.maxEdgeLen = int(12.f / config.cs);
        config.maxSimplificationError = 1.3f;
        config.minRegionArea = 8 * 8;
        config.mergeRegionArea = 20 * 20;
        config.maxVertsPerPoly = 6;
        config.tileSize = m_cells.perTile;
        config.borderSize = config.walkableRadius + 3;
        config.width = config.tileSize + config.borderSize * 2;
        config.height = config.tileSize + config.borderSize * 2;
        config.detailSampleDist = config.cs * 6.f;
        config.detailSampleMaxError = config.ch;
        // The tile's own square, its border of cells around it, and the world's heights.
        float3 bmin = float3(m_min.x + float(x) * kNavTileMetres - float(config.borderSize) * config.cs, m_min.y,
            m_min.z + float(z) * kNavTileMetres - float(config.borderSize) * config.cs);
        const float3 bmax = float3(bmin.x + float(config.width) * config.cs, m_max.y, bmin.z + float(config.height) * config.cs);
        std::memcpy(config.bmin, &bmin.x, sizeof(float) * 3);
        std::memcpy(config.bmax, &bmax.x, sizeof(float) * 3);

        const int triangleCount = int(triangles.size() / 3);
        std::vector<int> indices(size_t(triangleCount) * 3);
        for (size_t i = 0; i < indices.size(); ++i)
            indices[i] = int(i);
        std::vector<unsigned char> areas(size_t(triangleCount), 0);
        const float* vertices = &triangles[0].x;
        static_assert(sizeof(float3) == sizeof(float) * 3);

        rcContext context(false);
        Built built;
        if (!rcCreateHeightfield(&context, *built.heights, config.width, config.height, config.bmin, config.bmax, config.cs, config.ch))
            return out;
        rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices, int(triangles.size()), indices.data(), triangleCount, areas.data());
        if (!rcRasterizeTriangles(&context, vertices, int(triangles.size()), indices.data(), areas.data(), triangleCount, *built.heights, config.walkableClimb))
            return out;
        rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *built.heights);
        rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *built.heights);
        rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *built.heights);
        // A type with a Max Water Depth doesn't walk deeper water: each cell's surfaces lower than a
        // water's level there by more than it lose their walkable mark, so the mesh stops where the
        // water gets that deep. (None by default: the ground under water is ground.)
        if (!water.empty() && m_type.maxWaterDepth > 0.f)
        {
            rcHeightfield& field = *built.heights;
            for (int cz = 0; cz < field.height; ++cz)
                for (int cx = 0; cx < field.width; ++cx)
                {
                    rcSpan* span = field.spans[cx + cz * field.width];
                    if (!span)
                        continue;
                    const float wx = bmin.x + (float(cx) + 0.5f) * config.cs, wz = bmin.z + (float(cz) + 0.5f) * config.cs;
                    float level = -std::numeric_limits<float>::max();
                    for (const NavWater& w : water)
                        if (w.level > level && w.Covers(wx, wz))
                            level = w.level;
                    for (; span && level > -std::numeric_limits<float>::max(); span = span->next)
                        if (bmin.y + float(span->smax) * config.ch < level - m_type.maxWaterDepth)
                            span->area = RC_NULL_AREA;
                }
        }
        if (!rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *built.heights, *built.compact))
            return out;
        if (!rcErodeWalkableArea(&context, config.walkableRadius, *built.compact))
            return out;
        if (!rcBuildDistanceField(&context, *built.compact))
            return out;
        if (!rcBuildRegions(&context, *built.compact, config.borderSize, config.minRegionArea, config.mergeRegionArea))
            return out;
        if (!rcBuildContours(&context, *built.compact, config.maxSimplificationError, config.maxEdgeLen, *built.contours))
            return out;
        if (built.contours->nconts == 0)
            return out;
        if (!rcBuildPolyMesh(&context, *built.contours, config.maxVertsPerPoly, *built.polygons))
            return out;
        if (!rcBuildPolyMeshDetail(&context, *built.polygons, *built.compact, config.detailSampleDist, config.detailSampleMaxError, *built.detail))
            return out;
        rcPolyMesh& mesh = *built.polygons;
        if (mesh.npolys == 0)
            return out;
        for (int i = 0; i < mesh.npolys; ++i)
        {
            mesh.flags[i] = mesh.areas[i] == RC_WALKABLE_AREA ? kWalkable : 0;
            if (mesh.areas[i] == RC_WALKABLE_AREA)
                mesh.areas[i] = 0;
        }

        dtNavMeshCreateParams params{};
        params.verts = mesh.verts;
        params.vertCount = mesh.nverts;
        params.polys = mesh.polys;
        params.polyAreas = mesh.areas;
        params.polyFlags = mesh.flags;
        params.polyCount = mesh.npolys;
        params.nvp = mesh.nvp;
        params.detailMeshes = built.detail->meshes;
        params.detailVerts = built.detail->verts;
        params.detailVertsCount = built.detail->nverts;
        params.detailTris = built.detail->tris;
        params.detailTriCount = built.detail->ntris;
        params.walkableHeight = m_type.height;
        params.walkableRadius = m_type.radius;
        params.walkableClimb = m_type.stepHeight;
        params.tileX = x;
        params.tileY = z;
        params.tileLayer = 0;
        std::memcpy(params.bmin, mesh.bmin, sizeof(float) * 3);
        std::memcpy(params.bmax, mesh.bmax, sizeof(float) * 3);
        params.cs = config.cs;
        params.ch = config.ch;
        params.buildBvTree = true;
        unsigned char* data = nullptr;
        int size = 0;
        if (!dtCreateNavMeshData(&params, &data, &size))
            return out;
        out.bytes = std::make_shared<std::vector<uint8_t>>(data, data + size);
        dtFree(data);
        return out;
    }

    void NavMesh::AddTile(const NavTileData& tile)
    {
        if (!m_detour)
            return;
        RemoveTile(tile.x, tile.z);
        if (!tile.bytes || tile.bytes->empty())
            return;
        // Detour keeps the bytes it's given: a copy of its own, freed with the tile.
        unsigned char* data = static_cast<unsigned char*>(dtAlloc(int(tile.bytes->size()), DT_ALLOC_PERM));
        std::memcpy(data, tile.bytes->data(), tile.bytes->size());
        if (dtStatusFailed(m_detour->mesh->addTile(data, int(tile.bytes->size()), DT_TILE_FREE_DATA, 0, nullptr)))
            dtFree(data);
    }

    void NavMesh::RemoveTile(int x, int z)
    {
        if (!m_detour)
            return;
        if (const dtTileRef ref = m_detour->mesh->getTileRefAt(x, z, 0))
            m_detour->mesh->removeTile(ref, nullptr, nullptr);
    }

    size_t NavMesh::TileCount() const
    {
        if (!m_detour)
            return 0;
        size_t count = 0;
        const dtNavMesh& mesh = *m_detour->mesh;
        for (int i = 0; i < mesh.getMaxTiles(); ++i)
            if (const dtMeshTile* tile = mesh.getTile(i); tile && tile->header)
                ++count;
        return count;
    }

    size_t NavMesh::PolygonCount() const
    {
        if (!m_detour)
            return 0;
        size_t count = 0;
        const dtNavMesh& mesh = *m_detour->mesh;
        for (int i = 0; i < mesh.getMaxTiles(); ++i)
            if (const dtMeshTile* tile = mesh.getTile(i); tile && tile->header)
                count += size_t(tile->header->polyCount);
        return count;
    }

    bool NavMesh::NearestPoint(const float3& at, float reach, float reachUp, float3& out) const
    {
        if (!m_detour)
            return false;
        const float extents[3] = { reach, reachUp, reach };
        dtPolyRef ref = 0;
        float nearest[3];
        if (dtStatusFailed(m_detour->query->findNearestPoly(&at.x, extents, &m_detour->filter, &ref, nearest)) || !ref)
            return false;
        out = float3(nearest[0], nearest[1], nearest[2]);
        return true;
    }

    bool NavMesh::FindPath(const float3& from, const float3& to, std::vector<float3>& points, bool* complete) const
    {
        points.clear();
        if (complete)
            *complete = false;
        if (!m_detour)
            return false;
        const float extents[3] = { 2.f, 4.f, 2.f };
        dtPolyRef start = 0, end = 0;
        float startAt[3], endAt[3];
        if (dtStatusFailed(m_detour->query->findNearestPoly(&from.x, extents, &m_detour->filter, &start, startAt)) || !start)
            return false;
        if (dtStatusFailed(m_detour->query->findNearestPoly(&to.x, extents, &m_detour->filter, &end, endAt)) || !end)
        {
            // (`to` not near any ground: aimed at as far as it goes, from where the path starts)
            end = 0;
        }
        std::vector<dtPolyRef> path(kMaxPathPolygons);
        int count = 0;
        const float* target = end ? endAt : &to.x;
        const dtStatus status = m_detour->query->findPath(start, end ? end : start, startAt, target, &m_detour->filter, path.data(), &count, kMaxPathPolygons);
        if (dtStatusFailed(status) || count == 0)
            return false;
        // A partial path ends at the polygon nearest `to`: its point nearest `to` is where it goes.
        float last[3] = { target[0], target[1], target[2] };
        const bool reached = end && path[size_t(count) - 1] == end && !dtStatusDetail(status, DT_PARTIAL_RESULT);
        if (!reached)
            m_detour->query->closestPointOnPoly(path[size_t(count) - 1], &to.x, last, nullptr);
        std::vector<float> corners(size_t(kMaxPathPoints) * 3);
        int cornerCount = 0;
        if (dtStatusFailed(m_detour->query->findStraightPath(startAt, last, path.data(), count, corners.data(), nullptr, nullptr, &cornerCount, kMaxPathPoints)))
            return false;
        points.reserve(size_t(cornerCount));
        for (int i = 0; i < cornerCount; ++i)
            points.push_back(float3(corners[size_t(i) * 3], corners[size_t(i) * 3 + 1], corners[size_t(i) * 3 + 2]));
        if (complete)
            *complete = reached;
        return !points.empty();
    }

    bool NavMesh::RandomPointNear(const float3& centre, float radius, const std::function<float()>& random, float3& out) const
    {
        if (!m_detour || !random)
            return false;
        const float extents[3] = { 2.f, 4.f, 2.f };
        dtPolyRef start = 0;
        float startAt[3];
        if (dtStatusFailed(m_detour->query->findNearestPoly(&centre.x, extents, &m_detour->filter, &start, startAt)) || !start)
            return false;
        // Detour picks a polygon the circle touches, then a point in it, which can lie outside the
        // circle: a few tries for one inside, else where `centre` stands.
        static thread_local const std::function<float()>* source = nullptr;
        source = &random;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            dtPolyRef ref = 0;
            float point[3];
            if (dtStatusFailed(m_detour->query->findRandomPointAroundCircle(start, startAt, radius, &m_detour->filter,
                    [] { return std::clamp((*source)(), 0.f, 0.999999f); }, &ref, point)) || !ref)
                break;
            const float dx = point[0] - startAt[0], dz = point[2] - startAt[2];
            if (dx * dx + dz * dz <= radius * radius)
            {
                out = float3(point[0], point[1], point[2]);
                return true;
            }
        }
        out = float3(startAt[0], startAt[1], startAt[2]);
        return true;
    }

    void NavMesh::ForEachPolygon(const float3& centre, float radius, const std::function<void(const float3*, int)>& visit) const
    {
        if (!m_detour)
            return;
        const dtNavMesh& mesh = *m_detour->mesh;
        float3 corners[DT_VERTS_PER_POLYGON];
        for (int i = 0; i < mesh.getMaxTiles(); ++i)
        {
            const dtMeshTile* tile = mesh.getTile(i);
            if (!tile || !tile->header)
                continue;
            if (radius > 0.f)
            {
                const float* b0 = tile->header->bmin;
                const float* b1 = tile->header->bmax;
                const float dx = std::max({ b0[0] - centre.x, 0.f, centre.x - b1[0] });
                const float dz = std::max({ b0[2] - centre.z, 0.f, centre.z - b1[2] });
                if (dx * dx + dz * dz > radius * radius)
                    continue;
            }
            for (int p = 0; p < tile->header->polyCount; ++p)
            {
                const dtPoly& poly = tile->polys[p];
                if (poly.getType() != DT_POLYTYPE_GROUND)
                    continue;
                bool near = radius <= 0.f;
                for (int v = 0; v < poly.vertCount; ++v)
                {
                    const float* at = &tile->verts[poly.verts[v] * 3];
                    corners[v] = float3(at[0], at[1], at[2]);
                    const float dx = at[0] - centre.x, dz = at[2] - centre.z;
                    near = near || dx * dx + dz * dz <= radius * radius;
                }
                if (near)
                    visit(corners, int(poly.vertCount));
            }
        }
    }
}
