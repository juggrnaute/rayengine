// RayEngine - whether this GPU and driver can run RayDenoiser's network (DirectX 12's matrix operations or Vulkan's
// cooperative matrices).
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserSupport.h"

#include <algorithm>


namespace ray
{
    namespace
    {
        constexpr unsigned kHalf = 7, kFloat = 8, kInt8 = 18, kInt32 = 4;
    }

    RayDenoiserSupport PickRayDenoiserSupport(bool shaderModel610, unsigned matrixTier,
                                              const std::vector<MatrixShape>& shapes)
    {
        RayDenoiserSupport s;
        s.shaderModel610 = shaderModel610;
        s.matrixTier = matrixTier;
        for (const MatrixShape& e : shapes)
        {
            if (!e.supported || e.minWave > 32 || e.maxWave < 32)
                continue;
            if (e.a == kHalf && e.b == kHalf && e.sum == kFloat && e.m == 16 && e.k == 16 && e.n == 16)
                s.half16 = true;
            if (e.a == kInt8 && e.b == kInt8 && e.sum == kInt32 && e.m == 16 && e.n == 16 && (e.k == 16 || e.k == 32))
            {
                s.int8 = true;
                s.int8K = std::max(s.int8K, e.k);   // (Conv3x3_8.hlsl is built for K 16 and 32)
            }
        }
        return s;
    }

    RayDenoiserSupport PickRayDenoiserSupportVulkan(bool ready, const VulkanLanes& lanes,
                                                    const std::vector<VulkanMatrixShape>& shapes)
    {
        // VkComponentTypeKHR to D3D12_LINEAR_ALGEBRA_DATATYPE's values, which PickRayDenoiserSupport reads.
        auto type = [](unsigned v) -> unsigned {
            switch (v)
            {
            case 0: return kHalf;
            case 1: return kFloat;
            case 3: return kInt8;
            case 5: return kInt32;
            default: return 0;
            }
        };
        std::vector<MatrixShape> list;
        for (const VulkanMatrixShape& e : shapes)
        {
            MatrixShape m;
            m.a = type(e.a);
            m.b = type(e.b);
            m.sum = type(e.c);
            m.m = e.m;
            m.k = e.k;
            m.n = e.n;
            m.minWave = m.maxWave = lanes.CanRun(32) ? 32 : lanes.usual;
            // (A subgroup's tile, the sum's type kept as it is, wrapping: what the shaders' multiply asks for.)
            m.supported = e.scope == 3 && e.result == e.c && !e.saturating && m.a && m.b && m.sum;
            list.push_back(m);
        }
        RayDenoiserSupport s = PickRayDenoiserSupport(false, 0, list);
        s.vulkan = true;
        s.vulkanReady = ready;
        s.lanes = lanes;
        return s;
    }

    bool WrongMatrices(unsigned driverId) { return driverId == 1 || driverId == 2; }

    std::string RayDenoiserSupport::Describe() const
    {
        if (CanRun())
            return std::string(int8 ? "can run (half precision and 8-bit" : "can run (half precision; no 8-bit tiles listed") +
                   (lanes.AsksFor(32) ? ", 32 lanes asked for)" : ")");
        if (vulkan)
        {
            if (!vulkanReady)
                return "can't run: the Vulkan driver has no cooperative matrices (VK_KHR_cooperative_matrix) with 16-bit "
                       "and 8-bit shader arithmetic";
            if (wrongMatrices)
                return "can't run: this AMD Vulkan driver's matrices are reported to give wrong results (DirectX 12, or on Linux "
                       "Mesa's driver, RADV, may run it)";
            if (!lanes.CanRun(32))
                return "can't run: the GPU's subgroups are " + std::to_string(lanes.usual) +
                       " lanes, and its shaders are written for 32";
            return "can't run: the Vulkan driver doesn't list the 16 x 16 x 16 half-precision tiles its shaders use";
        }
        if (!shaderModel610)
            return "can't run: the driver has no Shader Model 6.10 (NVIDIA: its developer driver for Agility SDK 1.621 "
                   "so far)";
        if (matrixTier == 0)
            return "can't run: the driver lists no matrix operations";
        return "can't run: the driver doesn't list the 16 x 16 x 16 half-precision tiles at wave 32 its shaders use";
    }
}
