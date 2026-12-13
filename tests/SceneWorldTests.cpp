// RayEngine - scene world tests: hierarchy, world transforms, storage.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "scene/SceneWorld.h"

using namespace ray;
using namespace donut::math;

namespace
{
    Transform At(float x, float y, float z)
    {
        Transform t;
        t.position = float3(x, y, z);
        return t;
    }

    float3 WorldPosition(flecs::entity e)
    {
        return e.get<WorldTransform>().value.m_translation;
    }
}

TEST_CASE("Scene: a child's world transform follows its parent")
{
    SceneWorld scene;
    flecs::entity wall = scene.CreateEntity("Wall", At(10, 0, 0));
    flecs::entity torch = scene.CreateEntity("Torch", At(0, 2, 0), wall);
    scene.UpdateTransforms();

    CHECK(WorldPosition(wall).x == doctest::Approx(10));
    CHECK(WorldPosition(torch).x == doctest::Approx(10));
    CHECK(WorldPosition(torch).y == doctest::Approx(2));

    // Moving the parent moves the child.
    scene.SetTransform(wall, At(20, 0, 0));
    scene.UpdateTransforms();
    CHECK(WorldPosition(torch).x == doctest::Approx(20));
    CHECK(WorldPosition(torch).y == doctest::Approx(2));
}

TEST_CASE("Scene: rotation and scale of the parent apply to the child's offset")
{
    SceneWorld scene;
    Transform parentTransform;
    parentTransform.rotation = rotationQuat(float3(0, 1, 0), radians(90.f));
    parentTransform.scale = float3(2, 2, 2);
    flecs::entity parent = scene.CreateEntity("Parent", parentTransform);
    flecs::entity child = scene.CreateEntity("Child", At(1, 0, 0), parent);
    scene.UpdateTransforms();

    // (1,0,0) scaled by 2 and turned 90 degrees about +Y lands on the Z axis, 2 units out.
    const float3 p = WorldPosition(child);
    CHECK(abs(p.x) < 1e-5f);
    CHECK(abs(abs(p.z) - 2.f) < 1e-5f);
}

TEST_CASE("Scene: changes only take effect after UpdateTransforms, and bump the render version")
{
    SceneWorld scene;
    flecs::entity rock = scene.CreateEntity("Rock", At(1, 0, 0));
    scene.UpdateTransforms();
    const uint64_t version = scene.RenderVersion();

    scene.SetTransform(rock, At(5, 0, 0));
    CHECK(scene.RenderVersion() != version);
    CHECK(WorldPosition(rock).x == doctest::Approx(1));     // not yet resolved
    scene.UpdateTransforms();
    CHECK(WorldPosition(rock).x == doctest::Approx(5));
}

TEST_CASE("Scene: children of many different parents share storage tables")
{
    // The spec's fragmentation risk: 1,000 walls each with a torch must not create a table per wall.
    SceneWorld scene;
    for (int i = 0; i < 1000; ++i)
    {
        flecs::entity wall = scene.CreateEntity("Wall", At(float(i), 0, 0));
        scene.CreateEntity("Torch", At(0, 2, 0), wall);
    }
    scene.UpdateTransforms();

    CHECK(scene.EntityCount() == 2000);
    // Measured: 7 tables whether there are 10 walls or 1,000. Never one per wall.
    CHECK(scene.TableCount() < 20);

    SceneWorld small;
    for (int i = 0; i < 10; ++i)
        small.CreateEntity("Torch", At(0, 2, 0), small.CreateEntity("Wall", At(float(i), 0, 0)));
    small.UpdateTransforms();
    CHECK(small.TableCount() == scene.TableCount());
}

TEST_CASE("Scene: Clear removes every entity and tells the renderer")
{
    SceneWorld scene;
    flecs::entity wall = scene.CreateEntity("Wall", At(10, 0, 0));
    scene.CreateEntity("Torch", At(0, 2, 0), wall);
    scene.SetMesh(wall, 0);
    scene.UpdateTransforms();
    const uint64_t version = scene.RenderVersion();

    scene.Clear();
    CHECK(scene.EntityCount() == 0);
    CHECK(scene.RenderVersion() != version);
    scene.UpdateTransforms();   // nothing left to resolve, and nothing stale to trip over

    flecs::entity rock = scene.CreateEntity("Rock", At(1, 0, 0));
    scene.UpdateTransforms();
    CHECK(scene.EntityCount() == 1);
    CHECK(WorldPosition(rock).x == doctest::Approx(1.f));
}
