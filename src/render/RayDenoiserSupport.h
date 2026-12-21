// RayEngine - whether this GPU and driver can run RayDenoiser's network (DirectX 12: Shader Model 6.10's matrix
// operations; Vulkan: VK_KHR_cooperative_matrix, render/RayDenoiserVulkan).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <string>
#include <vector>

namespace ray
{
    // One wave matrix multiply the driver lists (D3D12's linear algebra enumeration): A x B -> sum, M x K times K x N.
    // Types as D3D12_LINEAR_ALGEBRA_DATATYPE's values (7 half, 8 float, 18 signed 8-bit, 4 signed 32-bit).
    struct MatrixShape
    {
        unsigned a = 0, b = 0, sum = 0;
        unsigned m = 0, k = 0, n = 0;
        unsigned minWave = 0, maxWave = 0;
        bool supported = false;
    };

    // One cooperative matrix multiply a Vulkan driver lists (VkCooperativeMatrixPropertiesKHR): types as
    // VkComponentTypeKHR's values (0 half, 1 float, 3 signed 8-bit, 5 signed 32-bit), scope as VkScopeKHR's (3 subgroup).
    struct VulkanMatrixShape
    {
        unsigned m = 0, n = 0, k = 0;
        unsigned a = 0, b = 0, c = 0, result = 0;
        unsigned scope = 0;
        bool saturating = false;
    };

    // The lanes a subgroup has on a Vulkan device: what it picks by itself, and from how many to how many a compute pipeline
    // can ask for (the same three where it can't be asked).
    struct VulkanLanes
    {
        unsigned usual = 0, least = 0, most = 0;

        [[nodiscard]] bool CanRun(unsigned lanes) const { return usual == lanes || (least <= lanes && lanes <= most && lanes != 0); }
        [[nodiscard]] bool AsksFor(unsigned lanes) const { return usual != lanes && CanRun(lanes); }
    };

    // What RayDenoiser's shaders (shaders/raydenoiser) need, and what the driver said.
    struct RayDenoiserSupport
    {
        bool shaderModel610 = false;
        unsigned matrixTier = 0;    // D3D12_LINEAR_ALGEBRA_TIER: 0 none, 0x10 tier 1.0
        bool vulkan = false;        // asked of a Vulkan driver (the rest of the fields as below)
        bool vulkanReady = false;   // Vulkan: the device has the cooperative matrices and 16- and 8-bit shader arithmetic on
        VulkanLanes lanes;          // Vulkan: the lanes a subgroup (the shaders are written for 32)
        bool wrongMatrices = false; // Vulkan: a driver whose matrices are reported to give wrong results (WrongMatrices)
        bool half16 = false;        // half x half -> float, 16 x 16 x 16, wave 32: the half-precision network
        bool int8 = false;          // i8 x i8 -> i32, M 16, N 16, K 16 or 32, wave 32: the 8-bit network
        unsigned int8K = 0;         // that shape's K (input channels a step): 32 if listed, else 16

        bool CanRun() const { return (vulkan ? vulkanReady && !wrongMatrices : shaderModel610 && matrixTier > 0) && half16; }
        // For the log: "can run (8-bit too)" or why not, in plain words.
        std::string Describe() const;
    };

    // From what the driver reported (no GPU: tested).
    RayDenoiserSupport PickRayDenoiserSupport(bool shaderModel610, unsigned matrixTier,
                                              const std::vector<MatrixShape>& shapes);

    // The same from a Vulkan driver's list (no GPU: tested). `ready`: the device was made with the extension and the
    // features its shaders need (render/RayDenoiserVulkan). Only subgroup tiles count, where a subgroup can have 32 lanes.
    RayDenoiserSupport PickRayDenoiserSupportVulkan(bool ready, const VulkanLanes& lanes,
                                                    const std::vector<VulkanMatrixShape>& shapes);

    // Whether a Vulkan driver (VkDriverId) lists cooperative matrices that are reported to load and store wrong: AMD's own two
    // (1 its Windows driver, 2 the open AMDVLK, one compiler behind both; github.com/GPUOpen-Drivers/AMDVLK/issues/426, an
    // RX 7600 XT, December 2026, at 64 and at 32 lanes). Not Mesa's RADV (3), what Linux distributions come with.
    bool WrongMatrices(unsigned driverId);

    // Asks the driver: DirectX 12's linear algebra queries, or Vulkan's cooperative matrix list
    // (render/RayDenoiserVulkan). A runtime or driver without the queries: nothing supported.
    RayDenoiserSupport QueryRayDenoiserSupport(nvrhi::IDevice* device);
}
