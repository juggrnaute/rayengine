// RayEngine - physics while playing (docs/plans/physics.md, PH1): Colliders and Rigidbodies made into
// Jolt bodies at Play, stepped at 60 Hz whatever the frame rate, moving objects written back, and
// everything put back on Stop.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "physics/ColliderShape.h"
#include "physics/PhysicsWorld.h"
#include "play/GameRuntime.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/ValueComponents.h"

using namespace ray;
using namespace donut::math;

namespace
{
    const Guid kGround = Guid::Parse("9b000000a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kCrate = Guid::Parse("9b000001a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kBall = Guid::Parse("9b000002a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kLift = Guid::Parse("9b000003a1b24c3d8e9f0a1b2c3d4e5f").value();

    Json::Value Vec(float x, float y, float z)
    {
        Json::Value v(Json::arrayValue);
        v.append(x);
        v.append(y);
        v.append(z);
        return v;
    }

    PrefabFileData Prefab(const std::string& name, const std::vector<ComponentData>& components)
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "c0ffee00";
        root.name = name;
        root.components = components;
        prefab.entities.push_back(root);
        return prefab;
    }

    struct World
    {
        SceneWorld world;
        SceneDocument document{ world };
        GameRuntime runtime;
        World()
        {
            // A 20 x 1 x 20 m slab with its top at y = 0; a 1 m crate; a ball (radius 0.5) that bounces.
            ComponentData ground{ "Collider#9001" };
            ground.fields["size"] = Vec(20.f, 1.f, 20.f);
            ground.fields["offset"] = Vec(0.f, -0.5f, 0.f);
            document.SetPrefab(kGround, "Ground.prefab", Prefab("Ground", { ground }));
            document.SetPrefab(kCrate, "Crate.prefab", Prefab("Crate", { ComponentData{ "Collider#9002" }, ComponentData{ "Rigidbody#9003" } }));
            ComponentData ball{ "Collider#9004" };
            ball.fields["shape"] = "Sphere";
            ComponentData bouncy{ "Rigidbody#9005" };
            bouncy.fields["bounciness"] = 0.8;
            document.SetPrefab(kBall, "Ball.prefab", Prefab("Ball", { ball, bouncy }));
            ComponentData lift{ "Rigidbody#9006" };
            lift.fields["motion"] = "Moved By Code";
            ComponentData liftShape{ "Collider#9007" };
            liftShape.fields["size"] = Vec(4.f, 0.2f, 4.f);
            document.SetPrefab(kLift, "Lift.prefab", Prefab("Lift", { liftShape, lift }));
            document.AddInstance(kGround, float3(0.f));
        }
        void Play(float seconds, float frame)
        {
            world.UpdateTransforms();
            runtime.Begin(document, world, nullptr);
            for (float t = 0.f; t < seconds; t += frame)
            {
                runtime.Tick(frame, PlayInput{});
                world.UpdateTransforms();   // (as the renderer does each frame)
            }
        }
    };
}

TEST_CASE("Physics: Collider and Rigidbody are value components with the plan's fields")
{
    const ValueType* collider = FindValueType("Collider");
    const ValueType* rigidbody = FindValueType("Rigidbody");
    REQUIRE(collider);
    REQUIRE(rigidbody);
    CHECK(std::string(rigidbody->label) == "Rigidbody");   // (2026-10-20: as everyone calls it)
    CHECK(FindValueField(*collider, "shape"));
    CHECK(FindValueField(*collider, "trigger"));
    CHECK(FindValueField(*rigidbody, "motion"));
    CHECK(ChoiceNames(*FindValueField(*rigidbody, "motion")) == std::vector<std::string>{ "Moving", "Moved By Code" });
}

TEST_CASE("Physics: a crate falls onto the ground and rests on it; Stop puts it back")
{
    World w;
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 5.f, 0.f));
    const std::string before = FormatSceneFile(w.document.SaveScene());
    w.Play(3.f, 1.f / 60.f);
    const PhysicsWorld::Stats& stats = w.runtime.Physics().LastStats();
    CHECK(stats.bodies == 2);
    CHECK(stats.moving == 1);
    // Resting on the ground: its centre half a metre above the top.
    CHECK(crate.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(std::abs(crate.get<Transform>().position.x) < 0.01f);
    w.runtime.End();
    CHECK(crate.get<Transform>().position.y == 5.f);
    CHECK(FormatSceneFile(w.document.SaveScene()) == before);
}

TEST_CASE("Physics: 60 steps a second, whatever the frame rate")
{
    // Half a second of falling from 20 m: the same height at 30 and at 144 frames a second (the
    // steps are the same; only the smoothing in between differs, by less than a step's fall).
    float heights[2] = {};
    const float frames[2] = { 1.f / 30.f, 1.f / 144.f };
    for (int i = 0; i < 2; ++i)
    {
        World w;
        const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 20.f, 0.f));
        w.Play(0.5f, frames[i]);
        heights[i] = crate.get<Transform>().position.y;
        w.runtime.End();
    }
    // Free fall for half a second: about 1.2 m (g t^2 / 2, less a little damping).
    CHECK(20.f - heights[0] == doctest::Approx(1.2f).epsilon(0.15));
    CHECK(heights[0] == doctest::Approx(heights[1]).epsilon(0.01));
}

TEST_CASE("Physics: a bouncy ball bounces; a trigger lets things through")
{
    World w;
    const flecs::entity ball = w.document.AddInstance(kBall, float3(0.f, 3.f, 0.f));
    // Fall time from 3 m to touching (2.5 m): about 0.71 s; after a second it's on its way back up.
    w.Play(1.f, 1.f / 60.f);
    CHECK(ball.get<Transform>().position.y > 0.6f);
    w.runtime.End();

    // The ground made a trigger: the crate falls through it.
    ComponentData ground{ "Collider#9001" };
    ground.fields["size"] = Vec(20.f, 1.f, 20.f);
    ground.fields["offset"] = Vec(0.f, -0.5f, 0.f);
    ground.fields["trigger"] = true;
    w.document.SetPrefab(kGround, "Ground.prefab", Prefab("Ground", { ground }));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(3.f, 2.f, 0.f));
    w.Play(1.f, 1.f / 60.f);
    CHECK(crate.get<Transform>().position.y < -1.f);
    w.runtime.End();
}

