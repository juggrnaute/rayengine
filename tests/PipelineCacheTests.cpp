// RayEngine - the file the graphics card's own versions of the shaders are kept in (src/render/PipelineCacheFile.h).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/PipelineCacheFile.h"

#include <cstring>
#include <fstream>

using namespace ray;
namespace fs = std::filesystem;

namespace
{
    PipelineCacheOwner Card()
    {
        PipelineCacheOwner card;
        card.vendor = 0x10de;
        card.device = 0x28a0;
        for (size_t i = 0; i < 16; ++i)
            card.driver[i] = uint8_t(i * 7 + 1);
        return card;
    }

    // As a driver hands it over: Vulkan's header, then its own bytes.
    std::vector<uint8_t> Data(const PipelineCacheOwner& card, size_t bytes)
    {
        std::vector<uint8_t> data(32 + bytes);
        const uint32_t head[4] = { 32, 1, card.vendor, card.device };
        std::memcpy(data.data(), head, 16);
        std::memcpy(data.data() + 16, card.driver.data(), 16);
        for (size_t i = 0; i < bytes; ++i)
            data[32 + i] = uint8_t(i * 31 + (i >> 8));
        return data;
    }

    struct Folder
    {
        fs::path path = fs::temp_directory_path() / "RayEnginePipelineCacheTest";
        Folder() { fs::remove_all(path); }
        ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    };
}

TEST_CASE("Pipeline cache: what was written comes back, in a folder made for it")
{
    const Folder folder;
    const PipelineCacheOwner card = Card();
    CHECK(PipelineCacheFileName(card) == "Pipelines-10de-28a0.bin");
    const fs::path file = folder.path / "a" / PipelineCacheFileName(card);
    std::string why = "x";
    CHECK(ReadPipelineCache(file, card, why).empty());
    CHECK(why.empty());   // (no file: nothing wrong)
    for (size_t bytes : { size_t(0), size_t(5), size_t(100003) })
    {
        const std::vector<uint8_t> data = Data(card, bytes);
        REQUIRE(WritePipelineCache(file, data));
        CHECK(ReadPipelineCache(file, card, why) == data);
        CHECK(why.empty());
    }
    CHECK_FALSE(fs::exists(folder.path / "a" / "Pipelines-10de-28a0.bin.new"));
    CHECK_FALSE(WritePipelineCache(file, {}));
}

TEST_CASE("Pipeline cache: never handed to another driver or card, nor when a byte is wrong")
{
    const Folder folder;
    const PipelineCacheOwner card = Card();
    const fs::path file = folder.path / "kept.bin";
    REQUIRE(WritePipelineCache(file, Data(card, 5000)));
    std::string why;
    PipelineCacheOwner updated = card;
    updated.driver[3] ^= 1;
    CHECK(ReadPipelineCache(file, updated, why).empty());
    CHECK(why == "it's another driver's");
    PipelineCacheOwner other = card;
    other.device = 0x2782;
    CHECK(ReadPipelineCache(file, other, why).empty());
    CHECK(why == "it's another driver's");

    {
        std::fstream change(file, std::ios::in | std::ios::out | std::ios::binary);
        change.seekp(3000);
        change.put('\x55');
    }
    CHECK(ReadPipelineCache(file, card, why).empty());
    CHECK(why == "it's damaged");
    fs::resize_file(file, 2000);
    CHECK(ReadPipelineCache(file, card, why).empty());
    CHECK(why == "it isn't whole");
    fs::resize_file(file, 7);
    CHECK(ReadPipelineCache(file, card, why).empty());
    CHECK(why == "it isn't whole");
}
