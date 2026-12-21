// RayEngine - the Stats panel's Memory list (GpuMemoryTally): texture sizes from their descriptions,
// which images count as screen-sized, and how the kinds and their lines are ordered. The sizes the
// graphics API gives need a GPU and are checked by running the engine.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "stats/VideoMemoryHeaps.h"
#include "stats/EngineStats.h"
#include "stats/GpuMemoryTally.h"

#include <json/json.h>

using namespace ray;

TEST_CASE("Memory: a texture's size counts every mip, every slice, and compressed blocks")
{
    nvrhi::TextureDesc desc;
    desc.width = 256;
    desc.height = 128;
    desc.format = nvrhi::Format::RGBA8_UNORM;
    CHECK(TextureBytes(desc) == 256u * 128u * 4u);

    // With mips: each half the last, down to 1 x 1 (256x128, 128x64, ... 2x1, 1x1).
    desc.mipLevels = 9;
    uint64_t expected = 0;
    for (uint32_t mip = 0; mip < 9; ++mip)
        expected += uint64_t(std::max(256u >> mip, 1u)) * std::max(128u >> mip, 1u) * 4u;
    CHECK(TextureBytes(desc) == expected);

    // BC7: 16 bytes per 4 x 4 block, a block at least however small the mip.
    nvrhi::TextureDesc bc7;
    bc7.width = 1024;
    bc7.height = 1024;
    bc7.format = nvrhi::Format::BC7_UNORM;
    CHECK(TextureBytes(bc7) == 1024u * 1024u);   // a byte a texel
    bc7.width = bc7.height = 2;
    CHECK(TextureBytes(bc7) == 16u);

    // Arrays count each slice; a volume its depth.
    nvrhi::TextureDesc array;
    array.width = array.height = 64;
    array.arraySize = 6;
    array.format = nvrhi::Format::R16_FLOAT;
    array.dimension = nvrhi::TextureDimension::Texture2DArray;
    CHECK(TextureBytes(array) == 64u * 64u * 2u * 6u);
    nvrhi::TextureDesc volume;
    volume.width = volume.height = 32;
    volume.depth = 16;
    volume.format = nvrhi::Format::RGBA16_FLOAT;
    volume.dimension = nvrhi::TextureDimension::Texture3D;
    CHECK(TextureBytes(volume) == 32u * 32u * 16u * 8u);
}

TEST_CASE("Memory: images the size of the view, the rendered picture or half of one count as screen-sized")
{
    const GpuMemoryTally tally(nullptr, { { 1920, 1080 }, { 961, 541 } });
    CHECK(tally.IsScreenSized(1920, 1080));
    CHECK(tally.IsScreenSized(960, 540));     // half the view
    CHECK(tally.IsScreenSized(961, 541));     // the rendered size (DLSS's input)
    CHECK(tally.IsScreenSized(481, 271));     // half of that, rounded up
    CHECK_FALSE(tally.IsScreenSized(1024, 1024));
    CHECK_FALSE(tally.IsScreenSized(1920, 540));
    // A size not known yet (0 x 0) matches nothing.
    const GpuMemoryTally unknown(nullptr, { { 0, 0 } });
    CHECK_FALSE(unknown.IsScreenSized(0, 0));
}

TEST_CASE("Memory: kinds in the panel's order, their lines merged by name and biggest first")
{
    GpuMemoryTally tally(nullptr, {});
    tally.AddBytes(memory::kWater, "Waves", 100);
    tally.AddBytes(memory::kTextures, "Rock.png", 10);
    tally.AddBytes(memory::kTextures, "Sand.png", 30);
    tally.AddBytes(memory::kTextures, "Rock.png", 25);   // a second of the same name: one line
    tally.AddBytes(memory::kMeshes, "Empty", 0);         // nothing: no line, no kind
    tally.AddBytes("Something new", "Thing", 5);         // a kind not in the list: after the others

    const std::vector<MemoryGroup> groups = tally.Sorted();
    REQUIRE(groups.size() == 3);
    CHECK(groups[0].name == memory::kTextures);
    CHECK(groups[1].name == memory::kWater);
    CHECK(groups[2].name == "Something new");
    REQUIRE(groups[0].items.size() == 2);
    CHECK(groups[0].items[0].name == "Rock.png");
    CHECK(groups[0].items[0].bytes == 35);
    CHECK(groups[0].items[1].name == "Sand.png");
    CHECK(groups[0].bytes == 65);
    CHECK(tally.Total() == 170);
    CHECK(tally.ScreenTotal() == 0);
}

TEST_CASE("Memory: what isn't counted is the driver's total less the list, and the stats file holds the list")
{
    EngineStats stats;
    stats.gpuMemoryKnown = true;
    stats.gpuUsedBytes = 1000;
    stats.memoryCounted = 700;
    stats.memoryScreen = 200;
    CHECK(UncountedBytes(stats) == 300);
    stats.memoryCounted = 1200;   // (the driver's figure lags a moment behind)
    CHECK(UncountedBytes(stats) == 0);
    stats.gpuMemoryKnown = false;
    CHECK(UncountedBytes(stats) == 0);

    stats.gpuMemoryKnown = true;
    stats.memoryCounted = 700;
    stats.memoryGroups = { { "Textures", 700, 200, { { "Rock.png", 500, false }, { "Lighting", 200, true } } } };
    Profiler profiler(nullptr);
    Json::Value root;
    Json::Reader().parse(FormatStatsJson(stats, profiler), root);
    const Json::Value& memory = root["memory"];
    CHECK(memory["countedBytes"].asUInt64() == 700);
    CHECK(memory["uncountedBytes"].asUInt64() == 300);
    CHECK(memory["screenSizedBytes"].asUInt64() == 200);
    REQUIRE(memory["groups"].size() == 1);
    CHECK(memory["groups"][0]["name"].asString() == "Textures");
    CHECK(memory["groups"][0]["items"][1]["screenSized"].asBool());
}

TEST_CASE("Video memory on Vulkan: the heaps on the card added up, the computer's left out")
{
    uint64_t used = 1, budget = 1;
    // A card listed in two parts, and the computer's memory.
    CHECK(SumVideoMemory({ { true, 3000, 11000 }, { false, 500, 32000 }, { true, 20, 200 } }, used, budget));
    CHECK(used == 3020);
    CHECK(budget == 11200);
    // Nothing on the card, or a driver that gives no figures: not known, not "0 of 0".
    CHECK_FALSE(SumVideoMemory({ { false, 500, 32000 } }, used, budget));
    CHECK_FALSE(SumVideoMemory({ { true, 0, 0 } }, used, budget));
    CHECK_FALSE(SumVideoMemory({}, used, budget));
    CHECK(used == 0);
    CHECK(budget == 0);
}