TEST_CASE("Physics: a body Moved By Code carries what's on it; switched-off objects don't collide")
{
    World w;
    const flecs::entity lift = w.document.AddInstance(kLift, float3(0.f, 1.f, 0.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 1.7f, 0.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    // The lift rises 1 m a second for two seconds (as a system would move it); the crate rides on it.
    for (int i = 0; i < 120; ++i)
    {
        Transform t = lift.get<Transform>();
        t.position.y = 1.f + float(i) / 60.f;
        w.world.SetTransform(lift, t);
        w.runtime.Tick(1.f / 60.f, PlayInput{});
        w.world.UpdateTransforms();
    }
    CHECK(crate.get<Transform>().position.y > 2.4f);   // (on the lift's top: 1 + 2 + 0.1 + 0.5, give or take)
    w.runtime.End();

    // A crate switched off has no body: one above it falls through where it would be.
    const flecs::entity off = w.document.AddInstance(kCrate, float3(5.f, 0.5f, 0.f));
    w.document.SetActive(off, false);
    const flecs::entity falling = w.document.AddInstance(kCrate, float3(5.f, 3.f, 0.f));
    w.Play(2.f, 1.f / 60.f);
    CHECK(falling.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(w.runtime.Physics().LastStats().bodies == 4);   // ground, lift, crate, falling (not the one off)
    w.runtime.End();
}

TEST_CASE("Physics: a Collider alone moved by the code goes where it's put (and what rested on it falls)")
{
    World w;
    const Guid shelfGuid = Guid::Parse("9b000004a1b24c3d8e9f0a1b2c3d4e5f").value();
    ComponentData shelfShape{ "Collider#9008" };
    shelfShape.fields["size"] = Vec(2.f, 0.2f, 2.f);
    w.document.SetPrefab(shelfGuid, "Shelf.prefab", Prefab("Shelf", { shelfShape }));
    const flecs::entity shelf = w.document.AddInstance(shelfGuid, float3(0.f, 2.f, 0.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 2.7f, 0.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            w.runtime.Tick(1.f / 60.f, PlayInput{});
            w.world.UpdateTransforms();
        }
    };
    run(60);
    CHECK(crate.get<Transform>().position.y == doctest::Approx(2.6f).epsilon(0.02));   // resting on the shelf
    // The code moves the shelf away: the crate, no longer held up, falls to the ground.
    Transform t = shelf.get<Transform>();
    t.position.x = 10.f;
    w.world.SetTransform(shelf, t);
    w.world.UpdateTransforms();
    run(120);
    CHECK(crate.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.05));
    w.runtime.End();

    // Moving it every frame: fine, with advice for the Console (once).
    PhysicsWorld physics;
    w.world.UpdateTransforms();
    physics.Begin(w.world);
    size_t advice = 0;
    for (int i = 0; i < 40; ++i)
    {
        t.position.z += 0.01f;
        w.world.SetTransform(shelf, t);
        w.world.UpdateTransforms();
        physics.Update(1.f / 60.f);
        advice += physics.TakeWarnings().size();
    }
    CHECK(advice == 1);
    physics.End();
}

TEST_CASE("Physics: a Collider's shape at an object's scale (what's simulated and what's drawn)")
{
    Collider box;
    box.size = float3(1.f, 2.f, 3.f);
    box.offset = float3(0.5f, 0.5f, 0.5f);
    const ColliderShape b = ShapeOf(box, float3(2.f, 1.f, -1.f));
    CHECK(b.kind == ColliderShape::Kind::Box);
    CHECK(all(b.halfExtents == float3(1.f, 1.f, 1.5f)));
    CHECK(all(b.centre == float3(1.f, 0.5f, -0.5f)));   // (the offset scales with the object, mirrored too)

    Collider sphere;
    sphere.shape = Collider::Shape::Sphere;
    sphere.radius = 0.5f;
    CHECK(ShapeOf(sphere, float3(1.f, 3.f, 2.f)).radius == 1.5f);   // the largest scale

    Collider capsule;
    capsule.shape = Collider::Shape::Capsule;
    capsule.radius = 0.4f;
    capsule.height = 2.f;
    const ColliderShape c = ShapeOf(capsule, float3(1.f));
    CHECK(c.kind == ColliderShape::Kind::Capsule);
    CHECK(c.halfCylinder == doctest::Approx(0.6f));
    capsule.height = 0.7f;   // no taller than wide: a sphere
    CHECK(ShapeOf(capsule, float3(1.f)).kind == ColliderShape::Kind::Sphere);

    // Mesh: its triangles when fixed; Convex: its outer hull always.
    Collider mesh;
    mesh.shape = Collider::Shape::Mesh;
    CHECK(ShapeOf(mesh, float3(1.f)).kind == ColliderShape::Kind::Mesh);
    CHECK_FALSE(ShapeOf(mesh, float3(1.f)).hull);
    Collider convex;
    convex.shape = Collider::Shape::Convex;
    CHECK(ShapeOf(convex, float3(2.f)).kind == ColliderShape::Kind::Mesh);
    CHECK(ShapeOf(convex, float3(2.f)).hull);
    CHECK(all(ShapeOf(convex, float3(2.f)).scale == float3(2.f)));
}

namespace
{
    const Guid kQuadMesh = Guid::Parse("9b0000aaa1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kCubeMesh = Guid::Parse("9b0000aba1b24c3d8e9f0a1b2c3d4e5f").value();

    // Meshes as the Viewer hands them over: a 20 m square floor at y = 0 (two triangles), and a
    // 1 m cube around its centre (8 corners, 12 triangles).
    PhysicsSources TestSources(int& meshReads)
    {
        PhysicsSources sources;
        sources.mesh = [&meshReads](const Guid& guid, std::vector<float3>& positions, std::vector<uint32_t>& indices) {
            ++meshReads;
            if (guid == kQuadMesh)
            {
                positions = { float3(-10.f, 0.f, -10.f), float3(10.f, 0.f, -10.f), float3(10.f, 0.f, 10.f), float3(-10.f, 0.f, 10.f) };
                indices = { 0, 2, 1, 0, 3, 2 };
                return true;
            }
            if (guid == kCubeMesh)
            {
                for (int i = 0; i < 8; ++i)
                    positions.push_back(float3((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f));
                indices = { 0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3 };
                return true;
            }
            return false;
        };
        return sources;
    }

    ComponentData MeshOf(const Guid& mesh, const char* id)
    {
        ComponentData staticMesh{ id };
        staticMesh.fields["mesh"] = mesh.ToString();
        return staticMesh;
    }
}

TEST_CASE("Physics: Mesh colliders: a mesh floor holds a crate; a moving mesh collides as its hull; no mesh, no body")
{
    World w;
    int meshReads = 0;
    w.runtime.SetPhysicsSources(TestSources(meshReads));
    ComponentData meshShape{ "Collider#9010" };
    meshShape.fields["shape"] = "Mesh";
    const Guid floorGuid = Guid::Parse("9b000010a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(floorGuid, "MeshFloor.prefab", Prefab("MeshFloor", { MeshOf(kQuadMesh, "StaticMesh#9011"), meshShape }));
    const Guid boxGuid = Guid::Parse("9b000011a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(boxGuid, "MeshBox.prefab",
        Prefab("MeshBox", { MeshOf(kCubeMesh, "StaticMesh#9012"), meshShape, ComponentData{ "Rigidbody#9013" } }));
    const Guid noMeshGuid = Guid::Parse("9b000012a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(noMeshGuid, "NoMesh.prefab", Prefab("NoMesh", { meshShape }));

    // A mesh floor 5 m up (two instances share one mesh shape), over the slab's corner.
    w.document.AddInstance(floorGuid, float3(30.f, 5.f, 0.f));
    w.document.AddInstance(floorGuid, float3(60.f, 5.f, 0.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(30.f, 7.f, 0.f));
    // A cube mesh on a Rigidbody: falls and rests on the slab, half a metre up (it's centred).
    const flecs::entity box = w.document.AddInstance(boxGuid, float3(2.f, 3.f, 0.f));
    w.document.AddInstance(noMeshGuid, float3(0.f));
    w.Play(2.f, 1.f / 60.f);
    CHECK(crate.get<Transform>().position.y == doctest::Approx(5.5f).epsilon(0.01));
    CHECK(box.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.03));
    CHECK(meshReads == 2);   // each mesh read once, whatever the instances
    w.runtime.End();
}

TEST_CASE("Physics: a Terrain's ground is solid")
{
    World w;
    // A 32 m terrain sloping up along X, a tenth of a metre a metre.
    std::vector<float> heights(33 * 33);
    for (int z = 0; z < 33; ++z)
        for (int x = 0; x < 33; ++x)
            heights[size_t(z * 33 + x)] = 0.1f * float(x);
    PhysicsSources sources;
    sources.terrain = [&](flecs::entity_t, PhysicsSources::TerrainHeights& out) {
        out.heights = heights.data();
        out.resolution = 33;
        out.width = 32.f;
        out.length = 32.f;
        return true;
    };
    w.runtime.SetPhysicsSources(std::move(sources));
    const Guid terrainGuid = Guid::Parse("9b000013a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(terrainGuid, "Land.prefab", Prefab("Land", { ComponentData{ "Terrain#9014" } }));
    w.document.AddInstance(terrainGuid, float3(100.f, 0.f, 100.f));
    // A crate over x = 16 of the terrain (ground 1.6 m up): it comes to rest on the slope there,
    // give or take a slide.
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(116.f, 6.f, 116.f));
    w.Play(2.f, 1.f / 60.f);
    const float3 p = crate.get<Transform>().position;
    CHECK(p.y > 1.4f);
    CHECK(p.y < 2.4f);
    CHECK(p.y == doctest::Approx(0.1f * (p.x - 100.f) + 0.5f).epsilon(0.08));
    w.runtime.End();
}

TEST_CASE("Physics: a Terrain's trees are solid where a tree type's prefab has a Collider (all of them, not only near the camera)")
{
    World w;
    // A flat 32 m terrain at (100, 0, 100); two trees with a 1 x 3 x 1 m box collider each (pivot at
    // its foot, Offset half its height), one at twice the size; and a trigger, left out.
    std::vector<float> heights(33 * 33, 0.f);
    PhysicsSources sources;
    sources.terrain = [&](flecs::entity_t, PhysicsSources::TerrainHeights& out) {
        out.heights = heights.data();
        out.resolution = 33;
        out.width = 32.f;
        out.length = 32.f;
        return true;
    };
    int asked = 0;
    sources.trees = [&](flecs::entity_t, std::vector<PhysicsSources::TreeCollider>& out) {
        ++asked;
        PhysicsSources::TreeCollider tree;
        tree.collider.size = float3(1.f, 3.f, 1.f);
        tree.collider.offset = float3(0.f, 1.5f, 0.f);
        tree.position = float3(8.f, 0.f, 8.f);
        out.push_back(tree);
        tree.position = float3(24.f, 0.f, 8.f);
        tree.scale = float3(2.f);
        out.push_back(tree);
        tree.position = float3(8.f, 0.f, 24.f);
        tree.collider.trigger = true;
        out.push_back(tree);
    };
    w.runtime.SetPhysicsSources(std::move(sources));
    const Guid terrainGuid = Guid::Parse("9b000014a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(terrainGuid, "Land.prefab", Prefab("Land", { ComponentData{ "Terrain#9015" } }));
    w.document.AddInstance(terrainGuid, float3(100.f, 0.f, 100.f));
    // A crate dropped on each tree rests on its top (3 m, and 6 m for the big one); one over the
    // trigger falls through to the ground.
    const flecs::entity onSmall = w.document.AddInstance(kCrate, float3(108.f, 8.f, 108.f));
    const flecs::entity onBig = w.document.AddInstance(kCrate, float3(124.f, 10.f, 108.f));
    const flecs::entity onTrigger = w.document.AddInstance(kCrate, float3(108.f, 8.f, 124.f));
    w.Play(2.f, 1.f / 60.f);
    CHECK(onSmall.get<Transform>().position.y == doctest::Approx(3.5f).epsilon(0.02));
    CHECK(onBig.get<Transform>().position.y == doctest::Approx(6.5f).epsilon(0.02));
    CHECK(onTrigger.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(asked == 1);
    CHECK(w.runtime.Physics().LastStats().treeColliders == 2);
    w.runtime.End();
}

TEST_CASE("Physics: a Collider's own Collision Mesh is used instead of the Static Mesh")
{
    World w;
    int meshReads = 0;
    w.runtime.SetPhysicsSources(TestSources(meshReads));
    // Drawn as a cube, colliding as the quad (a flat floor at its pivot): a crate rests at the
    // quad's height, not on the cube's top.
    ComponentData meshShape{ "Collider#9016" };
    meshShape.fields["shape"] = "Mesh";
    meshShape.fields["mesh"] = kQuadMesh.ToString();
    const Guid guid = Guid::Parse("9b000015a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(guid, "Simple.prefab", Prefab("Simple", { MeshOf(kCubeMesh, "StaticMesh#9017"), meshShape }));
    const flecs::entity floor = w.document.AddInstance(guid, float3(30.f, 5.f, 0.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(30.f, 7.f, 0.f));
    CHECK(floor.get<Collider>().mesh == kQuadMesh);
    CHECK(CollisionMeshOf(floor.get<Collider>(), floor.try_get<MeshAsset>()) == kQuadMesh);
    Collider none;
    MeshAsset drawn;
    drawn.mesh = kCubeMesh;
    CHECK(CollisionMeshOf(none, &drawn) == kCubeMesh);
    CHECK(CollisionMeshOf(none, nullptr).IsNull());
    w.Play(2.f, 1.f / 60.f);
    CHECK(crate.get<Transform>().position.y == doctest::Approx(5.5f).epsilon(0.01));
    CHECK(meshReads == 1);   // (the quad only)
    w.runtime.End();
}

TEST_CASE("Physics: a prefab's Colliders and where they sit (a tree type's, for its trees)")
{
    World w;
    // A tree: a trunk part 2 m up, twice the size, with a capsule; a switched-off branch with a box;
    // a mesh part whose Mesh collider takes its Static Mesh.
    PrefabFileData tree = Prefab("Tree", {});
    PrefabEntityData trunk;
    trunk.id = "c0ffee01";
    trunk.name = "Trunk";
    trunk.parent = "c0ffee00";
    trunk.position = float3(0.f, 2.f, 0.f);
    trunk.scale = float3(2.f);
    ComponentData capsule{ "Collider#9020" };
    capsule.fields["shape"] = "Capsule";
    trunk.components = { capsule };
    PrefabEntityData branch = trunk;
    branch.id = "c0ffee02";
    branch.name = "Branch";
    branch.active = false;
    branch.components = { ComponentData{ "Collider#9021" } };
    PrefabEntityData rock = trunk;
    rock.id = "c0ffee03";
    rock.name = "Root";
    rock.position = float3(1.f, 0.f, 0.f);
    rock.scale = float3(1.f);
    ComponentData meshShape{ "Collider#9022" };
    meshShape.fields["shape"] = "Mesh";
    rock.components = { MeshOf(kCubeMesh, "StaticMesh#9023"), meshShape };
    tree.entities.push_back(trunk);
    tree.entities.push_back(branch);
    tree.entities.push_back(rock);
    const Guid guid = Guid::Parse("9b000016a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(guid, "Tree.prefab", tree);
    const std::vector<SceneDocument::PrefabColliderPart> parts = w.document.PrefabColliders(guid);
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].collider.shape == Collider::Shape::Capsule);
    CHECK(parts[0].local.position.y == doctest::Approx(2.f));
    CHECK(parts[0].local.scale.x == doctest::Approx(2.f));
    CHECK(parts[0].mesh.IsNull());
    CHECK(parts[1].collider.shape == Collider::Shape::Mesh);
    CHECK(parts[1].mesh == kCubeMesh);
    CHECK(parts[1].local.position.x == doctest::Approx(1.f));
    CHECK(w.document.PrefabColliders(Guid::Parse("9b0000ffa1b24c3d8e9f0a1b2c3d4e5f").value()).empty());
}

TEST_CASE("Physics for the code (PH4): what a ray hits")
{
    World w;
    // A trigger box over the slab, and a crate on the slab's far side.
    ComponentData trigger{ "Collider#9030" };
    trigger.fields["trigger"] = true;
    trigger.fields["size"] = Vec(4.f, 4.f, 4.f);
    const Guid triggerGuid = Guid::Parse("9b000020a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(triggerGuid, "Zone.prefab", Prefab("Zone", { trigger }));
    const flecs::entity zone = w.document.AddInstance(triggerGuid, float3(0.f, 3.f, 0.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(5.f, 0.5f, 0.f));
    flecs::entity ground;
    w.world.World().each([&](flecs::entity e, const Collider& c) {
        if (c.size.x == 20.f)
            ground = e;
    });
    w.Play(0.1f, 1.f / 60.f);
    const PhysicsWorld& physics = w.runtime.Physics();
    PhysicsWorld::RayHit hit;
    // Straight down through the trigger: the ground's top, facing up.
    REQUIRE(physics.Raycast(float3(0.f, 10.f, 0.f), float3(0.f, -3.f, 0.f), 100.f, hit));
    CHECK(hit.object == ground.id());
    CHECK(hit.point.y == doctest::Approx(0.f).epsilon(0.01));
    CHECK(hit.normal.y == doctest::Approx(1.f).epsilon(0.01));
    CHECK(hit.distance == doctest::Approx(10.f).epsilon(0.01));
    CHECK(hit.object != zone.id());
    // Sideways at the crate's height: its near face, 4.5 m along.
    REQUIRE(physics.Raycast(float3(0.f, 0.5f, 0.f), float3(1.f, 0.f, 0.f), 100.f, hit));
    CHECK(hit.object == crate.id());
    CHECK(hit.distance == doctest::Approx(4.5f).epsilon(0.01));
    CHECK(hit.normal.x == doctest::Approx(-1.f).epsilon(0.01));
    // From inside the crate: past it (nothing beyond, within reach).
    CHECK_FALSE(physics.Raycast(float3(5.f, 0.5f, 0.f), float3(1.f, 0.f, 0.f), 3.f, hit));
    // Too short, or no direction.
    CHECK_FALSE(physics.Raycast(float3(0.f, 10.f, 0.f), float3(0.f, -1.f, 0.f), 5.f, hit));
    CHECK_FALSE(physics.Raycast(float3(0.f, 10.f, 0.f), float3(0.f), 100.f, hit));
    w.runtime.End();
    CHECK_FALSE(physics.Raycast(float3(0.f, 10.f, 0.f), float3(0.f, -1.f, 0.f), 100.f, hit));
}

TEST_CASE("Physics for the code (gameplay G7): what's near (a ball, a box), a swept ball, and filters")
{
    World w;
    ComponentData trigger{ "Collider#9030" };
    trigger.fields["trigger"] = true;
    trigger.fields["size"] = Vec(2.f, 2.f, 2.f);
    const Guid triggerGuid = Guid::Parse("9b000021a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(triggerGuid, "Zone.prefab", Prefab("Zone", { trigger }));
    const flecs::entity zone = w.document.AddInstance(triggerGuid, float3(0.f, 3.f, 0.f));
    const flecs::entity near = w.document.AddInstance(kCrate, float3(2.f, 0.5f, 0.f));
    const flecs::entity far = w.document.AddInstance(kCrate, float3(10.f, 0.5f, 0.f));
    flecs::entity ground;
    w.world.World().each([&](flecs::entity e, const Collider& c) {
        if (c.size.x == 20.f)
            ground = e;
    });
    w.Play(0.1f, 1.f / 60.f);
    const PhysicsWorld& physics = w.runtime.Physics();
    auto has = [](const std::vector<flecs::entity_t>& list, flecs::entity e) { return std::find(list.begin(), list.end(), e.id()) != list.end(); };

    // A ball of 3 m round the origin, a little above the ground: the near crate and the ground, not the far one;
    // the trigger only when asked for.
    PhysicsWorld::QueryFilter all;
    std::vector<flecs::entity_t> found = physics.OverlapSphere(float3(0.f, 0.5f, 0.f), 3.f, all);
    CHECK(has(found, near));
    CHECK(has(found, ground));
    CHECK_FALSE(has(found, far));
    CHECK_FALSE(has(found, zone));
    PhysicsWorld::QueryFilter triggers;
    triggers.triggers = true;
    CHECK(has(physics.OverlapSphere(float3(0.f, 2.f, 0.f), 1.5f, triggers), zone));
    // The code's own choice: the ground left out.
    PhysicsWorld::QueryFilter noGround;
    noGround.keep = [&](flecs::entity_t e) { return e != ground.id(); };
    found = physics.OverlapSphere(float3(0.f, 0.5f, 0.f), 3.f, noGround);
    CHECK(has(found, near));
    CHECK_FALSE(has(found, ground));
    // A box around the far crate, turned: it alone (high enough not to touch the ground).
    found = physics.OverlapBox(float3(10.f, 0.6f, 0.f), float3(1.f, 0.3f, 1.f), quat::identity(), noGround);
    CHECK(found.size() == 1);
    CHECK(has(found, far));

    // A ball of 0.25 m swept sideways at 0.5 m: it meets the near crate's face (1.5 m off) after 1.25 m.
    PhysicsWorld::RayHit hit;
    REQUIRE(physics.SphereCast(float3(0.f, 0.5f, 0.f), float3(1.f, 0.f, 0.f), 0.25f, 20.f, hit, all));
    CHECK(hit.object == near.id());
    CHECK(hit.distance == doctest::Approx(1.25f).epsilon(0.02));
    CHECK(hit.normal.x == doctest::Approx(-1.f).epsilon(0.02));
    CHECK(hit.point.x == doctest::Approx(1.5f).epsilon(0.02));
    // Passing over the near crate: the far one.
    PhysicsWorld::QueryFilter skipNear;
    skipNear.keep = [&](flecs::entity_t e) { return e != near.id(); };
    REQUIRE(physics.SphereCast(float3(0.f, 0.5f, 0.f), float3(1.f, 0.f, 0.f), 0.25f, 20.f, hit, skipNear));
    CHECK(hit.object == far.id());
    REQUIRE(physics.Raycast(float3(0.f, 0.5f, 0.f), float3(1.f, 0.f, 0.f), 20.f, hit, skipNear));
    CHECK(hit.object == far.id());
    w.runtime.End();
}

TEST_CASE("Physics for the code (PH4): a Rigidbody's velocity, impulses and forces")
{
    World w;
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 0.5f, 0.f));
    const flecs::entity wall = w.document.AddInstance(kGround, float3(0.f, 10.f, 30.f));   // (a Collider alone)
    w.Play(0.5f, 1.f / 60.f);
    PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
    CHECK(physics.HasBody(crate.id()));
    CHECK_FALSE(physics.HasBody(wall.id()));
    float3 v(9.f);
    REQUIRE(physics.Velocity(crate.id(), v));
    CHECK(length(v) < 0.05f);   // (at rest)
    // A 5 N·s kick up on 1 kg: 5 m/s up at once; it rises about v² / 2g = 1.27 m.
    physics.AddImpulse(crate.id(), float3(0.f, 5.f, 0.f));
    REQUIRE(physics.Velocity(crate.id(), v));
    CHECK(v.y == doctest::Approx(5.f).epsilon(0.01));
    float highest = 0.f;
    for (int i = 0; i < 90; ++i)
    {
        w.runtime.Tick(1.f / 60.f, PlayInput{});
        w.world.UpdateTransforms();
        highest = std::max(highest, crate.get<Transform>().position.y);
    }
    CHECK(highest == doctest::Approx(0.5f + 1.27f).epsilon(0.05));
    // Set going sideways.
    physics.SetVelocity(crate.id(), float3(2.f, 0.f, 0.f));
    REQUIRE(physics.Velocity(crate.id(), v));
    CHECK(v.x == doctest::Approx(2.f));
    // Nothing for objects without a moving body.
    physics.AddImpulse(wall.id(), float3(0.f, 100.f, 0.f));
    CHECK_FALSE(physics.Velocity(wall.id(), v));
    w.runtime.End();
}

TEST_CASE("Physics for the code (PH4): what touched what, once a pair however long, at rest too")
{
    World w;
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(0.f, 2.f, 0.f));
    ComponentData zoneShape{ "Collider#9031" };
    zoneShape.fields["trigger"] = true;
    zoneShape.fields["size"] = Vec(2.f, 1.f, 2.f);
    const Guid zoneGuid = Guid::Parse("9b000021a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(zoneGuid, "Zone.prefab", Prefab("Zone", { zoneShape }));
    const flecs::entity zone = w.document.AddInstance(zoneGuid, float3(0.f, 4.f, 0.f));   // (above the crate: it's not in it)
    flecs::entity ground;
    w.world.World().each([&](flecs::entity e, const Collider& c) {
        if (c.size.x == 20.f)
            ground = e;
    });
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    std::vector<PhysicsWorld::ContactEvent> all;
    auto tick = [&](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            w.runtime.Tick(1.f / 60.f, PlayInput{});
            w.world.UpdateTransforms();
            const auto& now = w.runtime.Physics().Contacts();
            all.insert(all.end(), now.begin(), now.end());
        }
    };
    // Dropped 1.5 m onto the ground and left 5 s (asleep by then): one Began, no Ended.
    tick(300);
    REQUIRE(all.size() == 1);
    CHECK(all[0].began);
    CHECK_FALSE(all[0].trigger);
    CHECK(((all[0].a == crate.id() && all[0].b == ground.id()) || (all[0].b == crate.id() && all[0].a == ground.id())));
    CHECK(std::min(all[0].a, all[0].b) == all[0].a);
    // Kicked up through the trigger above it: in and out of the zone, off and back onto the ground.
    all.clear();
    const_cast<PhysicsWorld&>(w.runtime.Physics()).AddImpulse(crate.id(), float3(0.f, 9.f, 0.f));
    tick(180);
    int zoneIn = 0, zoneOut = 0, groundOff = 0, groundOn = 0;
    for (const auto& c : all)
    {
        const bool withZone = c.a == zone.id() || c.b == zone.id();
        if (withZone)
        {
            CHECK(c.trigger);
            (c.began ? zoneIn : zoneOut)++;
        }
        else
            (c.began ? groundOn : groundOff)++;
    }
    CHECK(zoneIn >= 1);
    CHECK(zoneIn == zoneOut);
    CHECK(groundOff >= 1);
    CHECK(groundOn == groundOff);
    CHECK(crate.get<Transform>().position.y == doctest::Approx(0.5f).epsilon(0.02));   // (back at rest)
    // The crate switched off: the ground stops touching it, in that frame's list.
    all.clear();
    w.document.SetActive(crate, false);
    tick(1);
    REQUIRE(all.size() == 1);
    CHECK_FALSE(all[0].began);
    CHECK((all[0].a == ground.id() || all[0].b == ground.id()));
    w.runtime.End();
    CHECK(w.runtime.Physics().Contacts().empty());
}

namespace
{
    const Guid kWalker = Guid::Parse("9b000030a1b24c3d8e9f0a1b2c3d4e5f").value();
    const Guid kBlock = Guid::Parse("9b000031a1b24c3d8e9f0a1b2c3d4e5f").value();

    // A Character (1.8 m, its pivot at its feet), and a 1 m block whose pivot is at its foot centre.
    void AddWalkerPrefabs(World& w)
    {
        w.document.SetPrefab(kWalker, "Walker.prefab", Prefab("Walker", { ComponentData{ "Character#9040" } }));
        ComponentData block{ "Collider#9041" };
        block.fields["offset"] = Vec(0.f, 0.5f, 0.f);
        w.document.SetPrefab(kBlock, "Block.prefab", Prefab("Block", { block }));
    }

    // Plays `frames` frames of 1/60 s, asking the character to move at `velocity` (gravity added
    // as a project's code would: falling faster while off the ground).
    void Walk(World& w, flecs::entity walker, float3 velocity, int frames, float* fall = nullptr)
    {
        PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
        float falling = fall ? *fall : 0.f;
        for (int i = 0; i < frames; ++i)
        {
            float3 v(0.f);
            bool grounded = false;
            physics.CharacterState(walker.id(), v, grounded);
            if (grounded && falling < 0.f)
                falling = 0.f;
            falling -= 9.81f / 60.f;
            physics.MoveCharacter(walker.id(), float3(velocity.x, falling, velocity.z));
            w.runtime.Tick(1.f / 60.f, PlayInput{});
            w.world.UpdateTransforms();
        }
        if (fall)
            *fall = falling;
    }
}

TEST_CASE("Physics: a Character walks, keeps to the ground, climbs a step, stops at a wall and a high ledge")
{
    World w;
    AddWalkerPrefabs(w);
    const flecs::entity walker = w.document.AddInstance(kWalker, float3(0.f, 0.f, 0.f));
    // A 0.2 m step along +X at x = 3 (a block sunk to leave 0.2 m above the ground), a 1 m wall at
    // z = -3, and a crate along -X.
    w.document.AddInstance(kBlock, float3(4.f, -0.8f, 0.f), float3(0.f), float3(2.f, 1.f, 2.f));
    w.document.AddInstance(kBlock, float3(0.f, 0.f, -3.5f), float3(0.f), float3(10.f, 1.f, 1.f));
    const flecs::entity crate = w.document.AddInstance(kCrate, float3(-2.f, 0.5f, 0.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
    REQUIRE(physics.HasCharacter(walker.id()));
    CHECK(physics.LastStats().characters == 1);
    // Standing: on the ground, grounded.
    Walk(w, walker, float3(0.f), 30);
    float3 v;
    bool grounded = false;
    REQUIRE(physics.CharacterState(walker.id(), v, grounded));
    CHECK(grounded);
    CHECK(walker.get<Transform>().position.y == doctest::Approx(0.f).epsilon(0.03));
    // 2 m/s along +X for 2 s: up the step at x = 3, onto its top 0.2 m up.
    Walk(w, walker, float3(2.f, 0.f, 0.f), 120);
    CHECK(walker.get<Transform>().position.x == doctest::Approx(4.f).epsilon(0.1));
    CHECK(walker.get<Transform>().position.y == doctest::Approx(0.2f).epsilon(0.05));
    // Back down and on towards the wall at z = -3: stops against it (its radius away), sliding
    // along it when going at an angle.
    Walk(w, walker, float3(-2.f, 0.f, 0.f), 60);
    Walk(w, walker, float3(0.f, 0.f, -3.f), 90);
    const float3 atWall = walker.get<Transform>().position;
    CHECK(atWall.z == doctest::Approx(-2.7f).epsilon(0.05));
    CHECK(atWall.y == doctest::Approx(0.f).epsilon(0.05));
    Walk(w, walker, float3(1.f, 0.f, -1.f), 60);
    CHECK(walker.get<Transform>().position.x > atWall.x + 0.8f);
    CHECK(walker.get<Transform>().position.z == doctest::Approx(-2.7f).epsilon(0.05));
    // Into the crate along -X: pushed along.
    const float crateX = crate.get<Transform>().position.x;
    w.world.UpdateTransforms();
    Walk(w, walker, float3(0.f, 0.f, 3.f), 60);   // (back from the wall to z = 0 ...)
    Walk(w, walker, float3(-2.f, 0.f, -walker.get<Transform>().position.z), 150);
    CHECK(crate.get<Transform>().position.x < crateX - 0.5f);
    w.runtime.End();
    CHECK(walker.get<Transform>().position.x == doctest::Approx(0.f));   // (Stop puts it back)
}

TEST_CASE("Physics: a Character jumps and lands; rays and triggers meet it; the code can put it somewhere")
{
    World w;
    AddWalkerPrefabs(w);
    const flecs::entity walker = w.document.AddInstance(kWalker, float3(0.f, 0.f, 0.f));
    ComponentData zoneShape{ "Collider#9042" };
    zoneShape.fields["trigger"] = true;
    zoneShape.fields["size"] = Vec(1.f, 2.f, 1.f);
    const Guid zoneGuid = Guid::Parse("9b000032a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(zoneGuid, "Zone.prefab", Prefab("Zone", { zoneShape }));
    const flecs::entity zone = w.document.AddInstance(zoneGuid, float3(3.f, 1.f, 0.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
    Walk(w, walker, float3(0.f), 10);
    // A ray at its chest from the side: it (its inner body), not the ground behind.
    PhysicsWorld::RayHit hit;
    REQUIRE(physics.Raycast(float3(-5.f, 1.f, 0.f), float3(1.f, 0.f, 0.f), 20.f, hit));
    CHECK(hit.object == walker.id());
    CHECK(hit.distance == doctest::Approx(4.75f).epsilon(0.05));   // (its inner capsule: 0.9 of the radius)
    // A jump at 5 m/s: up about v² / 2g = 1.27 m, not grounded meanwhile, down again in about 1 s.
    float fall = 5.f;
    float highest = 0.f;
    bool leftGround = false;
    for (int i = 0; i < 90; ++i)
    {
        Walk(w, walker, float3(0.f), 1, &fall);
        highest = std::max(highest, walker.get<Transform>().position.y);
        float3 v;
        bool grounded = true;
        physics.CharacterState(walker.id(), v, grounded);
        leftGround = leftGround || !grounded;
    }
    CHECK(leftGround);
    CHECK(highest == doctest::Approx(1.27f).epsilon(0.1));
    CHECK(walker.get<Transform>().position.y == doctest::Approx(0.f).epsilon(0.05));
    // Walking through the trigger: in, then out.
    std::vector<PhysicsWorld::ContactEvent> seen;
    for (int i = 0; i < 180; ++i)
    {
        Walk(w, walker, float3(2.f, 0.f, 0.f), 1);
        for (const auto& c : physics.Contacts())
            if (c.a == zone.id() || c.b == zone.id())
                seen.push_back(c);
    }
    REQUIRE(seen.size() == 2);
    CHECK(seen[0].began);
    CHECK(seen[0].trigger);
    CHECK((seen[0].a == walker.id() || seen[0].b == walker.id()));
    CHECK_FALSE(seen[1].began);
    // Put somewhere by the code (its Transform set): it goes there.
    Transform there = walker.get<Transform>();
    there.position = float3(-6.f, 0.f, 4.f);
    w.world.SetTransform(walker, there);
    Walk(w, walker, float3(0.f), 5);
    CHECK(walker.get<Transform>().position.x == doctest::Approx(-6.f).epsilon(0.01));
    CHECK(walker.get<Transform>().position.z == doctest::Approx(4.f).epsilon(0.01));
    w.runtime.End();
}

TEST_CASE("Physics: a Character the code turns walks on (turning isn't taken for being put somewhere)")
{
    World w;
    AddWalkerPrefabs(w);
    const flecs::entity walker = w.document.AddInstance(kWalker, float3(0.f, 0.f, 0.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    Walk(w, walker, float3(0.f, 0.f, -2.f), 30);
    Transform turned = walker.get<Transform>();
    turned.rotation = rotationQuat(float3(0.f, 1.f, 0.f), -1.5707963f);
    w.world.SetTransform(walker, turned);
    Walk(w, walker, float3(2.f, 0.f, 0.f), 30);
    CHECK(walker.get<Transform>().position.x == doctest::Approx(1.f).epsilon(0.1));
    CHECK(walker.get<Transform>().rotation.y == doctest::Approx(turned.rotation.y));
    w.runtime.End();
}

TEST_CASE("Physics: a Character turned by the code every frame (mouse look) walks smoothly, at its speed")
{
    // Turning wrote the object's Transform each frame, which was taken for the code putting it
    // somewhere: it was put back where it was drawn (behind where physics had it), every frame.
    for (const float frame : { 1.f / 144.f, 1.f / 60.f, 1.f / 40.f })
    {
        CAPTURE(frame);
        World w;
        AddWalkerPrefabs(w);
        const flecs::entity walker = w.document.AddInstance(kWalker, float3(0.f, 0.f, 0.f));
        w.world.UpdateTransforms();
        w.runtime.Begin(w.document, w.world, nullptr);
        PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
        std::vector<float> steps;
        float lastZ = 0.f;
        const int frames = int(2.f / frame);
        for (int i = 0; i < frames; ++i)
        {
            Transform t = walker.get<Transform>();
            // A turn of nothing (-0 degrees: a mouse that didn't move), or a little.
            t.rotation = normalize(t.rotation * rotationQuat(float3(0.f, 1.f, 0.f), i % 3 == 0 ? -0.f : 0.0001f));
            w.world.SetTransform(walker, t);
            physics.MoveCharacter(walker.id(), float3(0.f, -0.2f, -2.f));
            w.runtime.Tick(frame, PlayInput{});
            w.world.UpdateTransforms();
            const float z = walker.get<Transform>().position.z;
            if (i > 10)
                steps.push_back(lastZ - z);
            lastZ = z;
        }
        CHECK(lastZ == doctest::Approx(-4.f).epsilon(0.05));
        // Every frame moves it as far as the time says (drawn between steps), never back.
        for (const float step : steps)
            CHECK(step == doctest::Approx(2.f * frame).epsilon(0.35));
        w.runtime.End();
    }
}

TEST_CASE("Physics: a Character walks over a Terrain's rolling ground without hopping")
{
    World w;
    AddWalkerPrefabs(w);
    // 64 m of rolling ground, 1 m samples: gentle hills 0.5 m high every 16 m.
    const int n = 65;
    std::vector<float> heights(size_t(n) * size_t(n));
    auto ground = [](float x, float z) { return 0.5f * std::sin(x * 0.3927f) * std::cos(z * 0.3927f); };
    for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x)
            heights[size_t(z) * size_t(n) + size_t(x)] = ground(float(x), float(z));
    PhysicsSources sources;
    sources.terrain = [&](flecs::entity_t, PhysicsSources::TerrainHeights& out) {
        out.heights = heights.data();
        out.resolution = n;
        out.width = out.length = 64.f;
        return true;
    };
    w.runtime.SetPhysicsSources(std::move(sources));
    const Guid terrainGuid = Guid::Parse("9b000033a1b24c3d8e9f0a1b2c3d4e5f").value();
    w.document.SetPrefab(terrainGuid, "Land.prefab", Prefab("Land", { ComponentData{ "Terrain#9043" } }));
    w.document.AddInstance(terrainGuid, float3(100.f, 0.f, 100.f));
    const flecs::entity walker = w.document.AddInstance(kWalker, float3(110.f, ground(10.f, 20.f) + 0.05f, 120.f));
    w.world.UpdateTransforms();
    w.runtime.Begin(w.document, w.world, nullptr);
    PhysicsWorld& physics = const_cast<PhysicsWorld&>(w.runtime.Physics());
    // Walking 4 m/s along +X at 144 frames a second, gravity as the guide's player adds it.
    float fall = 0.f;
    int airborne = 0;
    float worst = 0.f;
    for (int i = 0; i < 144 * 8; ++i)
    {
        float3 v;
        bool grounded = false;
        physics.CharacterState(walker.id(), v, grounded);
        if (grounded && fall < 0.f)
            fall = 0.f;
        fall -= 9.81f / 144.f;
        physics.MoveCharacter(walker.id(), float3(4.f, fall, 0.f));
        w.runtime.Tick(1.f / 144.f, PlayInput{});
        w.world.UpdateTransforms();
        if (i < 144)
            continue;   // (settled first)
        const float3 p = walker.get<Transform>().position;
        worst = std::max(worst, std::abs(p.y - ground(p.x - 100.f, p.z - 100.f)));
        airborne += grounded ? 0 : 1;
    }
    CHECK(walker.get<Transform>().position.x > 135.f);
    CHECK(worst < 0.06f);          // (on the ground as drawn, give or take the heights' steps)
    CHECK(airborne < 144 / 10);    // (hardly ever off it)
    w.runtime.End();
}
