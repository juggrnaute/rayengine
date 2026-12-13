// RayEngine - why the TLAS was built (render/TlasTally.h): moves counted as they're applied, a
// second's tally, and Stats' lines.

#include <doctest/doctest.h>
#include "render/GpuSceneBuilder.h"
#include "render/TlasTally.h"

using namespace ray;
using namespace donut::math;

namespace
{
    MeshTable OneMesh()
    {
        MeshTable meshes(1);
        meshes[0] = { 4, 1, true, nullptr };
        return meshes;
    }
}

TEST_CASE("TLAS tally: moves counted with how far they went, jumps apart")
{
    SceneWorld scene;
    Transform t;
    flecs::entity a = scene.CreateEntity("A", t);
    flecs::entity b = scene.CreateEntity("B", t);
    scene.SetMesh(a, 0);
    scene.SetMesh(b, 0);
    scene.UpdateTransforms();
    GpuSceneData data;
    BuildGpuSceneData(scene, OneMesh(), data);
    GpuSceneMoves moves;
    moves.Reset(data);
    scene.TakeMoved();

    t.position = float3(3, 4, 0);   // 5 m
    scene.SetTransform(a, t);
    t.position = float3(0, 0, 150);   // a jump, as grass streaming
    scene.SetTransform(b, t, true);
    scene.UpdateTransforms();
    bool anyMoved = false;
    MoveTally tally;
    ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved, &tally);
    CHECK(tally.moved == 2);
    CHECK(tally.jumped == 1);
    CHECK(tally.farthest == doctest::Approx(150.f));

    // Settling alone (previous transforms catching up) isn't a move.
    MoveTally none;
    ApplyMoves(scene, scene.TakeMoved(), data, moves, anyMoved, &none);
    CHECK(none.moved == 0);
}

TEST_CASE("TLAS tally: a whole second at a time, builds by why, and Stats' lines")
{
    TlasTally tally;
    CHECK(tally.LastSecond().frames == 0);
    MoveTally grass;
    grass.moved = 400;
    grass.jumped = 396;
    grass.farthest = 152.f;
    for (int f = 0; f < 50; ++f)
        tally.Add(f % 10 == 0 ? TlasWhy::Refit : TlasWhy::Moved, grass, 10.0 + f * 0.02);   // one second at 50 fps
    tally.Add(TlasWhy::Changed, {}, 11.0);    // the next second starts: the last one is whole
    const TlasSecond& s = tally.LastSecond();
    CHECK(s.frames == 50);
    CHECK(s.Builds() == 45);
    CHECK(s.by[size_t(TlasWhy::Moved)] == 45);
    CHECK(s.mostMoved == 400);
    CHECK(s.farthest == doctest::Approx(152.f));
    CHECK(TlasSummary(s) == "TLAS, last second: 45 built, 5 refitted\nBuilt for: moves 45 (up to 400 a frame, 99% jumps, farthest 152 m)");

    TlasSecond quiet;
    quiet.frames = 60;
    quiet.by[size_t(TlasWhy::Refit)] = 60;
    CHECK(TlasSummary(quiet) == "TLAS, last second: 0 built, 60 refitted");
    TlasSecond mixed;
    mixed.frames = 3;
    mixed.by[size_t(TlasWhy::Changed)] = 1;
    mixed.by[size_t(TlasWhy::Particles)] = 2;
    CHECK(TlasSummary(mixed) == "TLAS, last second: 3 built, 0 refitted\nBuilt for: changes 1, solid particles 2");
}
