// RayEngine tests - camera paths and the films made of them (docs/plans/video.md): where the camera is between keys, a path's keys in a scene,
// the pictures as a video encoder takes them, and numbered pictures written.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "scene/CameraPaths.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"
#include "video/VideoWriter.h"

#include <array>
#include <cmath>
#include <filesystem>

using namespace ray;
using namespace donut::math;

namespace
{
    PathKey Key(float seconds, const float3& eye, const float3& forward = float3(0.f, 0.f, 1.f), float fov = 50.f)
    {
        PathKey key;
        key.seconds = seconds;
        key.eye = eye;
        key.forward = normalize(forward);
        key.fieldOfView = fov;
        return key;
    }
}

TEST_CASE("Camera path: it goes through every key at its time, and is held before the first and after the last")
{
    const std::vector<PathKey> keys = { Key(1.f, float3(0.f)), Key(2.f, float3(4.f, 1.f, 0.f), float3(1.f, 0.2f, 0.f), 30.f), Key(5.f, float3(4.f, 3.f, 6.f), float3(0.f, 0.f, -1.f)) };
    for (const bool ease : { true, false })
    {
        for (const PathKey& key : keys)
        {
            const PathView view = PathViewAt(keys, key.seconds, ease);
            CHECK(length(view.eye - key.eye) < 1e-4f);
            CHECK(length(view.forward - key.forward) < 1e-4f);
            CHECK(view.fieldOfView == doctest::Approx(key.fieldOfView));
        }
        CHECK(length(PathViewAt(keys, 0.f, ease).eye - keys[0].eye) < 1e-5f);
        CHECK(length(PathViewAt(keys, 60.f, ease).eye - keys[2].eye) < 1e-5f);
    }
    CHECK(PathSeconds(keys) == 5.f);
    CHECK(PathSeconds({}) == 0.f);
}

TEST_CASE("Camera path: smooth through a key, gentle at the ends, and still during a hold")
{
    const std::vector<PathKey> keys = { Key(0.f, float3(0.f)), Key(1.f, float3(1.f, 0.f, 0.f)), Key(3.f, float3(2.f, 0.f, 5.f)), Key(4.f, float3(2.f, 0.f, 5.f)), Key(5.f, float3(0.f, 2.f, 5.f)) };
    const auto speed = [&](float s, bool ease) { return length(PathViewAt(keys, s + 0.001f, ease).eye - PathViewAt(keys, s, ease).eye) / 0.001f; };
    // No jump in speed through the second key.
    CHECK(speed(0.998f, true) == doctest::Approx(speed(1.001f, true)).epsilon(0.05));
    CHECK(speed(0.f, true) < 0.05f);
    CHECK(speed(4.998f, true) < 0.05f);
    CHECK(speed(0.f, false) > 0.5f);
    // The third and fourth keys are one place: it stays there, without drifting past.
    for (float s = 3.f; s <= 4.f; s += 0.1f)
        CHECK(length(PathViewAt(keys, s, true).eye - float3(2.f, 0.f, 5.f)) < 1e-4f);
}

TEST_CASE("Camera path: it turns the short way round, and never goes over the top")
{
    // From 170 degrees to 190: through 180, not back through 0.
    const auto facing = [](float degrees) { return float3(std::sin(radians(degrees)), 0.f, std::cos(radians(degrees))); };
    const std::vector<PathKey> keys = { Key(0.f, float3(0.f), facing(170.f)), Key(1.f, float3(1.f), facing(-170.f)) };
    CHECK(length(PathViewAt(keys, 0.5f, true).forward - facing(180.f)) < 1e-3f);
    const std::vector<PathKey> down = { Key(0.f, float3(0.f), facing(40.f)), Key(1.f, float3(1.f), float3(0.f, -1.f, 0.f)) };
    for (float s = 0.f; s < 1.f; s += 0.1f)
    {
        const float3 forward = PathViewAt(down, s, true).forward;
        CHECK(length(forward) == doctest::Approx(1.f));
        CHECK(dot(float3(forward.x, 0.f, forward.z), facing(40.f)) > 0.f);   // (it doesn't spin on the way)
    }
}

TEST_CASE("Camera path: how many pictures a film takes")
{
    CHECK(PathFrames(10.f, 30u) == 301u);
    CHECK(PathFrames(0.f, 60u) == 1u);
    CHECK(PathFrames(1.99f, 24u) == 48u);
    CHECK(PathFrames(0.1f, 30u) == 4u);   // (0.1 x 30 isn't quite 3 in a float)
}

