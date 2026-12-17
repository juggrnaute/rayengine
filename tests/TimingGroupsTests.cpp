// RayEngine - the Stats panel's GPU timing groups (stats/TimingGroups.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "stats/TimingGroups.h"

#include <string>

using namespace ray;

TEST_CASE("Timing groups: every pass's timing has its group")
{
    for (const char* name : { "Primary rays, G-buffer", "Primary rays, light picking", "Direct light", "Bounce light", "Reflection layer",
             "Reflection layer (combine)", "Denoiser (plugin)", "Composite", "Frosted glass", "Post effects",
             "Path tracing (reference)", "Path tracing (reference, pipeline)", "Light positions", "Light tiles (by power)",
             "Sky tiles (by brightness)", "Light tree" })
        CHECK_MESSAGE(GpuTimingGroup(name) == TimingGroup::Rendering, name);
    for (const char* name : { "TLAS build", "TLAS refit", "Deform", "Deform refit", "Lean" })
        CHECK_MESSAGE(GpuTimingGroup(name) == TimingGroup::Geometry, name);
    CHECK(GpuTimingGroup("Sky and clouds") == TimingGroup::SkyAndClouds);
    for (const char* name : { "Fog: tile depths", "Fog: light (froxel grid)", "Fog: soften and blend", "Fog: integrate", "Fog in reflections" })
        CHECK_MESSAGE(GpuTimingGroup(name) == TimingGroup::Fog, name);
    for (const char* name : { "Ocean waves", "Foam", "Shore", "Swash", "Spray", "Caustics", "Wakes" })
        CHECK_MESSAGE(GpuTimingGroup(name) == TimingGroup::Water, name);
    CHECK(GpuTimingGroup("Selection outline") == TimingGroup::Editor);
    CHECK(GpuTimingGroup("Resolution Scale (stretch)") == TimingGroup::Rendering);
    CHECK(GpuTimingGroup("Particles (simulate)") == TimingGroup::Particles);
    CHECK(GpuTimingGroup("Particles (draw)") == TimingGroup::Particles);
    CHECK(GpuTimingGroup("Something new") == TimingGroup::Other);
}

TEST_CASE("Timing groups: totals add the recent whole timings once; parts go with their whole")
{
    const std::vector<TimingRow> timings = {
        { "Deform", 0.3, true },
        { "Bounce light", 2.0, true },
        { "  PT: new paths", 1.2, true },   // (inside ReSTIR PT: not counted again)
        { "  PT: shade", 0.5, true },
        { "TLAS build", 0.4, false },       // (a rebuild a while ago: dimmed, not in the total)
        { "Deform refit", 0.2, true },
        { "Ocean waves", 0.1, true },
        { "Selection outline", 0.05, false },
    };
    const std::vector<TimingGroupRows> groups = GroupTimings(timings);
    REQUIRE(groups.size() == 4);   // (Rendering, Geometry, Water, Editor: none empty shown)
    CHECK(groups[0].group == TimingGroup::Rendering);
    CHECK(groups[0].rows == std::vector<size_t>{ 1, 2, 3 });
    CHECK(groups[0].total == doctest::Approx(2.0));
    CHECK(groups[1].group == TimingGroup::Geometry);
    CHECK(groups[1].rows == std::vector<size_t>{ 0, 4, 5 });
    CHECK(groups[1].total == doctest::Approx(0.5));
    CHECK(groups[1].anyRecent);
    CHECK(groups[2].group == TimingGroup::Water);
    CHECK(groups[3].group == TimingGroup::Editor);
    CHECK_FALSE(groups[3].anyRecent);
    CHECK(groups[3].total == 0.0);
    CHECK(GroupTimings({}).empty());
}

TEST_CASE("Timing groups: the GPU frame's time in no row is its total less the whole rows inside it")
{
    const std::vector<TimingRow> timings = {
        { "Primary rays, G-buffer", 3.0, true },
        { "Denoiser (plugin)", 3.2, true },
        { "  Plugin: its images (ours)", 0.7, true },    // (a part: inside the Denoiser's row)
        { "  Plugin: its work", 2.5, true },
        { "TLAS build", 1.7, false },                  // (a while ago: not this frame's)
        { "Deform", 0.3, true },
        { "UI", 0.2, true },                           // (after the GPU frame's measure ends)
        { "Selection outline", 0.4, true },
        { "Resolution Scale (stretch)", 0.03, true },
    };
    CHECK(GpuTimeInNoRow(8.0, timings) == doctest::Approx(1.5));
    CHECK(GpuTimeInNoRow(6.0, timings) == 0.0);   // (smoothed apart, the rows can pass the total: never negative)
    CHECK(IsOutsideGpuFrame("UI"));
    CHECK_FALSE(IsOutsideGpuFrame("Composite"));
}

TEST_CASE("Timing groups: the CPU's timings have groups too, the game's systems going with Game code (2026-11-16)")
{
    for (const char* name : { "Game code", "Physics", "Animation", "UI", "Navigation" })
        CHECK(CpuTimingGroupOf(name) == CpuTimingGroup::Game);
    for (const char* name : { "World transforms", "GPU scene: instance list and TLAS input", "GPU scene: moved instances",
             "GPU scene: lean upload", "Light list" })
        CHECK(CpuTimingGroupOf(name) == CpuTimingGroup::Scene);
    CHECK(CpuTimingGroupOf("Record frame") == CpuTimingGroup::Rendering);
    CHECK(CpuTimingGroupOf("Asset watch") == CpuTimingGroup::Editor);
    CHECK(CpuTimingGroupOf("Something new") == CpuTimingGroup::Other);
    CHECK(std::string(CpuTimingGroupName(CpuTimingGroup::Scene)) == "Scene");

    // The game's systems are parts of Game code: in its group, not added to its total again.
    const std::vector<TimingRow> rows = {
        { "World transforms", 0.5, true },
        { "Game code", 2.0, true },
        { "  Move", 1.5, true },
        { "  (the engine's, between systems)", 0.5, true },
        { "Record frame", 1.0, true },
        { "Physics", 0.25, true },
        { "Asset watch", 0.1, false },
    };
    const std::vector<CpuTimingGroupRows> groups = GroupCpuTimings(rows);
    REQUIRE(groups.size() == 4);
    CHECK(groups[0].group == CpuTimingGroup::Game);
    CHECK(groups[0].rows == std::vector<size_t>{ 1, 2, 3, 5 });
    CHECK(groups[0].total == doctest::Approx(2.25));
    CHECK(groups[1].group == CpuTimingGroup::Scene);
    CHECK(groups[1].total == doctest::Approx(0.5));
    CHECK(groups[2].group == CpuTimingGroup::Rendering);
    CHECK(groups[3].group == CpuTimingGroup::Editor);
    CHECK_FALSE(groups[3].anyRecent);
    CHECK(groups[3].total == 0.0);
}
