// RayEngine - whether this GPU and driver can run RayDenoiser's network (Shader Model 6.10's matrix operations).
// Copyright (c) 2026 RayEngine contributors.

#include "render/RayDenoiserSupport.h"

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#endif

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

    std::string RayDenoiserSupport::Describe() const
    {
        if (CanRun())
            return int8 ? "can run (half precision and 8-bit)" : "can run (half precision; no 8-bit tiles listed)";
        if (!shaderModel610)
            return "can't run: the driver has no Shader Model 6.10 (NVIDIA: its developer driver for Agility SDK 1.621 "
                   "so far)";
        if (matrixTier == 0)
            return "can't run: the driver lists no matrix operations";
        return "can't run: the driver doesn't list the 16 x 16 x 16 half-precision tiles at wave 32 its shaders use";
    }

    RayDenoiserSupport QueryRayDenoiserSupport(nvrhi::IDevice* device)
    {
#ifdef _WIN32
        if (device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return {};
        ID3D12Device* d3d = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
        if (!d3d)
            return {};
        // (Values written as numbers, with the structures as Agility SDK 1.621's d3d12.h has them: older headers
        // don't name them. 0x6A is D3D_SHADER_MODEL_6_10; feature 77 is D3D12_FEATURE_LINEAR_ALGEBRA_SUPPORT, 80
        // D3D12_FEATURE_LINEAR_ALGEBRA_OPERATION_ENUMERATION; operation 1 is the wave matrix multiply.)
        D3D12_FEATURE_DATA_SHADER_MODEL model = { D3D_SHADER_MODEL(0x6A) };
        const bool sm610 = SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) &&
                           unsigned(model.HighestShaderModel) >= 0x6Au;
        struct { UINT tier; } tier = {};
        if (FAILED(d3d->CheckFeatureSupport(D3D12_FEATURE(77), &tier, sizeof(tier))))
            return PickRayDenoiserSupport(sm610, 0, {});

        struct Entry { UINT minWave, maxWave, a, b, sum, flags, m, k, n; };
        struct Enumeration { UINT operation; UINT count; Entry* entries; };
        Enumeration list = { 1, 0, nullptr };
        std::vector<MatrixShape> shapes;
        if (SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE(80), &list, sizeof(list))) && list.count)
        {
            std::vector<Entry> entries(list.count);
            list.entries = entries.data();
            if (SUCCEEDED(d3d->CheckFeatureSupport(D3D12_FEATURE(80), &list, sizeof(list))))
                for (const Entry& e : entries)
                    shapes.push_back({ e.a, e.b, e.sum, e.m, e.k, e.n, e.minWave, e.maxWave, (e.flags & 1u) != 0 });
        }
        return PickRayDenoiserSupport(sm610, tier.tier, shapes);
#else
        (void)device;
        return {};
#endif
    }
}
