// RayEngine - stats tests: CPU timings, the stats file (--stats) and byte formatting.
// GPU timings need a GPU and are checked by running the engine.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "stats/EngineStats.h"

#include <json/json.h>
#include <sstream>

using namespace ray;

TEST_CASE("Stats: CPU timings are smoothed, averaged, and listed in the order they first ran")
{
    Profiler profiler(nullptr);
    for (int frame = 0; frame < 20; ++frame)
    {
        profiler.BeginFrame();
        profiler.AddCpuTime("Transforms", 2.0);
        profiler.AddCpuTime("Light list", frame == 0 ? 10.0 : 0.0);
    }
    const auto timings = profiler.CpuTimes();
    REQUIRE(timings.size() == 2);
    CHECK(timings[0]->name == "Transforms");
    CHECK(timings[0]->smoothed == doctest::Approx(2.0));
    CHECK(timings[1]->Average() == doctest::Approx(0.5));    // 10 ms once over 20 frames
    CHECK(timings[1]->smoothed < 10.0);                       // the spike fades
    CHECK(profiler.IsRecent(*timings[0]));
    CHECK(profiler.Frame().totalSamples == 19);               // frames between the 20 BeginFrame calls

    // Averages restart (after loading, say); the sections stay listed.
    profiler.ResetAverages();
    CHECK(profiler.CpuTimes().size() == 2);
    CHECK(profiler.CpuTimes()[0]->Average() == 0.0);
    profiler.AddCpuTime("Transforms", 4.0);
    CHECK(profiler.CpuTimes()[0]->Average() == doctest::Approx(4.0));
}

TEST_CASE("Stats: the stats file holds the scene, memory and timings as JSON")
{
    Profiler profiler(nullptr);
    profiler.BeginFrame();
    profiler.AddCpuTime("Record frame", 1.25);

    EngineStats stats;
    stats.renderer = "Real time, denoised";
    stats.width = 1280;
    stats.height = 720;
    stats.instances = 100000;
    stats.entities = 100002;
    stats.tables = { { "ray.Transform, ray.WorldTransform, ray.InstanceInfo, (IsA,#483)", 100000, 152 } };
    stats.componentBytes = 15200000;
    stats.lastUpdateWhat = "prefab edit";
    stats.lastUpdateMs = 42.5;
    stats.processBytes = 512ull * 1024 * 1024;

    Json::Value root;
    Json::CharReaderBuilder reader;
    std::string errors;
    std::istringstream text(FormatStatsJson(stats, profiler));
    REQUIRE(Json::parseFromStream(reader, text, &root, &errors));
    CHECK(root["renderer"].asString() == "Real time, denoised");
    CHECK(root["resolution"].asString() == "1280x720");
    CHECK(root["scene"]["instances"].asUInt() == 100000);
    CHECK(root["scene"]["tables"][0]["bytesPerEntity"].asUInt() == 152);
    CHECK(root["scene"]["lastUpdate"].asString() == "prefab edit");
    CHECK(root["scene"]["lastUpdateMs"].asDouble() == doctest::Approx(42.5));
    CHECK(root["cpu"][0]["name"].asString() == "Record frame");
    CHECK(root["cpu"][0]["averageMs"].asDouble() == doctest::Approx(1.25));
    CHECK(root["memory"]["processBytes"].asUInt64() == 512ull * 1024 * 1024);
    CHECK_FALSE(root["memory"].isMember("gpuUsedBytes"));   // unknown: left out rather than 0
    CHECK_FALSE(root["memory"].isMember("fogGrid"));        // no fog: left out
    stats.fogGrid[0] = 240;
    stats.fogGrid[1] = 135;
    stats.fogGrid[2] = 128;
    stats.fogGridBytes = 240ull * 135 * 128 * 56;
    std::istringstream withFog(FormatStatsJson(stats, profiler));
    REQUIRE(Json::parseFromStream(reader, withFog, &root, &errors));
    CHECK(root["memory"]["fogGrid"].asString() == "240x135x128");
    CHECK(root["memory"]["fogGridBytes"].asUInt64() == 240ull * 135 * 128 * 56);

    // Something that ran before the averages restarted (a TLAS build after an edit) shows its last
    // time, not an average of zero.
    profiler.ResetAverages();
    std::istringstream again(FormatStatsJson(stats, profiler));
    REQUIRE(Json::parseFromStream(reader, again, &root, &errors));
    CHECK(root["cpu"][0]["lastMs"].asDouble() == doctest::Approx(1.25));
    CHECK_FALSE(root["cpu"][0].isMember("averageMs"));
}

TEST_CASE("Stats: byte counts read naturally")
{
    CHECK(FormatBytes(512) == "512 bytes");
    CHECK(FormatBytes(640 * 1024) == "640 KB");
    CHECK(FormatBytes(27ull * 1024 * 1024 + 300 * 1024) == "27.3 MB");
    CHECK(FormatBytes(3ull * 1024 * 1024 * 1024) == "3.00 GB");
}
