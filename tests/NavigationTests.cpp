// RayEngine - AI navigation (docs/plans/navigation.md, N1): navigation meshes built in tiles from
// the triangles of what agents walk on, one per agent type, and paths found on them: floors, stairs,
// balconies above floors, gaps too narrow for a size of agent.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "navigation/NavCrowd.h"
#include <chrono>
#include <thread>
#include "navigation/NavMesh.h"
#include "navigation/NavScene.h"
#include "navigation/NavWorld.h"
#include "play/GameRuntime.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"

#include <array>
#include <cmath>
#include <functional>

using namespace ray;
using namespace donut::math;

namespace
{
    using Triangles = std::vector<float3>;

    // A box's twelve triangles, facing out (counter-clockwise seen from outside).
    void AddBox(Triangles& out, const float3& min, const float3& max)
    {
        const float3 c[8] = {
            { min.x, min.y, min.z }, { max.x, min.y, min.z }, { max.x, min.y, max.z }, { min.x, min.y, max.z },
            { min.x, max.y, min.z }, { max.x, max.y, min.z }, { max.x, max.y, max.z }, { min.x, max.y, max.z },
        };
        const int quads[6][4] = {
            { 4, 7, 6, 5 },   // top (+y)
            { 0, 1, 2, 3 },   // bottom (-y)
            { 3, 2, 6, 7 },   // +z
            { 1, 0, 4, 5 },   // -z
            { 2, 1, 5, 6 },   // +x
            { 0, 3, 7, 4 },   // -x
        };
        for (const auto& q : quads)
        {
            out.insert(out.end(), { c[q[0]], c[q[1]], c[q[2]] });
            out.insert(out.end(), { c[q[0]], c[q[2]], c[q[3]] });
        }
    }

    bool Near(const float3& a, const float3& b, float within)
    {
        return length(a - b) <= within;
    }

    float PathLength(const std::vector<float3>& points)
    {
        float total = 0.f;
        for (size_t i = 1; i < points.size(); ++i)
            total += length(points[i] - points[i - 1]);
        return total;
    }

    // A world of triangles, gathered as the physics world would (everything; the builder keeps what's in reach).
    NavWorld::Gather GatherAll(const Triangles& triangles)
    {
        return [&triangles](const float3&, const float3&, Triangles& out) { out = triangles; };
    }

    // Built on this thread, every tile.
    void BuildAll(NavWorld& world, std::vector<NavAgentType> types, const Triangles& triangles, const float3& min, const float3& max)
    {
        world.Begin(std::move(types), min, max, 0);
        world.Finish(GatherAll(triangles));
    }
}

TEST_CASE("Navigation: a type's cells are half its radius, a whole number to a tile")
{
    NavAgentType humanoid;
    const NavCells cells = NavCellsFor(humanoid);
    CHECK(cells.size == doctest::Approx(0.15f).epsilon(0.02));
    CHECK(float(cells.perTile) * cells.size == doctest::Approx(kNavTileMetres));
    CHECK(cells.height == doctest::Approx(cells.size * 0.5f));
    NavAgentType mouse;
    mouse.radius = 0.02f;
    CHECK(NavCellsFor(mouse).size >= 0.05f - 1e-4f);   // (never finer than 5 cm)
}

TEST_CASE("Navigation: a floor is walkable; a path goes around a box in the middle")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));   // the floor, its top at y = 0
    AddBox(world, float3(-1.f, 0.f, -4.f), float3(1.f, 2.f, 4.f));        // a box in the way
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    REQUIRE(nav.Ready());
    const NavMesh& mesh = *nav.Mesh(0);
    CHECK(mesh.PolygonCount() > 0);

    float3 at;
    REQUIRE(mesh.NearestPoint(float3(-6.f, 0.5f, 0.f), 1.f, 1.f, at));
    CHECK(at.y == doctest::Approx(0.f).epsilon(0.1));

    std::vector<float3> path;
    bool complete = false;
    REQUIRE(mesh.FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path, &complete));
    CHECK(complete);
    CHECK(Near(path.front(), float3(-6.f, 0.f, 0.f), 0.3f));
    CHECK(Near(path.back(), float3(6.f, 0.f, 0.f), 0.3f));
    CHECK(PathLength(path) > 12.5f);   // (around the box's end, not through it)
    for (const float3& p : path)
        CHECK_FALSE((std::abs(p.x) < 1.2f && std::abs(p.z) < 4.2f));   // (no corner inside it, radius kept)
}

TEST_CASE("Navigation: stairs up to a balcony above the floor; both levels walkable, joined")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));   // floor
    AddBox(world, float3(2.f, 2.8f, -10.f), float3(10.f, 3.f, 10.f));     // a balcony 3 m up, the floor under it clear
    // Stairs along +x from x = -4 to 2: 15 steps of 0.2 m up, 0.4 m deep, 2 m wide.
    for (int i = 0; i < 15; ++i)
        AddBox(world, float3(-4.f + 0.4f * float(i), 0.f, -1.f), float3(2.f, 0.2f * float(i + 1), 1.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 6.f, 10.f));
    const NavMesh& mesh = *nav.Mesh(0);

    // Under the balcony and on it: two levels at the same spot.
    float3 below, above;
    REQUIRE(mesh.NearestPoint(float3(6.f, 0.5f, 6.f), 1.f, 1.f, below));
    REQUIRE(mesh.NearestPoint(float3(6.f, 3.5f, 6.f), 1.f, 1.f, above));
    CHECK(below.y == doctest::Approx(0.f).epsilon(0.1));
    CHECK(above.y == doctest::Approx(3.f).epsilon(0.1));

    // From the floor up the stairs onto the balcony.
    std::vector<float3> path;
    bool complete = false;
    REQUIRE(mesh.FindPath(float3(-8.f, 0.f, 0.f), float3(6.f, 3.f, 6.f), path, &complete));
    CHECK(complete);
    CHECK(path.back().y == doctest::Approx(3.f).epsilon(0.15));
}

