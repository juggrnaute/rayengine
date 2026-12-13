// RayDenoiser's support check: what the driver lists against what its shaders need (no GPU).
#include "render/RayDenoiserSupport.h"

#include <doctest/doctest.h>

using ray::MatrixShape;
using ray::PickRayDenoiserSupport;

namespace
{
    // As the RTX 5050's developer driver 635.05 listed them (tools/speedtest, 2026-12-04), in part.
    std::vector<MatrixShape> Rtx5050()
    {
        return {
            { 7, 7, 8, 16, 16, 16, 32, 32, true },    // f16 x f16 -> f32, 16x16x16
            { 7, 7, 8, 16, 8, 16, 32, 32, true },     // f16 x f16 -> f32, 16x8x16
            { 18, 18, 4, 16, 32, 16, 32, 32, true },  // i8 x i8 -> i32, 16x32x16
        };
    }
}

TEST_CASE("RayDenoiser support: the RTX 5050's list runs both networks")
{
    const auto s = PickRayDenoiserSupport(true, 0x10, Rtx5050());
    CHECK(s.CanRun());
    CHECK(s.half16);
    CHECK(s.int8);
    CHECK(s.int8K == 32);
    CHECK(s.Describe() == "can run (half precision and 8-bit)");
}

TEST_CASE("RayDenoiser support: no Shader Model 6.10, or no matrix tier, can't run")
{
    CHECK_FALSE(PickRayDenoiserSupport(false, 0x10, Rtx5050()).CanRun());
    CHECK(PickRayDenoiserSupport(false, 0x10, Rtx5050()).Describe().find("Shader Model 6.10") != std::string::npos);
    CHECK_FALSE(PickRayDenoiserSupport(true, 0, Rtx5050()).CanRun());
}

TEST_CASE("RayDenoiser support: shapes it can't use don't count")
{
    // Wave 64 only, an unsupported flag, a float sum missing: none is the 16x16x16 half tile at wave 32.
    const std::vector<MatrixShape> other = {
        { 7, 7, 8, 16, 16, 16, 64, 64, true },
        { 7, 7, 8, 16, 16, 16, 32, 32, false },
        { 7, 7, 7, 16, 16, 16, 32, 32, true },
    };
    const auto s = PickRayDenoiserSupport(true, 0x10, other);
    CHECK_FALSE(s.half16);
    CHECK_FALSE(s.CanRun());
    CHECK_FALSE(s.int8);
}
