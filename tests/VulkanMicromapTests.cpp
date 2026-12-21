// RayEngine - tests: what is added to shaders and ray tracing pipelines so Vulkan knows they trace opacity micromaps
// (render/VulkanMicromaps). Whether a card then traces them faster is seen on one.
// Copyright (c) 2026 RayEngine contributors.
#include <doctest/doctest.h>

#ifdef RAY_TEST_VULKAN
#include "render/VulkanMicromaps.h"

#include <vulkan/vulkan_core.h>

#include <cstring>
#include <string>

using namespace ray;

namespace
{
    uint32_t Op(uint32_t operation, uint32_t words) { return words << 16 | operation; }

    // A module's bones: two capabilities, an extension, the memory model, and one operation.
    std::vector<uint32_t> Module(uint32_t operation)
    {
        return { 0x07230203, 0x00010600, 0, 10, 0, Op(17, 2), 1, Op(17, 2), 4472, Op(10, 2), 0, Op(14, 3), 0, 1, Op(operation, 2), 7 };
    }
}

TEST_CASE("Vulkan micromaps: a shader that traces rays declares them, after its capabilities and before its extensions")
{
    for (const uint32_t operation : { 4445u, 4473u, 5260u })   // (a pipeline's ray, a ray query, a reordered ray)
    {
        const std::vector<uint32_t> before = Module(operation);
        const std::vector<uint32_t> after = WithMicromapsDeclared(before.data(), before.size());
        REQUIRE(after.size() == before.size() + 2 + 8);
        CHECK(std::vector<uint32_t>(after.begin(), after.begin() + 9) == std::vector<uint32_t>(before.begin(), before.begin() + 9));
        CHECK(after[9] == Op(17, 2));
        CHECK(after[10] == 5381);
        CHECK(after[11] == Op(10, 8));
        CHECK(std::string(reinterpret_cast<const char*>(&after[12])) == "SPV_EXT_opacity_micromap");
        CHECK(std::vector<uint32_t>(after.begin() + 19, after.end()) == std::vector<uint32_t>(before.begin() + 9, before.end()));
        // Once is enough.
        CHECK(WithMicromapsDeclared(after.data(), after.size()).empty());
    }
}

TEST_CASE("Vulkan micromaps: other shaders, and what isn't a whole shader, are left alone")
{
    const std::vector<uint32_t> plain = Module(61);   // (a load)
    CHECK(WithMicromapsDeclared(plain.data(), plain.size()).empty());
    std::vector<uint32_t> cut = Module(4473);
    cut.pop_back();
    CHECK(WithMicromapsDeclared(cut.data(), cut.size()).empty());
    std::vector<uint32_t> other = Module(4473);
    other[0] = 0x43425844;   // (DirectX's)
    CHECK(WithMicromapsDeclared(other.data(), other.size()).empty());
    CHECK(WithMicromapsDeclared(nullptr, 0).empty());
}

TEST_CASE("Vulkan micromaps: a pipeline allows them in the newer list of flags too, where there is one")
{
    VkRayTracingPipelineCreateInfoKHR info{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
    AllowMicromaps(info);
    CHECK(info.flags == VK_PIPELINE_CREATE_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT);

    VkPipelineCreateFlags2CreateInfo newer{ VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO };
    newer.flags = VK_PIPELINE_CREATE_2_RAY_TRACING_ALLOW_SPHERES_AND_LINEAR_SWEPT_SPHERES_BIT_NV;
    VkRayTracingPipelineClusterAccelerationStructureCreateInfoNV clusters{ VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CLUSTER_ACCELERATION_STRUCTURE_CREATE_INFO_NV };
    clusters.pNext = &newer;
    info = { VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR };
    info.pNext = &clusters;
    AllowMicromaps(info);
    CHECK(newer.flags == (VK_PIPELINE_CREATE_2_RAY_TRACING_ALLOW_SPHERES_AND_LINEAR_SWEPT_SPHERES_BIT_NV
        | VK_PIPELINE_CREATE_2_RAY_TRACING_OPACITY_MICROMAP_BIT_EXT));
}
#endif