TEST_CASE("Navigation: a gap fits a small agent type but not a wide one; each type its own mesh")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    // A wall across x = 0, with a 0.5 m gap at z = 0.
    AddBox(world, float3(-0.2f, 0.f, -10.f), float3(0.2f, 2.f, -0.25f));
    AddBox(world, float3(-0.2f, 0.f, 0.25f), float3(0.2f, 2.f, 10.f));
    NavAgentType wide;                 // radius 0.3: needs 0.6 m
    NavAgentType small;
    small.name = "Small";
    small.radius = 0.15f;              // needs 0.3 m
    small.height = 0.6f;
    NavWorld nav;
    BuildAll(nav, { wide, small }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    REQUIRE(nav.Types().size() == 2);
    CHECK(nav.TypeIndex("Small") == 1);
    CHECK(nav.TypeIndex("Nobody") == -1);

    std::vector<float3> path;
    bool complete = true;
    nav.Mesh(0)->FindPath(float3(-5.f, 0.f, 0.f), float3(5.f, 0.f, 0.f), path, &complete);
    CHECK_FALSE(complete);             // (the wide one can't get through)
    REQUIRE(nav.Mesh(1)->FindPath(float3(-5.f, 0.f, 0.f), float3(5.f, 0.f, 0.f), path, &complete));
    CHECK(complete);
    CHECK(PathLength(path) < 10.5f);   // (straight through the gap)
}

TEST_CASE("Navigation: headroom: a low ceiling keeps a tall type out")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    AddBox(world, float3(-3.f, 1.2f, -3.f), float3(3.f, 1.4f, 3.f));   // a table top 1.2 m up
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    float3 at;
    // Under the table: no walkable floor for a 1.8 m type (the nearest is beside it or on top).
    REQUIRE(nav.Mesh(0)->NearestPoint(float3(0.f, 0.f, 0.f), 0.5f, 0.3f, at) == false);
}

TEST_CASE("Navigation: a world of several tiles; paths cross them; built nearest the focus first")
{
    Triangles world;
    AddBox(world, float3(0.f, -1.f, 0.f), float3(64.f, 0.f, 16.f));   // 4 tiles along x
    NavWorld nav;
    nav.Begin({ NavAgentType{} }, float3(0.f, -1.f, 0.f), float3(64.f, 3.f, 16.f), 0);
    CHECK(nav.TilesTotal() == 4);
    // One tile a frame (a budget of nothing: at least one is always gathered), from the focus at the far end.
    nav.Update(float3(60.f, 0.f, 8.f), GatherAll(world), 0.0);
    CHECK(nav.TilesBuilt() == 1);
    float3 at;
    CHECK(nav.Mesh(0)->NearestPoint(float3(56.f, 0.f, 8.f), 1.f, 1.f, at));
    CHECK_FALSE(nav.Mesh(0)->NearestPoint(float3(4.f, 0.f, 8.f), 1.f, 1.f, at));
    nav.Finish(GatherAll(world));
    CHECK(nav.Ready());
    std::vector<float3> path;
    bool complete = false;
    REQUIRE(nav.Mesh(0)->FindPath(float3(2.f, 0.f, 8.f), float3(62.f, 0.f, 8.f), path, &complete));
    CHECK(complete);
    CHECK(PathLength(path) == doctest::Approx(60.f).epsilon(0.02));
}

TEST_CASE("Navigation: worker threads build the same mesh")
{
    Triangles world;
    AddBox(world, float3(0.f, -1.f, 0.f), float3(48.f, 0.f, 48.f));
    AddBox(world, float3(20.f, 0.f, 0.f), float3(22.f, 2.f, 40.f));
    NavWorld nav;
    nav.Begin({ NavAgentType{} }, float3(0.f, -1.f, 0.f), float3(48.f, 3.f, 48.f), 3);
    nav.Finish(GatherAll(world));
    REQUIRE(nav.Ready());
    CHECK(nav.Mesh(0)->TileCount() == 9);
    std::vector<float3> path;
    bool complete = false;
    REQUIRE(nav.Mesh(0)->FindPath(float3(5.f, 0.f, 5.f), float3(40.f, 0.f, 5.f), path, &complete));
    CHECK(complete);
    CHECK(PathLength(path) > 70.f);   // (round the wall's end at z = 40, not through it)
    nav.End();
    CHECK_FALSE(nav.Running());
}

TEST_CASE("Navigation: an area limits the tiles built (the editor's view near the camera)")
{
    Triangles world;
    AddBox(world, float3(0.f, -1.f, 0.f), float3(160.f, 0.f, 16.f));   // 10 tiles along x
    NavWorld nav;
    nav.Begin({ NavAgentType{} }, float3(0.f, -1.f, 0.f), float3(160.f, 3.f, 16.f), 0);
    nav.SetArea(float3(8.f, 0.f, 8.f), 30.f);
    CHECK(nav.TilesTotal() == 3);   // (the tile it's in and the next two: within 30 m of x = 8)
    nav.Finish(GatherAll(world));
    CHECK(nav.Ready());
    CHECK(nav.Mesh(0)->TileCount() == 3);
}