TEST_CASE("Camera path: a scene's path, its keys under it in time order, moving with it")
{
    SceneWorld world;
    SceneDocument document(world);
    const auto prefab = [&](const char* type) {
        PrefabFileData data;
        PrefabEntityData root;
        root.id = "a1b2c3d4";
        root.name = type;
        root.components = { ComponentData{ std::string(type) + "#0001" } };
        data.entities.push_back(root);
        const Guid guid = Guid::Generate();
        document.SetPrefab(guid, std::string(type) + ".prefab", data);
        return guid;
    };
    const Guid pathPrefab = prefab("CameraPath"), keyPrefab = prefab("CameraKey");
    const flecs::entity path = document.AddInstance(pathPrefab, float3(10.f, 0.f, 0.f));
    std::string error;
    REQUIRE(document.SetOverride(path, "CameraPath#0001", "size", "3840 x 2160", error));
    REQUIRE(document.SetOverride(path, "CameraPath#0001", "frameRate", "24", error));
    REQUIRE(document.SetOverride(path, "CameraPath#0001", "saveAs", "Pictures", error));
    const auto key = [&](double seconds, const float3& at) {
        const flecs::entity entity = document.AddInstance(keyPrefab, at);
        REQUIRE(document.SetOverride(entity, "CameraKey#0001", "seconds", seconds, error));
        return entity;
    };
    const flecs::entity later = key(3.0, float3(1.f, 0.f, 0.f)), first = key(0.0, float3(0.f, 2.f, 0.f)), other = key(1.0, float3(9.f));
    REQUIRE(document.SetParent(later, document.AddressOf(path), false));
    REQUIRE(document.SetParent(first, document.AddressOf(path), false));
    world.UpdateTransforms();
    REQUIRE(ScenePaths(world).size() == 1);
    CHECK(path.get<CameraPath>().width == 3840u);
    CHECK(path.get<CameraPath>().frameRate == 24u);
    CHECK_FALSE(path.get<CameraPath>().movie);
    // As played until Quality says Final, whatever Samples is; then that many.
    CHECK(path.get<CameraPath>().finalSamples == 0u);
    REQUIRE(document.SetOverride(path, "CameraPath#0001", "samples", "1024", error));
    CHECK(path.get<CameraPath>().finalSamples == 0u);
    REQUIRE(document.SetOverride(path, "CameraPath#0001", "quality", "Final", error));
    CHECK(path.get<CameraPath>().finalSamples == 1024u);
    const std::vector<PathKey> keys = PathKeys(world, path);
    REQUIRE(keys.size() == 2);   // (the one that isn't under it isn't its)
    CHECK(keys[0].entity == first.id());
    CHECK(keys[1].entity == later.id());
    CHECK(other.is_alive());
}

TEST_CASE("Films: a picture as a video encoder takes it, in the colours players expect (BT.709)")
{
    // 4 x 2: the left half white, the right half red; then black and grey.
    const auto convert = [](std::array<uint8_t, 3> left, std::array<uint8_t, 3> right, uint8_t (&luma)[8], uint8_t (&chroma)[4]) {
        uint8_t rgba[2 * 20] = {};   // (5 pixels a row: a pitch wider than the picture)
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 4; ++x)
                for (int c = 0; c < 3; ++c)
                    rgba[y * 20 + x * 4 + c] = (x < 2 ? left : right)[size_t(c)];
        ToNv12(rgba, 20, 4, 2, luma, 4, chroma, 4);
    };
    uint8_t luma[8], chroma[4];
    convert({ 255, 255, 255 }, { 255, 0, 0 }, luma, chroma);
    CHECK(luma[0] == 235);
    CHECK(chroma[0] == 128);
    CHECK(chroma[1] == 128);
    CHECK(luma[3] == 63);
    CHECK(chroma[2] == 102);
    CHECK(chroma[3] == 240);
    convert({ 0, 0, 0 }, { 128, 128, 128 }, luma, chroma);
    CHECK(luma[4] == 16);
    CHECK(luma[7] == 126);
    CHECK(chroma[2] == 128);
    CHECK(chroma[3] == 128);
}

TEST_CASE("Films: pictures are numbered files in a folder of their own; a video's bit rate suits its size")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "RayEngineFilmTest";
    std::filesystem::remove_all(folder);
    std::string error;
    const VideoFormat format{ 4, 2, 30 };
    {
        const std::unique_ptr<VideoWriter> writer = MakePictureWriter(folder / "Film 1", format, error);
        REQUIRE_MESSAGE(writer, error);
        const std::vector<uint8_t> pixels(4 * 2 * 4, 200);
        CHECK(writer->Add(pixels.data(), 16, error));
        CHECK(writer->Add(pixels.data(), 16, error));
        CHECK(writer->Finish(error));
    }
    CHECK(std::filesystem::exists(folder / "Film 1" / "00000.png"));
    CHECK(std::filesystem::exists(folder / "Film 1" / "00001.png"));
    CHECK_FALSE(std::filesystem::exists(folder / "Film 1" / "00002.png"));
    std::filesystem::remove_all(folder);
    CHECK(MovieBitRate({ 1920, 1080, 30 }) == 24883200u);
    CHECK(MovieBitRate({ 3840, 2160, 60 }) == 120000000u);
}
