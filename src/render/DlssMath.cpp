// RayEngine - DLSS Ray Reconstruction's camera matrices.
// Copyright (c) 2026 RayEngine contributors.

#include "render/DlssMath.h"

#include "DenoiserParameters.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    float4x4 DlssWorldToView(const DlssCamera& camera)
    {
        const affine3 viewToWorld(float3x3(camera.right, camera.up, camera.forward), camera.position);
        return affineToHomogeneous(inverse(viewToWorld));
    }

    float4x4 DlssViewToClip(const DlssCamera& camera)
    {
        return perspProjD3DStyle(2.f * std::atan(camera.tanHalfFovY), camera.aspect, float(DENOISER_Z_NEAR), float(DENOISER_Z_FAR));
    }

    DlssMatrices MakeDlssMatrices(const DlssCamera& camera, const DlssCamera& previous)
    {
        DlssMatrices m;
        m.worldToView = DlssWorldToView(camera);
        m.viewToWorld = inverse(m.worldToView);
        m.viewToClip = DlssViewToClip(camera);
        m.clipToView = inverse(m.viewToClip);
        // Clip -> view -> world -> last frame's view -> last frame's clip.
        m.clipToPrevClip = m.clipToView * m.viewToWorld * DlssWorldToView(previous) * DlssViewToClip(previous);
        m.prevClipToClip = inverse(m.clipToPrevClip);
        return m;
    }

    static float Halton(uint32_t index, uint32_t base)
    {
        float result = 0.f;
        float fraction = 1.f / float(base);
        while (index > 0)
        {
            result += float(index % base) * fraction;
            index /= base;
            fraction /= float(base);
        }
        return result;
    }

    float2 DlssPixelJitter(uint32_t frameIndex, uint32_t phases)
    {
        const uint32_t i = frameIndex % std::max(phases, 1u) + 1u;   // index 0 would be the corner every time
        return float2(Halton(i, 2) - 0.5f, Halton(i, 3) - 0.5f);
    }

    uint32_t DlssJitterPhases(uint32_t renderWidth, uint32_t outputWidth)
    {
        if (renderWidth == 0 || outputWidth <= renderWidth)
            return 16u;
        const float ratio = float(outputWidth) / float(renderWidth);
        return std::max(16u, uint32_t(std::ceil(8.f * ratio * ratio - 1e-3f)));
    }

    const char* QualityResolutionName(QualityResolution mode)
    {
        switch (mode)
        {
        case QualityResolution::Quality: return "Quality";
        case QualityResolution::Balanced: return "Balanced";
        case QualityResolution::Performance: return "Performance";
        default: return "Native";
        }
    }

    float QualityResolutionScale(QualityResolution mode)
    {
        switch (mode)
        {
        case QualityResolution::Quality: return 2.f / 3.f;
        case QualityResolution::Balanced: return 0.58f;
        case QualityResolution::Performance: return 0.5f;
        default: return 1.f;
        }
    }

    uint2 ScaledRenderSize(QualityResolution mode, uint32_t outputWidth, uint32_t outputHeight)
    {
        const float scale = QualityResolutionScale(mode);
        return uint2(std::max(1u, uint32_t(std::lround(float(outputWidth) * scale))),
                     std::max(1u, uint32_t(std::lround(float(outputHeight) * scale))));
    }

    uint2 ResolutionScaledSize(uint32_t percent, uint32_t width, uint32_t height)
    {
        const uint32_t p = std::clamp(percent, kMinResolutionScale, 100u);
        if (p == 100)
            return uint2(width, height);
        return uint2(std::max(1u, uint32_t((uint64_t(width) * p + 50) / 100)), std::max(1u, uint32_t((uint64_t(height) * p + 50) / 100)));
    }

    float2 DlssJitterOffset(float2 rayOffset)
    {
        return -rayOffset;
    }

    float3 DlssProjectToPixel(const float4x4& worldToView, const float4x4& viewToClip, const float3& position, float width, float height)
    {
        const float4 clip = float4(position, 1.f) * worldToView * viewToClip;
        const float3 ndc = clip.xyz() / clip.w;
        return float3((ndc.x * 0.5f + 0.5f) * width, (0.5f - ndc.y * 0.5f) * height, ndc.z);
    }
}