TEST_CASE("Navigation: built at Play from the scene's fixed colliders; moving ones and triggers left out")
{
    SceneWorld world;
    SceneDocument document{ world };
    GameRuntime runtime;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    auto prefab = [](const std::string& name, const std::vector<ComponentData>& components) {
        PrefabFileData file;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = name;
        root.components = components;
        file.entities.push_back(root);
        return file;
    };
    const Guid ground = Guid::Parse("9c000000a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid wall = Guid::Parse("9c000001a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid crate = Guid::Parse("9c000002a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid zone = Guid::Parse("9c000003a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData slab{ "Collider#9101" };
    slab.fields["size"] = vec(30.f, 1.f, 30.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    document.SetPrefab(ground, "Ground.prefab", prefab("Ground", { slab }));
    ComponentData block{ "Collider#9102" };
    block.fields["size"] = vec(2.f, 2.f, 12.f);
    block.fields["offset"] = vec(0.f, 1.f, 0.f);
    document.SetPrefab(wall, "Wall.prefab", prefab("Wall", { block }));
    ComponentData box{ "Collider#9103" };
    box.fields["size"] = vec(2.f, 2.f, 30.f);
    box.fields["offset"] = vec(0.f, 1.f, 0.f);
    document.SetPrefab(crate, "Crate.prefab", prefab("Crate", { box, ComponentData{ "Rigidbody#9104" } }));
    ComponentData trigger{ "Collider#9105" };
    trigger.fields["size"] = vec(2.f, 2.f, 30.f);
    trigger.fields["offset"] = vec(0.f, 1.f, 0.f);
    trigger.fields["trigger"] = true;
    document.SetPrefab(zone, "Zone.prefab", prefab("Zone", { trigger }));
    document.AddInstance(ground, float3(0.f));
    document.AddInstance(wall, float3(0.f));               // a fixed wall across the middle (z -6 to 6)
    document.AddInstance(crate, float3(8.f, 0.f, 0.f));    // a moving one, across the whole floor: not an obstacle
    document.AddInstance(zone, float3(-8.f, 0.f, 0.f));    // a trigger, the same: walked through
    world.UpdateTransforms();
    runtime.Begin(document, world, nullptr);
    runtime.FinishNavigation();
    const NavWorld& nav = runtime.Navigation();
    REQUIRE(nav.Ready());
    REQUIRE(nav.Types().size() == 1);
    std::vector<float3> path;
    bool complete = false;
    REQUIRE(nav.Mesh(0)->FindPath(float3(-12.f, 0.f, 0.f), float3(12.f, 0.f, 0.f), path, &complete));
    CHECK(complete);
    const float length = PathLength(path);
    CHECK(length > 24.5f);   // (round the wall)
    CHECK(length < 32.f);    // (but through the crate's and the trigger's places)
    runtime.End();
    CHECK_FALSE(runtime.Navigation().Running());
}

// ---- N2: water, random points, and paths from game code ----

TEST_CASE("Navigation: water: walked under by default; a type with a Max Water Depth keeps out of deeper water")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));   // the floor, its top at y = 0
    // A pond over the middle: 2 m wide (x), 12 m long (z), its surface half a metre over the floor.
    NavWater pond;
    pond.level = 0.5f;
    pond.centre = float2(0.f, 0.f);
    pond.halfSize = float2(1.f, 6.f);
    std::vector<float3> path;
    bool complete = false;
    float3 at;

    // By default water doesn't stop anything: the ground under it is ground.
    NavWorld plain;
    plain.SetWater({ pond });
    BuildAll(plain, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    REQUIRE(plain.Ready());
    CHECK(plain.Mesh(0)->NearestPoint(float3(0.f, 0.f, 0.f), 0.3f, 1.f, at));
    REQUIRE(plain.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path, &complete));
    CHECK(complete);
    CHECK(PathLength(path) < 12.5f);   // (straight through)

    // A type that wades 20 cm at most: half a metre is too deep, and its path goes round.
    NavAgentType wader;
    wader.maxWaterDepth = 0.2f;
    NavWorld nav;
    nav.SetWater({ pond });
    BuildAll(nav, { wader }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    REQUIRE(nav.Ready());
    const NavMesh& mesh = *nav.Mesh(0);
    CHECK_FALSE(mesh.NearestPoint(float3(0.f, 0.f, 0.f), 0.3f, 1.f, at));   // (its middle: nothing to stand on)
    REQUIRE(mesh.NearestPoint(float3(5.f, 0.f, 0.f), 0.3f, 1.f, at));       // (beside it: the floor)
    REQUIRE(mesh.FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path, &complete));
    CHECK(complete);
    CHECK(PathLength(path) > 16.f);   // (round its end, 6 m off, not the 12 m straight through)
    for (const float3& p : path)
        CHECK_FALSE((std::abs(p.x) < 1.f && std::abs(p.z) < 6.f));

    // Water it can wade (10 cm deep): walked through.
    pond.level = 0.1f;
    NavWorld shallow;
    shallow.SetWater({ pond });
    BuildAll(shallow, { wader }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    REQUIRE(shallow.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path, &complete));
    CHECK(PathLength(path) < 12.5f);

    // A sea over everything, too deep for it: nothing walkable; one below the floor: all of it.
    NavWater sea;
    sea.everywhere = true;
    sea.level = 1.f;
    NavWorld drowned;
    drowned.SetWater({ sea });
    BuildAll(drowned, { wader }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    CHECK(drowned.Mesh(0)->PolygonCount() == 0);
    sea.level = -0.5f;
    NavWorld dry;
    dry.SetWater({ sea });
    BuildAll(dry, { wader }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    CHECK(dry.Mesh(0)->PolygonCount() > 0);

    // A rectangle turned on the ground covers along its own axes.
    NavWater turned;
    turned.centre = float2(10.f, 0.f);
    turned.axisX = float2(0.f, 1.f);   // (its width along the world's z)
    turned.halfSize = float2(5.f, 1.f);
    CHECK(turned.Covers(10.f, 4.f));
    CHECK_FALSE(turned.Covers(14.f, 0.f));
    CHECK(turned.Covers(10.9f, 0.f));
}

TEST_CASE("Navigation: a random point is within the radius, on ground that can be walked to")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    const NavMesh& mesh = *nav.Mesh(0);
    uint32_t state = 12345u;
    const auto random = [&state] {
        state = state * 1664525u + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    };
    float3 first(0.f), furthest(0.f);
    for (int i = 0; i < 50; ++i)
    {
        float3 point;
        REQUIRE(mesh.RandomPointNear(float3(2.f, 0.f, 1.f), 4.f, random, point));
        CHECK(length(float2(point.x - 2.f, point.z - 1.f)) <= 4.f + 1e-3f);
        CHECK(point.y == doctest::Approx(0.f).epsilon(0.1));
        if (i == 0)
            first = point;
        if (length(point - first) > length(furthest - first))
            furthest = point;
    }
    CHECK(length(furthest - first) > 2.f);   // (not the same point each time)
    float3 none;
    CHECK_FALSE(mesh.RandomPointNear(float3(100.f, 0.f, 100.f), 4.f, random, none));   // (nowhere near ground)
}

TEST_CASE("Navigation: game code's calls: a path round the scene's Water, the nearest point, a random one, whether it's ready")
{
    SceneWorld world;
    SceneDocument document{ world };
    GameRuntime runtime;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    auto prefab = [](const std::string& name, const std::vector<ComponentData>& components) {
        PrefabFileData file;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = name;
        root.components = components;
        file.entities.push_back(root);
        return file;
    };
    const Guid ground = Guid::Parse("9c000010a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid empty = Guid::Parse("9c000011a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData slab{ "Collider#9101" };
    slab.fields["size"] = vec(30.f, 1.f, 30.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    document.SetPrefab(ground, "Ground.prefab", prefab("Ground", { slab }));
    document.SetPrefab(empty, "Pond.prefab", prefab("Pond", {}));
    document.AddInstance(ground, float3(0.f));
    // A pond across the middle, half a metre deep: 2 m wide, 12 m long.
    const flecs::entity pond = document.AddInstance(empty, float3(0.f, 0.5f, 0.f));
    Water water;
    water.mode = Water::Mode::Plane;
    water.width = 2.f;
    water.length = 12.f;
    pond.set<Water>(water);
    world.UpdateTransforms();
    const std::vector<NavWater> waters = NavWatersOf(world);
    REQUIRE(waters.size() == 1);
    CHECK(waters[0].level == doctest::Approx(0.5f));
    CHECK_FALSE(waters[0].everywhere);
    CHECK(waters[0].halfSize.x == doctest::Approx(1.f));
    CHECK(waters[0].halfSize.y == doctest::Approx(6.f));

    // (A type that wades 20 cm: the pond, half a metre deep, is in its way.)
    NavAgentType wader;
    wader.maxWaterDepth = 0.2f;
    runtime.SetNavAgentTypes({ wader });
    runtime.Begin(document, world, nullptr);
    const detail::EngineApi* api = runtime.Api();
    CHECK(api->navState(api->engine, nullptr) == 0);        // (building)
    CHECK(api->navState(api->engine, "Dragon") == -1);      // (no such type)
    runtime.FinishNavigation();
    CHECK(api->navState(api->engine, nullptr) == 1);
    CHECK(api->navState(api->engine, "Humanoid") == 1);

    const float from[3] = { -6.f, 0.f, 0.f }, to[3] = { 6.f, 0.f, 0.f };
    float corners[64 * 3];
    int complete = 0;
    const uint32_t count = api->navFindPath(api->engine, nullptr, from, to, corners, 64, &complete);
    REQUIRE(count >= 3);    // (round the pond: at least one corner on the way)
    REQUIRE(count <= 64);
    CHECK(complete == 1);
    float length = 0.f;
    for (uint32_t i = 1; i < count; ++i)
        length += donut::math::length(float3(corners[i * 3] - corners[i * 3 - 3], corners[i * 3 + 1] - corners[i * 3 - 2], corners[i * 3 + 2] - corners[i * 3 - 1]));
    CHECK(length > 16.f);
    // Asked with room for fewer corners: how many there are, and no more written than fit.
    float two[2 * 3] = { 0.f };
    CHECK(api->navFindPath(api->engine, nullptr, from, to, two, 2, &complete) == count);
    // Off the ground altogether: no path.
    const float nowhere[3] = { 500.f, 0.f, 500.f };
    CHECK(api->navFindPath(api->engine, nullptr, nowhere, to, corners, 64, &complete) == 0);
    CHECK(api->navFindPath(api->engine, "Dragon", from, to, corners, 64, &complete) == 0);

    float found[3];
    const float above[3] = { 5.f, 1.f, 5.f };
    REQUIRE(api->navNearest(api->engine, nullptr, above, 2.f, found) == 1);
    CHECK(found[1] == doctest::Approx(0.f).epsilon(0.1));
    const float inPond[3] = { 0.f, 0.f, 0.f };
    CHECK(api->navNearest(api->engine, nullptr, inPond, 0.3f, found) == 0);
    REQUIRE(api->navRandomPoint(api->engine, nullptr, above, 3.f, 0x1234567ull, found) == 1);
    CHECK(donut::math::length(float2(found[0] - 5.f, found[2] - 5.f)) <= 3.001f);
    float again[3];
    REQUIRE(api->navRandomPoint(api->engine, nullptr, above, 3.f, 0x1234567ull, again) == 1);
    CHECK(again[0] == found[0]);    // (the same seed: the same point)
    CHECK(again[2] == found[2]);
    runtime.End();
    CHECK(api->navState(api->engine, nullptr) == -1);
}

// ---- N3: agents walking (NavCrowd) ----

namespace
{
    // Agents moved as the runtime moves them: told where each stands, updated, each moved by its velocity.
    void Walk(NavCrowd& crowd, std::vector<float3>& positions, const std::vector<int>& agents, float seconds, float step = 1.f / 60.f,
        const std::function<void()>& each = {})
    {
        for (float t = 0.f; t < seconds; t += step)
        {
            for (size_t i = 0; i < agents.size(); ++i)
                crowd.Sync(agents[i], positions[i]);
            crowd.Update(step);
            for (size_t i = 0; i < agents.size(); ++i)
                positions[i] += crowd.State(agents[i]).velocity * step;
            if (each)
                each();
        }
    }
}

TEST_CASE("Nav agents: one walks to its destination round a box, and arrives within its stopping distance")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    AddBox(world, float3(-1.f, 0.f, -4.f), float3(1.f, 2.f, 4.f));   // a box in the way
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    NavCrowd crowd;
    REQUIRE(crowd.Begin(*nav.Mesh(0)));
    NavCrowdSettings settings;
    settings.speed = 3.f;
    settings.stoppingDistance = 0.5f;
    std::vector<float3> at = { float3(-6.f, 0.f, 0.f) };
    const int agent = crowd.Add(at[0], settings);
    REQUIRE(agent >= 0);
    CHECK(crowd.Count() == 1);
    CHECK_FALSE(crowd.State(agent).hasDestination);
    CHECK_FALSE(crowd.State(agent).moving);

    const float3 goal(6.f, 0.f, 0.f);
    REQUIRE(crowd.SetDestination(agent, goal));
    CHECK(crowd.State(agent).hasDestination);
    float fastest = 0.f;
    bool throughBox = false;
    Walk(crowd, at, { agent }, 1.f, 1.f / 60.f, [&] { fastest = std::max(fastest, length(crowd.State(agent).velocity)); });
    CHECK(crowd.State(agent).moving);
    CHECK(crowd.State(agent).remaining > 8.f);   // (some of the 15 m or so round the box walked)
    CHECK(crowd.State(agent).remaining < 14.5f);
    std::vector<float3> corners;
    crowd.Path(agent, corners);
    CHECK(corners.size() >= 2);
    Walk(crowd, at, { agent }, 9.f, 1.f / 60.f, [&] {
        fastest = std::max(fastest, length(crowd.State(agent).velocity));
        throughBox = throughBox || (std::abs(at[0].x) < 1.f && std::abs(at[0].z) < 4.f);
    });
    const NavCrowdState there = crowd.State(agent);
    CHECK(there.arrived);
    CHECK_FALSE(there.hasDestination);
    CHECK_FALSE(there.blocked);
    CHECK_FALSE(there.moving);
    CHECK(length(float2(at[0].x - goal.x, at[0].z - goal.z)) <= 0.6f);
    CHECK(fastest <= 3.05f);     // (never over its speed)
    CHECK(fastest > 2.5f);       // (and it got up to it)
    CHECK_FALSE(throughBox);

    // Nowhere near ground: refused, and it stays where it is.
    CHECK_FALSE(crowd.SetDestination(agent, float3(200.f, 0.f, 200.f)));
    // Stop: no destination, not arrived.
    REQUIRE(crowd.SetDestination(agent, float3(-6.f, 0.f, 0.f)));
    crowd.Stop(agent);
    CHECK_FALSE(crowd.State(agent).hasDestination);
    CHECK_FALSE(crowd.State(agent).arrived);
    crowd.Remove(agent);
    CHECK(crowd.Count() == 0);
}

TEST_CASE("Nav agents: a destination that can't be reached: it goes as near as it can, and says it's blocked")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    // A wall right across, floor to well over head height: the far side can't be walked to.
    AddBox(world, float3(-0.5f, 0.f, -10.f), float3(0.5f, 3.f, 10.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 4.f, 10.f));
    NavCrowd crowd;
    REQUIRE(crowd.Begin(*nav.Mesh(0)));
    std::vector<float3> at = { float3(-6.f, 0.f, 0.f) };
    const int agent = crowd.Add(at[0], NavCrowdSettings{});
    REQUIRE(crowd.SetDestination(agent, float3(6.f, 0.f, 0.f)));
    Walk(crowd, at, { agent }, 8.f);
    CHECK(crowd.State(agent).blocked);
    CHECK(at[0].x < -0.5f);    // (still on its own side)
    CHECK(at[0].x > -3.f);     // (but up against the wall, as near as it gets)
}

TEST_CASE("Nav agents: one whose origin is at its middle, or added before there was ground, still walks")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    NavCrowd crowd;
    REQUIRE(crowd.Begin(*nav.Mesh(0)));
    // A metre above the floor (a capsule's middle): further than DetourCrowd itself looks.
    // And one off the map when added, which comes onto it later.
    std::vector<float3> at = { float3(-6.f, 1.f, 0.f), float3(-40.f, 0.f, 3.f) };
    const int high = crowd.Add(at[0], NavCrowdSettings{});
    const int late = crowd.Add(at[1], NavCrowdSettings{});
    REQUIRE(crowd.SetDestination(high, float3(6.f, 0.f, 0.f)));
    REQUIRE(crowd.SetDestination(late, float3(6.f, 0.f, 3.f)));   // (kept for when it has ground)
    CHECK(crowd.State(late).hasDestination);
    Walk(crowd, at, { high, late }, 1.f);
    CHECK(at[0].x > -5.f);
    CHECK(at[0].y == doctest::Approx(1.f));   // (moved along the ground: its height is its object's own)
    CHECK(at[1].x == doctest::Approx(-40.f));
    CHECK_FALSE(crowd.State(late).moving);
    at[1] = float3(-6.f, 0.f, 3.f);
    Walk(crowd, at, { high, late }, 6.f);
    CHECK(crowd.State(high).arrived);
    CHECK(crowd.State(late).arrived);
    CHECK(at[1].x > 5.f);
}

