// RayEngine - DLSS Ray Reconstruction's camera matrices (docs/plans/dlss-rr.md, step R2): they
// must agree with how the renderer projects (its camera rays, motion vectors and depth), or
// DLSS-RR would follow the image wrongly.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/DlssMath.h"
#include "DenoiserParameters.h"

#include <cmath>
#include <string>

using namespace ray;
using namespace donut::math;

namespace
{
    DlssCamera LookAt(float3 position, float3 target, float tanHalfFovY, float aspect)
    {
        DlssCamera c;
        c.position = position;
        c.forward = normalize(target - position);
        c.right = normalize(cross(c.forward, float3(0.f, 1.f, 0.f)));   // as LightingPass::MakeCamera
        c.up = cross(c.right, c.forward);
        c.tanHalfFovY = tanHalfFovY;
        c.aspect = aspect;
        return c;
    }

    // The renderer's own projection (shaders: CameraDirection's inverse), in pixels from the top left.
    float2 RendererPixel(const DlssCamera& c, float3 p, float width, float height)
    {
        const float3 d = p - c.position;
        const float depth = dot(d, c.forward);
        const float x = dot(d, c.right) / (depth * c.tanHalfFovY * c.aspect);
        const float y = dot(d, c.up) / (depth * c.tanHalfFovY);
        return float2((x * 0.5f + 0.5f) * width, (0.5f - y * 0.5f) * height);
    }
}

TEST_CASE("DLSS-RR matrices: they project like the renderer, depth matches, and last frame's clip space is reached")
{
    const float W = 1600.f, H = 900.f;
    const DlssCamera now = LookAt(float3(1.f, 2.f, 10.f), float3(0.f, 1.f, 0.f), std::tan(0.5f * radians(50.f)), W / H);
    const DlssCamera before = LookAt(float3(1.3f, 2.1f, 10.4f), float3(0.2f, 1.f, 0.f), std::tan(0.5f * radians(50.f)), W / H);
    const DlssMatrices m = MakeDlssMatrices(now, before);

    for (const float3 p : { float3(0.f, 1.f, 0.f), float3(-3.f, 0.2f, -4.f), float3(2.5f, 3.f, 1.f) })
    {
        // Same pixel as the renderer's camera rays, and the hardware depth the shaders write.
        const float3 pixel = DlssProjectToPixel(m.worldToView, m.viewToClip, p, W, H);
        const float2 expected = RendererPixel(now, p, W, H);
        CHECK(pixel.x == doctest::Approx(expected.x).epsilon(1e-4));
        CHECK(pixel.y == doctest::Approx(expected.y).epsilon(1e-4));
        const float viewZ = dot(p - now.position, now.forward);
        CHECK(pixel.z == doctest::Approx(shader::DenoiserHardwareDepth(viewZ)).epsilon(1e-5));

        // clipToPrevClip takes this frame's clip position to last frame's.
        const float4 clip = float4(p, 1.f) * m.worldToView * m.viewToClip;
        const float4 prev = clip * m.clipToPrevClip;
        const float2 prevPixel = RendererPixel(before, p, W, H);
        CHECK((prev.x / prev.w * 0.5f + 0.5f) * W == doctest::Approx(prevPixel.x).epsilon(1e-3));
        CHECK((0.5f - prev.y / prev.w * 0.5f) * H == doctest::Approx(prevPixel.y).epsilon(1e-3));
        const float4 back = prev * m.prevClipToClip;
        CHECK(back.x / back.w == doctest::Approx(clip.x / clip.w).epsilon(1e-3));
    }

    // Depth: 0 at the near plane, 1 at the far one and beyond (the sky), increasing in between.
    CHECK(shader::DenoiserHardwareDepth(float(DENOISER_Z_NEAR)) == doctest::Approx(0.f));
    CHECK(shader::DenoiserHardwareDepth(1e7f) == doctest::Approx(1.f));
    CHECK(shader::DenoiserHardwareDepth(10.f) < shader::DenoiserHardwareDepth(20.f));
    // A still camera: clipToPrevClip is no change.
    const DlssMatrices still = MakeDlssMatrices(now, now);
    const float4 c = float4(0.3f, -0.2f, 0.9f, 1.f) * still.clipToPrevClip;
    CHECK(c.x / c.w == doctest::Approx(0.3f).epsilon(1e-4));
    CHECK(c.y / c.w == doctest::Approx(-0.2f).epsilon(1e-4));
}

TEST_CASE("DLSS-RR jitter: 16 different points within the pixel, spread evenly, repeating")
{
    float2 sum(0.f);
    int quadrants[4] = {};
    for (uint32_t f = 0; f < 16; ++f)
    {
        const float2 j = DlssPixelJitter(f);
        CHECK(j.x >= -0.5f);
        CHECK(j.x < 0.5f);
        CHECK(j.y >= -0.5f);
        CHECK(j.y < 0.5f);
        sum += j;
        ++quadrants[(j.x >= 0.f ? 1 : 0) + (j.y >= 0.f ? 2 : 0)];
        for (uint32_t g = 0; g < f; ++g)
            CHECK(length(DlssPixelJitter(g) - j) > 1e-3f);
        CHECK(length(DlssPixelJitter(f + 16) - j) < 1e-6f);
    }
    CHECK(std::abs(sum.x / 16.f) < 0.1f);   // centred on the pixel
    CHECK(std::abs(sum.y / 16.f) < 0.1f);
    for (int q : quadrants)
        CHECK(q >= 3);                      // every quarter of the pixel visited
}

