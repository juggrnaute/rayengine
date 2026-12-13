// RayEngine - the camera matrices DLSS Ray Reconstruction is given each frame (through
// Streamline's common constants), without a GPU so they are tested. Row vectors (v * M), as
// Donut's math and Streamline's ("row major, left multiplication"), no jitter.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

namespace ray
{
    // A camera as the renderer has it (shader::CameraConstants' fields).
    struct DlssCamera
    {
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 right = { 1.f, 0.f, 0.f };
        donut::math::float3 up = { 0.f, 1.f, 0.f };
        donut::math::float3 forward = { 0.f, 0.f, 1.f };
        float tanHalfFovY = 0.5f;
        float aspect = 1.f;
    };

    struct DlssMatrices
    {
        donut::math::float4x4 worldToView;
        donut::math::float4x4 viewToWorld;
        donut::math::float4x4 viewToClip;       // the projection (DenoiserParameters.h's near and far)
        donut::math::float4x4 clipToView;
        donut::math::float4x4 clipToPrevClip;   // this frame's clip space to last frame's
        donut::math::float4x4 prevClipToClip;
    };

    // View space: x right, y up, z forward (where the camera looks), so view depth is z.
    [[nodiscard]] donut::math::float4x4 DlssWorldToView(const DlssCamera& camera);
    [[nodiscard]] donut::math::float4x4 DlssViewToClip(const DlssCamera& camera);
    [[nodiscard]] DlssMatrices MakeDlssMatrices(const DlssCamera& camera, const DlssCamera& previous);

    // The camera jitter for a frame (step R3): a Halton (2, 3) sequence of `phases` points, each in
    // -0.5..0.5 of a (rendered) pixel (x right, y down), evenly covering the pixel over that many frames.
    [[nodiscard]] donut::math::float2 DlssPixelJitter(uint32_t frameIndex, uint32_t phases = 16);
    // How many jitter points before the sequence repeats (R4): NVIDIA's rule, 8 times the upscaling
    // squared (every output pixel visited at a few points), and never fewer than the 16 at native.
    [[nodiscard]] uint32_t DlssJitterPhases(uint32_t renderWidth, uint32_t outputWidth);

    // Edit > Graphics Settings > Resolution (R4; 2026-10-18): render this much smaller per side and let
    // DLSS-RR enlarge it to the Scene view. NVIDIA's standard DLSS sizes.
    enum class QualityResolution : uint32_t
    {
        Native,         // 100%: DLAA, as before
        Quality,        // 67% per side (44% of the pixels)
        Balanced,       // 58% (34%)
        Performance,    // 50% (25%)
        Count,
    };
    [[nodiscard]] const char* QualityResolutionName(QualityResolution mode);
    [[nodiscard]] float QualityResolutionScale(QualityResolution mode);   // per side
    // The render size for an output size: DLSS's own choice when it gives one, else the scale above
    // (rounded, at least 1 pixel).
    [[nodiscard]] donut::math::uint2 ScaledRenderSize(QualityResolution mode, uint32_t outputWidth, uint32_t outputHeight);

    // Edit > Graphics Settings > Resolution Scale (2026-11-09): the finished picture made at
    // `percent` (50 to 100) of the window's width and height, then stretched to fill it (the game's UI
    // drawn after, at the window's own size). Stacks with the Resolution above, which is of this size.
    inline constexpr uint32_t kMinResolutionScale = 50;
    [[nodiscard]] donut::math::uint2 ResolutionScaledSize(uint32_t percent, uint32_t width, uint32_t height);

    // The jitter as DLSS wants it: how far the image moved (the projection's offset, as Donut's
    // PlanarView::SetPixelOffset applies it and NVIDIA's sample passes it), in pixels, x right,
    // y down. A ray sent `rayOffset` from the pixel's centre sees what the image moved by
    // -rayOffset would put there, so it's the opposite (2026-10-13: with +rayOffset the
    // still image "swam").
    [[nodiscard]] donut::math::float2 DlssJitterOffset(donut::math::float2 rayOffset);

    // Where a world position lands on screen (pixels from the top left, as the renderer's motion
    // vectors count them) and its hardware depth, through the given matrices.
    [[nodiscard]] donut::math::float3 DlssProjectToPixel(const donut::math::float4x4& worldToView, const donut::math::float4x4& viewToClip,
        const donut::math::float3& position, float width, float height);
}