TEST_CASE("Navigation: a change in a box builds only the tiles it touches again, and paths follow")
{
    Triangles world;
    AddBox(world, float3(-40.f, -1.f, -10.f), float3(40.f, 0.f, 10.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-40.f, -1.f, -10.f), float3(40.f, 3.f, 10.f));
    REQUIRE(nav.Ready());
    const size_t all = nav.TilesTotal();
    REQUIRE(all > 8);
    std::vector<float3> path;
    REQUIRE(nav.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path));
    CHECK(PathLength(path) < 12.5f);

    // A wall put across the way: only the tiles under it (and their neighbours' margins) are to build.
    AddBox(world, float3(-0.5f, 0.f, -6.f), float3(0.5f, 2.f, 6.f));
    nav.Changed(float3(-0.5f, 0.f, -6.f), float3(0.5f, 2.f, 6.f));
    CHECK_FALSE(nav.Ready());
    CHECK(nav.TilesBuilt() < all);
    CHECK(nav.TilesBuilt() >= all - all / 2);
    // (Until they're built the old ground stands: the way is still straight.)
    REQUIRE(nav.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path));
    CHECK(PathLength(path) < 12.5f);
    nav.Finish(GatherAll(world));
    CHECK(nav.Ready());
    CHECK(nav.TilesBuilt() == all);
    REQUIRE(nav.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path));
    CHECK(PathLength(path) > 16.f);   // (round the wall's end)

    // Taken away again; and a change outside the area is nothing.
    world.resize(world.size() - 36);
    nav.Changed(float3(-0.5f, 0.f, -6.f), float3(0.5f, 2.f, 6.f));
    nav.Changed(float3(500.f, 0.f, 500.f), float3(501.f, 2.f, 501.f));
    nav.Finish(GatherAll(world));
    CHECK(nav.TilesBuilt() == all);
    REQUIRE(nav.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path));
    CHECK(PathLength(path) < 12.5f);
}