TEST_CASE("DLSS-RR jitter offset: the image moved by it puts at the pixel's centre what the jittered ray saw")
{
    // The renderer sends each primary ray through pixel centre + rayOffset. DLSS is told how far
    // the image moved, as a projection offset (Donut's PlanarView: a clip-space translation of
    // 2 * offset / size, y flipped). Moving the image by DlssJitterOffset(rayOffset) must bring the
    // point the ray hit to the pixel's centre.
    const float W = 1280.f, H = 720.f;
    DlssCamera c;
    c.position = float3(0.f, 1.f, 5.f);
    c.forward = float3(0.f, 0.f, -1.f);
    c.right = float3(1.f, 0.f, 0.f);
    c.up = float3(0.f, 1.f, 0.f);
    c.tanHalfFovY = 0.5f;
    c.aspect = W / H;
    const float4x4 worldToView = DlssWorldToView(c);
    const float4x4 viewToClip = DlssViewToClip(c);
    for (uint32_t f = 0; f < 16; ++f)
    {
        const float2 rayOffset = DlssPixelJitter(f);
        const float2 centre(300.5f, 200.5f);   // a pixel's centre, pixels from the top left
        // The point the jittered ray hit: on the ray through centre + rayOffset, 7 m deep.
        const float2 at = centre + rayOffset;
        const float2 ndc(at.x / W * 2.f - 1.f, 1.f - at.y / H * 2.f);
        const float3 dir = c.forward + ndc.x * c.tanHalfFovY * c.aspect * c.right + ndc.y * c.tanHalfFovY * c.up;
        const float3 hit = c.position + dir * 7.f;
        // The image moved by the offset DLSS is told, as Donut applies a pixel offset.
        const float2 offset = DlssJitterOffset(rayOffset);
        const float4x4 shift = affineToHomogeneous(translation(float3(2.f * offset.x / W, -2.f * offset.y / H, 0.f)));
        const float3 seen = DlssProjectToPixel(worldToView, viewToClip * shift, hit, W, H);
        CHECK(seen.x == doctest::Approx(centre.x).epsilon(1e-4));
        CHECK(seen.y == doctest::Approx(centre.y).epsilon(1e-4));
    }
}

TEST_CASE("Quality > Resolution: NVIDIA's standard DLSS sizes, and more jitter points when enlarging")
{
    // Per side: 100%, 67%, 58%, 50% (2026-10-18).
    CHECK(QualityResolutionScale(QualityResolution::Native) == 1.f);
    CHECK(QualityResolutionScale(QualityResolution::Quality) == doctest::Approx(2.f / 3.f));
    CHECK(QualityResolutionScale(QualityResolution::Balanced) == doctest::Approx(0.58f));
    CHECK(QualityResolutionScale(QualityResolution::Performance) == doctest::Approx(0.5f));
    CHECK(std::string(QualityResolutionName(QualityResolution::Balanced)) == "Balanced");
    // The sizes in the plan's table.
    CHECK(all(ScaledRenderSize(QualityResolution::Native, 1162, 667) == uint2(1162, 667)));
    CHECK(all(ScaledRenderSize(QualityResolution::Quality, 1920, 1080) == uint2(1280, 720)));
    CHECK(all(ScaledRenderSize(QualityResolution::Quality, 1162, 667) == uint2(775, 445)));
    // Resolution Scale: the picture's size before it's stretched, 50 to 100 percent per side.
    CHECK(all(ResolutionScaledSize(100, 1162, 667) == uint2(1162, 667)));
    CHECK(all(ResolutionScaledSize(75, 1920, 1080) == uint2(1440, 810)));
    CHECK(all(ResolutionScaledSize(10, 1920, 1080) == uint2(960, 540)));    // (never below half)
    CHECK(all(ResolutionScaledSize(250, 1920, 1080) == uint2(1920, 1080)));
    CHECK(all(ResolutionScaledSize(50, 1, 1) == uint2(1, 1)));
    CHECK(all(ScaledRenderSize(QualityResolution::Balanced, 1920, 1080) == uint2(1114, 626)));
    CHECK(all(ScaledRenderSize(QualityResolution::Performance, 2560, 1440) == uint2(1280, 720)));
    CHECK(all(ScaledRenderSize(QualityResolution::Performance, 1, 1) == uint2(1, 1)));   // (never 0)

    // Jitter: 16 points at native; 8 x the upscaling squared when enlarging (Quality 18, Performance 32).
    CHECK(DlssJitterPhases(1920, 1920) == 16u);
    CHECK(DlssJitterPhases(1280, 1920) == 18u);
    CHECK(DlssJitterPhases(960, 1920) == 32u);
    CHECK(DlssJitterPhases(0, 1920) == 16u);
    // A longer sequence still stays inside the pixel and repeats after that many frames.
    for (uint32_t f = 0; f < 32; ++f)
    {
        const float2 j = DlssPixelJitter(f, 32);
        CHECK(std::abs(j.x) <= 0.5f);
        CHECK(std::abs(j.y) <= 0.5f);
        CHECK(length(DlssPixelJitter(f + 32, 32) - j) < 1e-6f);
    }
    CHECK(length(DlssPixelJitter(3) - DlssPixelJitter(3, 16)) < 1e-6f);   // (the old sequence unchanged)
}
