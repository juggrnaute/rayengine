// RayEngine - the training-data capture's file (src/capture/CaptureFile.h): a frame written and read
// back is the same, compressed or not; the header alone can be read; damaged files are refused.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include "capture/CaptureFile.h"

using namespace ray;

namespace
{
    CaptureFrame SampleFrame()
    {
        CaptureFrame frame;
        frame.kind = "inputs";
        frame.frame = 42;
        frame.time = 3.25;
        frame.eye[0] = 1.f; frame.eye[1] = 2.f; frame.eye[2] = 3.f;
        frame.forward[0] = 0.f; frame.forward[1] = 0.f; frame.forward[2] = 1.f;
        frame.jitter[0] = 0.25f; frame.jitter[1] = -0.125f;
        frame.renderSize[0] = 3; frame.renderSize[1] = 2;
        frame.outputSize[0] = 6; frame.outputSize[1] = 4;
        frame.scene = "Scenes/Test.scene";
        CaptureImage light;
        light.name = "noisy_diffuse";
        light.width = 3;
        light.height = 2;
        light.format = "RGBA16_FLOAT";
        light.bytesPerTexel = 8;
        for (uint32_t i = 0; i < 3 * 2 * 8; ++i)
            light.data.push_back(uint8_t(i * 7));
        frame.images.push_back(light);
        CaptureImage depth;
        depth.name = "view_z";
        depth.width = 3;
        depth.height = 2;
        depth.format = "R32_FLOAT";
        depth.bytesPerTexel = 4;
        depth.data.assign(3 * 2 * 4, 0);   // (all zero: compresses to almost nothing)
        frame.images.push_back(depth);
        return frame;
    }

    void CheckSame(const CaptureFrame& a, const CaptureFrame& b)
    {
        CHECK(a.kind == b.kind);
        CHECK(a.frame == b.frame);
        CHECK(a.time == doctest::Approx(b.time));
        CHECK(a.eye[2] == doctest::Approx(b.eye[2]));
        CHECK(a.jitter[1] == doctest::Approx(b.jitter[1]));
        CHECK(a.renderSize[0] == b.renderSize[0]);
        CHECK(a.outputSize[1] == b.outputSize[1]);
        CHECK(a.scene == b.scene);
        REQUIRE(a.images.size() == b.images.size());
        for (size_t i = 0; i < a.images.size(); ++i)
        {
            CHECK(a.images[i].name == b.images[i].name);
            CHECK(a.images[i].format == b.images[i].format);
            CHECK(a.images[i].width == b.images[i].width);
            CHECK(a.images[i].data == b.images[i].data);
        }
    }
}

TEST_CASE("Capture file: a frame written and read back is the same, compressed or stored as it is")
{
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "RayCaptureTest";
    std::filesystem::create_directories(dir);
    const CaptureFrame frame = SampleFrame();
    for (int level : { 3, 0 })
    {
        const std::filesystem::path path = dir / CaptureFileName("inputs", 42);
        REQUIRE(WriteCaptureFile(path, frame, level));
        CHECK(!std::filesystem::exists(path.string() + ".partial"));
        CaptureFrame read;
        REQUIRE(ReadCaptureFile(path, read));
        CheckSame(frame, read);
        REQUIRE(read.Find("view_z") != nullptr);
        CHECK(read.Find("missing") == nullptr);

        CaptureFrame headerOnly;
        REQUIRE(ReadCaptureFile(path, headerOnly, false));
        REQUIRE(headerOnly.images.size() == 2);
        CHECK(headerOnly.images[0].data.empty());
        CHECK(headerOnly.images[1].width == 3);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("Capture file: names, and what is refused")
{
    CHECK(CaptureFileName("target", 7) == "target_00007.raycap");

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "RayCaptureTestBad";
    std::filesystem::create_directories(dir);
    CaptureFrame frame = SampleFrame();
    frame.images[0].data.pop_back();   // the sizes no longer describe the bytes
    CHECK(!WriteCaptureFile(dir / "bad.raycap", frame));

    {
        std::ofstream out(dir / "notours.raycap", std::ios::binary);
        out << "something else entirely";
    }
    CaptureFrame read;
    CHECK(!ReadCaptureFile(dir / "notours.raycap", read));
    CHECK(!ReadCaptureFile(dir / "missing.raycap", read));

    // Cut short: the images aren't all there.
    REQUIRE(WriteCaptureFile(dir / "whole.raycap", SampleFrame(), 0));
    const auto size = std::filesystem::file_size(dir / "whole.raycap");
    std::filesystem::resize_file(dir / "whole.raycap", size - 5);
    CHECK(!ReadCaptureFile(dir / "whole.raycap", read));
    std::filesystem::remove_all(dir);
}

TEST_CASE("Capture file: half floats round to the nearest and come back")
{
    CHECK(CaptureFloatToHalf(1.f) == 0x3C00);
    CHECK(CaptureFloatToHalf(-2.f) == 0xC000);
    CHECK(CaptureFloatToHalf(0.f) == 0x0000);
    CHECK(CaptureFloatToHalf(65504.f) == 0x7BFF);   // the largest half
    CHECK(CaptureFloatToHalf(1e6f) == 0x7C00);      // too large: infinity
    CHECK(CaptureHalfToFloat(0x3C00) == 1.f);
    CHECK(CaptureHalfToFloat(0x0001) == doctest::Approx(5.96046448e-8f));   // the smallest subnormal
    // Every half survives the trip there and back (NaNs aside).
    for (uint32_t h = 0; h < 0x10000; ++h)
    {
        if ((h & 0x7C00u) == 0x7C00u && (h & 0x3FFu) != 0)
            continue;
        if (CaptureFloatToHalf(CaptureHalfToFloat(uint16_t(h))) != uint16_t(h))
        {
            FAIL_CHECK("half ", h, " changed on the way back");
            break;
        }
    }
    // Between two halves, the nearer wins: 1 + a quarter step rounds down, three quarters up.
    const float step = CaptureHalfToFloat(0x3C01) - 1.f;
    CHECK(CaptureFloatToHalf(1.f + step * 0.25f) == 0x3C00);
    CHECK(CaptureFloatToHalf(1.f + step * 0.75f) == 0x3C01);
    CHECK(CaptureHalfToFloat(CaptureFloatToHalf(1e-6f)) == doctest::Approx(1e-6f).epsilon(0.05));   // (a subnormal)
}