TEST_CASE("Navigation: a box changing every frame still gets its tiles built (a build behind)")
{
    Triangles world;
    AddBox(world, float3(-20.f, -1.f, -10.f), float3(20.f, 0.f, 10.f));
    NavWorld nav;
    nav.Begin({ NavAgentType{} }, float3(-20.f, -1.f, -10.f), float3(20.f, 3.f, 10.f), 1);
    nav.Finish(GatherAll(world));
    REQUIRE(nav.Ready());
    AddBox(world, float3(-0.5f, 0.f, -6.f), float3(0.5f, 2.f, 6.f));
    std::vector<float3> path;
    bool followed = false;
    for (int frame = 0; frame < 2000 && !followed; ++frame)
    {
        nav.Changed(float3(-0.5f, 0.f, -6.f), float3(0.5f, 2.f, 6.f));   // (as a collider moved by code does)
        nav.Update(float3(0.f), GatherAll(world), 1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        followed = nav.Mesh(0)->FindPath(float3(-6.f, 0.f, 0.f), float3(6.f, 0.f, 0.f), path) && PathLength(path) > 16.f;
    }
    CHECK(followed);
    CHECK_FALSE(nav.Ready());   // (still changing)
    nav.Finish(GatherAll(world));
    CHECK(nav.Ready());
}

TEST_CASE("Nav agents: they go round what stands in their way (a pack round a big block too), keep going when the ground is built again, and arrive at a thing on their destination")
{
    Triangles world;
    AddBox(world, float3(-14.f, -1.f, -14.f), float3(14.f, 0.f, 14.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-14.f, -1.f, -14.f), float3(14.f, 3.f, 14.f));
    NavCrowd crowd;
    REQUIRE(crowd.Begin(*nav.Mesh(0)));
    // `count` agents from the west walk east past the middle; how near the nearest came to `box` (its
    // sides, flat; 0: inside it), and how many arrived.
    auto walk = [&](const std::vector<NavObstacle>& obstacles, const NavObstacle& box, int count, float seconds, bool rebuild, float goalX = 9.f) {
        std::vector<float3> at;
        std::vector<int> agents;
        for (int i = 0; i < count; ++i)
        {
            at.push_back(float3(-9.f - float(i / 3), 0.f, 0.05f + float(i % 3) * 0.8f - (count > 1 ? 0.8f : 0.f)));
            agents.push_back(crowd.Add(at.back(), NavCrowdSettings{}));
            REQUIRE(crowd.SetDestination(agents.back(), float3(goalX, 0.f, 0.f)));
        }
        float closest = 100.f;
        int frame = 0;
        Walk(crowd, at, agents, seconds, 1.f / 60.f, [&] {
            crowd.SetObstacles(obstacles);
            for (const float3& p : at)
            {
                const float gapX = std::max({ box.min.x - p.x, 0.f, p.x - box.max.x }), gapZ = std::max({ box.min.z - p.z, 0.f, p.z - box.max.z });
                closest = std::min(closest, std::sqrt(gapX * gapX + gapZ * gapZ));
            }
            if (rebuild && ++frame == 60)
            {
                nav.Changed(float3(-14.f, -1.f, -14.f), float3(14.f, 1.f, 14.f));   // every tile, under their feet too
                nav.Finish(GatherAll(world));
            }
        });
        int arrived = 0;
        for (size_t i = 0; i < agents.size(); ++i)
        {
            // (Arrived, or standing with the others round the one spot they were all sent to.)
            arrived += crowd.State(agents[i]).arrived || length(float2(at[i].x - goalX, at[i].z)) < 1.5f ? 1 : 0;
            crowd.Remove(agents[i]);
        }
        crowd.SetObstacles({});
        return std::pair(closest, arrived);
    };
    const NavObstacle barrel{ float3(-0.6f, 0.f, -0.6f), float3(0.6f, 1.2f, 0.6f) };
    const auto [open, openArrived] = walk({}, barrel, 1, 9.f, false);
    CHECK(open == 0.f);            // (nothing there: straight through the middle)
    CHECK(openArrived == 1);
    const auto [round, roundArrived] = walk({ barrel }, barrel, 1, 10.f, false);
    CHECK(round > 0.3f);           // (its own radius clear of the barrel's sides)
    CHECK(roundArrived == 1);
    // A block six metres square, and seven of them in a pack (DetourCrowd's own avoidance sees an
    // agent's six nearest neighbours: with these, never the block): all round it, none through.
    const NavObstacle block{ float3(-3.f, 0.f, -3.f), float3(3.f, 1.f, 3.f) };
    const auto [pack, packArrived] = walk({ block }, block, 7, 22.f, false);
    CHECK(pack > 0.25f);
    CHECK(packArrived == 7);
    // Not in the way: one to step over, one overhead, one off the mesh.
    const NavObstacle plank{ float3(-0.6f, 0.f, -0.6f), float3(0.6f, 0.2f, 0.6f) };
    const NavObstacle lamp{ float3(-0.6f, 2.5f, -0.6f), float3(0.6f, 3.f, 0.6f) };
    const NavObstacle far{ float3(40.f, 0.f, 0.f), float3(41.f, 1.f, 1.f) };
    crowd.SetObstacles({ plank, lamp, far, barrel });
    CHECK(crowd.Obstacles() == 1);
    crowd.SetObstacles({});
    // The ground built again under it as it walks: it still gets there.
    const auto [again, againArrived] = walk({}, barrel, 1, 9.f, true);
    CHECK(againArrived == 1);
    // Something standing on its destination (the player it's after): not gone round; up against it is there.
    const NavObstacle target{ float3(8.7f, 0.f, -0.3f), float3(9.3f, 1.8f, 0.3f) };
    const auto [toIt, toItArrived] = walk({ target }, target, 1, 9.f, false);
    CHECK(toItArrived == 1);
    CHECK(toIt < 1.f);
}

TEST_CASE("Nav agents: two walking at each other pass without going through one another; a moving target keeps its path")
{
    Triangles world;
    AddBox(world, float3(-10.f, -1.f, -10.f), float3(10.f, 0.f, 10.f));
    NavWorld nav;
    BuildAll(nav, { NavAgentType{} }, world, float3(-10.f, -1.f, -10.f), float3(10.f, 3.f, 10.f));
    NavCrowd crowd;
    REQUIRE(crowd.Begin(*nav.Mesh(0)));
    std::vector<float3> at = { float3(-5.f, 0.f, 0.f), float3(5.f, 0.f, 0.05f) };
    const int a = crowd.Add(at[0], NavCrowdSettings{});
    const int b = crowd.Add(at[1], NavCrowdSettings{});
    REQUIRE(crowd.SetDestination(a, float3(5.f, 0.f, 0.f)));
    REQUIRE(crowd.SetDestination(b, float3(-5.f, 0.f, 0.f)));
    float closest = 100.f;
    Walk(crowd, at, { a, b }, 8.f, 1.f / 60.f, [&] { closest = std::min(closest, length(at[0] - at[1])); });
    CHECK(closest > 0.45f);     // (their radius is 0.3 each: no nearer than about touching)
    CHECK(crowd.State(a).arrived);
    CHECK(crowd.State(b).arrived);

    // With avoidance off they walk straight through each other.
    NavCrowdSettings through;
    through.avoidOthers = false;
    crowd.SetSettings(a, through);
    crowd.SetSettings(b, through);
    REQUIRE(crowd.SetDestination(a, float3(-5.f, 0.f, 0.f)));
    REQUIRE(crowd.SetDestination(b, float3(5.f, 0.f, 0.05f)));
    closest = 100.f;
    Walk(crowd, at, { a, b }, 8.f, 1.f / 60.f, [&] { closest = std::min(closest, length(at[0] - at[1])); });
    CHECK(closest < 0.3f);

    // A destination nudged a little (a target that barely moved) is taken without starting again:
    // it's still told true, and still going.
    REQUIRE(crowd.SetDestination(a, float3(5.f, 0.f, 0.f)));
    Walk(crowd, at, { a, b }, 0.5f);
    CHECK(crowd.SetDestination(a, float3(5.1f, 0.f, 0.f)));
    CHECK(crowd.State(a).hasDestination);
}

TEST_CASE("Nav agents: the Nav Agent component walks its Character to where game code says, round a wall; one without a Character too")
{
    SceneWorld world;
    SceneDocument document{ world };
    GameRuntime runtime;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    auto prefab = [](const std::string& name, const std::vector<ComponentData>& components) {
        PrefabFileData file;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = name;
        root.components = components;
        file.entities.push_back(root);
        return file;
    };
    const Guid ground = Guid::Parse("9c000020a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid wall = Guid::Parse("9c000021a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid walker = Guid::Parse("9c000022a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid ghost = Guid::Parse("9c000023a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData slab{ "Collider#9101" };
    slab.fields["size"] = vec(30.f, 1.f, 30.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    document.SetPrefab(ground, "Ground.prefab", prefab("Ground", { slab }));
    ComponentData block{ "Collider#9102" };
    block.fields["size"] = vec(2.f, 2.f, 12.f);
    block.fields["offset"] = vec(0.f, 1.f, 0.f);
    document.SetPrefab(wall, "Wall.prefab", prefab("Wall", { block }));
    ComponentData agent{ "NavAgent#9201" };
    agent.fields["speed"] = 4.f;
    document.SetPrefab(walker, "Walker.prefab", prefab("Walker", { ComponentData{ "Character#9200" }, agent }));
    document.SetPrefab(ghost, "Ghost.prefab", prefab("Ghost", { agent }));
    const flecs::entity floor = document.AddInstance(ground, float3(0.f));
    document.AddInstance(wall, float3(0.f));   // a wall across the middle (z -6 to 6)
    const flecs::entity enemy = document.AddInstance(walker, float3(-8.f, 0.f, 0.f));
    const flecs::entity spirit = document.AddInstance(ghost, float3(-8.f, 0.f, 3.f));
    world.UpdateTransforms();
    runtime.Begin(document, world, nullptr);
    runtime.FinishNavigation();
    const detail::EngineApi* api = runtime.Api();
    REQUIRE(api->version == detail::kApiVersion);

    // Before it's told anything: it has a Nav Agent, and nowhere to go.
    float velocity[3];
    float remaining = -1.f;
    uint32_t flags = 99u;
    REQUIRE(api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags) == 1);
    CHECK(flags == 0u);
    // Told where to go before its first frame: taken, and it has a destination at once.
    const float goal[3] = { 8.f, 0.f, 0.f };
    REQUIRE(api->navAgentSetDestination(api->engine, enemy.id(), goal) == 1);
    REQUIRE(api->navAgentSetDestination(api->engine, spirit.id(), goal) == 1);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 1u) != 0u);

    PlayInput input;
    bool throughWall = false;
    float fastest = 0.f;
    for (int frame = 0; frame < 60; ++frame)
        runtime.Tick(1.f / 60.f, input);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 5u) == 5u);              // (a destination, and moving)
    CHECK(remaining > 10.f);
    {
        std::vector<std::vector<float3>> paths;
        runtime.NavAgentPaths(paths);
        CHECK(paths.size() == 2);
    }
    for (int frame = 0; frame < 9 * 60; ++frame)
    {
        runtime.Tick(1.f / 60.f, input);
        const float3 at = document.WorldOf(enemy).m_translation;
        throughWall = throughWall || (std::abs(at.x) < 1.f && std::abs(at.z) < 6.f);
        api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
        fastest = std::max(fastest, std::sqrt(velocity[0] * velocity[0] + velocity[2] * velocity[2]));
    }
    const float3 enemyAt = document.WorldOf(enemy).m_translation;
    CHECK(length(float2(enemyAt.x - 8.f, enemyAt.z)) < 0.8f);
    CHECK(std::abs(enemyAt.y) < 0.1f);      // (on the ground: its Character kept it there)
    CHECK_FALSE(throughWall);
    CHECK(fastest > 3.f);
    CHECK(fastest <= 4.05f);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 2u) != 0u);              // (arrived)
    CHECK((flags & 1u) == 0u);
    CHECK((flags & 8u) == 0u);
    // The one without a Character was put along the mesh, and got there too (off to the side: they kept apart).
    const float3 spiritAt = document.WorldOf(spirit).m_translation;
    CHECK(length(float2(spiritAt.x - 8.f, spiritAt.z)) < 1.6f);
    CHECK(length(spiritAt - enemyAt) > 0.4f);
    // It turned to face the way it walked: not its starting way (+Z) any more.
    {
        Transform placed;
        decomposeAffine(document.WorldOf(enemy), &placed.position, &placed.rotation, &placed.scale);
        const float3 front = applyQuat(placed.rotation, float3(0.f, 0.f, 1.f));
        CHECK(std::abs(front.y) < 0.01f);
        CHECK(front.x > 0.f);   // (it came in from the west)
    }

    // Stop: no destination, not arrived. An object without a Nav Agent: nothing.
    api->navAgentSetDestination(api->engine, enemy.id(), std::array<float, 3>{ -8.f, 0.f, 0.f }.data());
    api->navAgentStop(api->engine, enemy.id());
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 3u) == 0u);
    CHECK(api->navAgentSetDestination(api->engine, floor.id(), goal) == 0);
    CHECK(api->navAgentState(api->engine, floor.id(), velocity, &remaining, &flags) == 0);
    runtime.End();
}

