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

// A card whose subgroups are always this many lanes.
static ray::VulkanLanes Always(unsigned lanes) { return { lanes, lanes, lanes }; }

TEST_CASE("RayDenoiser support on Vulkan: an NVIDIA-style list at subgroup 32 runs both networks")
{
    using ray::VulkanMatrixShape;
    // Types as VkComponentTypeKHR (0 half, 1 float, 3 signed 8-bit, 5 signed 32-bit); scope 3 is the subgroup.
    const std::vector<VulkanMatrixShape> list = {
        { 16, 16, 16, 0, 0, 1, 1, 3, false },   // f16 x f16 -> f32, 16x16x16
        { 16, 16, 32, 3, 3, 5, 5, 3, false },   // i8 x i8 -> i32, 16x16x32
        { 16, 8, 16, 0, 0, 0, 0, 3, false },    // f16 -> f16, not used
    };
    const auto s = ray::PickRayDenoiserSupportVulkan(true, Always(32), list);
    CHECK(s.vulkan);
    CHECK(s.CanRun());
    CHECK(s.half16);
    CHECK(s.int8);
    CHECK(s.int8K == 32);
    CHECK(s.Describe() == "can run (half precision and 8-bit)");
}

TEST_CASE("RayDenoiser support on Vulkan: not ready, another subgroup size, or unusable tiles can't run")
{
    using ray::VulkanMatrixShape;
    const std::vector<VulkanMatrixShape> list = { { 16, 16, 16, 0, 0, 1, 1, 3, false } };
    // The device made without the extension or the 16- and 8-bit arithmetic.
    CHECK_FALSE(ray::PickRayDenoiserSupportVulkan(false, Always(32), list).CanRun());
    CHECK(ray::PickRayDenoiserSupportVulkan(false, Always(32), list).Describe().find("VK_KHR_cooperative_matrix") != std::string::npos);
    // A 64-lane subgroup: the shaders' lanes-to-pixels sums are written for 32.
    const auto wide = ray::PickRayDenoiserSupportVulkan(true, Always(64), list);
    CHECK_FALSE(wide.CanRun());
    CHECK(wide.Describe().find("64 lanes") != std::string::npos);
    // A workgroup's tile, a saturating sum, a result type other than the sum's: none is what the shaders multiply.
    const std::vector<VulkanMatrixShape> other = {
        { 16, 16, 16, 0, 0, 1, 1, 2, false },
        { 16, 16, 16, 0, 0, 1, 1, 3, true },
        { 16, 16, 16, 0, 0, 1, 0, 3, false },
    };
    CHECK_FALSE(ray::PickRayDenoiserSupportVulkan(true, Always(32), other).half16);
}

TEST_CASE("RayDenoiser support on Vulkan: an AMD-style card, 64 lanes unless asked, runs both networks at 32")
{
    using ray::VulkanLanes;
    using ray::VulkanMatrixShape;
    // What AMD's Linux driver (Mesa's RADV 25.2) lists for an RX 9070, the two our shaders use and some they don't.
    const std::vector<VulkanMatrixShape> list = {
        { 16, 16, 16, 0, 0, 0, 0, 3, false },
        { 16, 16, 16, 0, 0, 1, 1, 3, false },
        { 16, 16, 16, 3, 3, 9, 9, 3, false },
        { 16, 16, 16, 3, 3, 5, 5, 3, false },
        { 16, 16, 16, 3, 3, 5, 5, 3, true },
    };
    const auto s = ray::PickRayDenoiserSupportVulkan(true, VulkanLanes{ 64, 32, 64 }, list);
    CHECK(s.CanRun());
    CHECK(s.int8);
    CHECK(s.int8K == 16);
    CHECK(s.Describe() == "can run (half precision and 8-bit, 32 lanes asked for)");
    // The same card where a pipeline can't ask (no subgroupSizeControl): not at 64.
    CHECK_FALSE(ray::PickRayDenoiserSupportVulkan(true, Always(64), list).CanRun());

    CHECK(VulkanLanes{ 64, 32, 64 }.AsksFor(32));
    CHECK_FALSE(Always(32).AsksFor(32));   // (NVIDIA's: made as before)
    CHECK(Always(32).CanRun(32));
    CHECK(VulkanLanes{ 16, 8, 32 }.AsksFor(32));   // (Intel's, by its lanes; its tiles are another shape)
    CHECK_FALSE(VulkanLanes{ 8, 4, 16 }.CanRun(32));
    CHECK_FALSE(VulkanLanes{}.CanRun(32));   // (nothing known)
}

TEST_CASE("RayDenoiser support on Vulkan: not on AMD's own driver, whose matrices are reported wrong; Mesa's is fine")
{
    CHECK(ray::WrongMatrices(1));
    CHECK(ray::WrongMatrices(2));
    CHECK_FALSE(ray::WrongMatrices(3));   // (RADV)
    CHECK_FALSE(ray::WrongMatrices(4));   // (NVIDIA's)
    const std::vector<ray::VulkanMatrixShape> list = { { 16, 16, 16, 0, 0, 1, 1, 3, false } };
    auto s = ray::PickRayDenoiserSupportVulkan(true, { 64, 32, 64 }, list);
    REQUIRE(s.CanRun());
    s.wrongMatrices = true;
    CHECK_FALSE(s.CanRun());
    CHECK(s.Describe().find("AMD") != std::string::npos);
}
