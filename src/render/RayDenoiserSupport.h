// RayEngine - whether this GPU and driver can run RayDenoiser's network (Shader Model 6.10's matrix operations).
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

    // What RayDenoiser's shaders (shaders/raydenoiser) need, and what the driver said.
    struct RayDenoiserSupport
    {
        bool shaderModel610 = false;
        unsigned matrixTier = 0;    // D3D12_LINEAR_ALGEBRA_TIER: 0 none, 0x10 tier 1.0
        bool half16 = false;        // half x half -> float, 16 x 16 x 16, wave 32: the half-precision network
        bool int8 = false;          // i8 x i8 -> i32, M 16, N 16, K 16 or 32, wave 32: the 8-bit network
        unsigned int8K = 0;         // that shape's K (input channels a step): 32 if listed, else 16

        bool CanRun() const { return shaderModel610 && matrixTier > 0 && half16; }
        // For the log: "can run (8-bit too)" or why not, in plain words.
        std::string Describe() const;
    };

    // From what the driver reported (no GPU: tested).
    RayDenoiserSupport PickRayDenoiserSupport(bool shaderModel610, unsigned matrixTier,
                                              const std::vector<MatrixShape>& shapes);

    // Asks the D3D12 driver. Vulkan, or a D3D12 runtime or driver without the queries: nothing supported.
    RayDenoiserSupport QueryRayDenoiserSupport(nvrhi::IDevice* device);
}