TEST_CASE("Nav agents: while playing, a wall taken away opens the way, and a crate in the way is walked round")
{
    SceneWorld world;
    SceneDocument document{ world };
    GameRuntime runtime;
    auto vec = [](float x, float y, float z) {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    };
    auto prefab = [](const std::string& name, const std::vector<ComponentData>& components) {
        PrefabFileData file;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = name;
        root.components = components;
        file.entities.push_back(root);
        return file;
    };
    const Guid ground = Guid::Parse("9c000030a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid wall = Guid::Parse("9c000031a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid walker = Guid::Parse("9c000032a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid crate = Guid::Parse("9c000033a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData slab{ "Collider#9101" };
    slab.fields["size"] = vec(40.f, 1.f, 40.f);
    slab.fields["offset"] = vec(0.f, -0.5f, 0.f);
    document.SetPrefab(ground, "Ground.prefab", prefab("Ground", { slab }));
    ComponentData block{ "Collider#9102" };
    block.fields["size"] = vec(1.f, 2.f, 40.f);   // right across: no way round
    block.fields["offset"] = vec(0.f, 1.f, 0.f);
    document.SetPrefab(wall, "Wall.prefab", prefab("Wall", { block }));
    document.SetPrefab(walker, "Walker.prefab", prefab("Walker", { ComponentData{ "Character#9200" }, ComponentData{ "NavAgent#9201" } }));
    ComponentData box{ "Collider#9103" };
    box.fields["size"] = vec(1.2f, 1.2f, 1.2f);
    box.fields["offset"] = vec(0.f, 0.6f, 0.f);
    ComponentData heavy{ "Rigidbody#9104" };
    heavy.fields["mass"] = 5000.f;
    document.SetPrefab(crate, "Crate.prefab", prefab("Crate", { box, heavy }));
    document.AddInstance(ground, float3(0.f));
    const flecs::entity barrier = document.AddInstance(wall, float3(0.f));
    const flecs::entity enemy = document.AddInstance(walker, float3(-8.f, 0.f, 0.f));
    const flecs::entity crateAt = document.AddInstance(crate, float3(4.f, 0.f, 0.f));
    world.UpdateTransforms();
    runtime.Begin(document, world, nullptr);
    runtime.FinishNavigation();
    const detail::EngineApi* api = runtime.Api();
    PlayInput input;
    float velocity[3];
    float remaining = 0.f;
    uint32_t flags = 0u;
    const float goal[3] = { 8.f, 0.f, 0.f };
    REQUIRE(api->navAgentSetDestination(api->engine, enemy.id(), goal) == 1);
    for (int frame = 0; frame < 4 * 60; ++frame)
        runtime.Tick(1.f / 60.f, input);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 8u) != 0u);                                   // (blocked: as near as it gets)
    CHECK(document.WorldOf(enemy).m_translation.x < -0.5f);

    // The wall switched off: the ground under it is built again, and the way is open.
    barrier.disable();
    runtime.Tick(1.f / 60.f, input);
    CHECK(api->navState(api->engine, nullptr) == 0);
    runtime.FinishNavigation();
    runtime.Tick(1.f / 60.f, input);
    CHECK(api->navState(api->engine, nullptr) == 1);
    REQUIRE(api->navAgentSetDestination(api->engine, enemy.id(), goal) == 1);
    float closest = 100.f;
    for (int frame = 0; frame < 8 * 60; ++frame)
    {
        runtime.Tick(1.f / 60.f, input);
        const float3 at = document.WorldOf(enemy).m_translation, box = document.WorldOf(crateAt).m_translation;
        closest = std::min(closest, length(float2(at.x - box.x, at.z - box.z)));
    }
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 2u) != 0u);                                   // (arrived, past where the wall was)
    CHECK((flags & 8u) == 0u);
    CHECK(document.WorldOf(enemy).m_translation.x > 7.f);
    // Round the crate on its straight way, not up against it and pushing: its 0.6 and most of its own 0.3.
    CHECK(closest > 0.8f);
    CHECK(std::abs(document.WorldOf(crateAt).m_translation.x - 4.f) < 0.1f);

    // The wall back (switched on), then moved along itself: shut, then open at its end.
    barrier.enable();
    runtime.Tick(1.f / 60.f, input);
    runtime.FinishNavigation();
    const float back[3] = { -8.f, 0.f, -15.f };
    REQUIRE(api->navAgentSetDestination(api->engine, enemy.id(), back) == 1);
    for (int frame = 0; frame < 6 * 60; ++frame)
        runtime.Tick(1.f / 60.f, input);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 8u) != 0u);
    CHECK(document.WorldOf(enemy).m_translation.x > 0.5f);
    Transform moved = barrier.get<Transform>();
    moved.position = float3(0.f, 0.f, 30.f);   // (it reached z -20 to 20: now 10 to 50)
    world.SetTransform(barrier, moved);
    world.UpdateTransforms();
    runtime.Tick(1.f / 60.f, input);
    CHECK(api->navState(api->engine, nullptr) == 0);
    runtime.FinishNavigation();
    REQUIRE(api->navAgentSetDestination(api->engine, enemy.id(), back) == 1);
    for (int frame = 0; frame < 10 * 60; ++frame)
        runtime.Tick(1.f / 60.f, input);
    api->navAgentState(api->engine, enemy.id(), velocity, &remaining, &flags);
    CHECK((flags & 2u) != 0u);
    CHECK((flags & 8u) == 0u);
    CHECK(document.WorldOf(enemy).m_translation.x < -7.f);
    runtime.End();
}

