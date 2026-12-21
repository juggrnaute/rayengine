// RayEngine - RayDenoiser in the renderer (docs/plans/raydenoiser-engine.md, step 4): the renderer's images into
// RayDenoiser's inputs (Gather), and its picture back into the renderer's output (Show). Gather reads them as the
// training captures stored them (src/ViewerCapture.cpp on the research branch): the picture without a denoiser, the
// G-buffer's diffuse albedo (its first three halves), its shaded normal made unit length (no surface: 0), the depth
// along the view and the motion. Below Native (Performance), RayDenoiser works at the render size: the composite
// read at one output pixel of each rendered pixel, as the training's tools do.
// Copyright (c) 2026 RayEngine contributors.

#include "Platform.hlsli"   // (push constants on both graphics APIs)

struct RendererConstants
{
    uint Width;          // the render size: RayDenoiser's
    uint Height;
    uint OutputWidth;    // the output's (twice each way at Performance)
    uint OutputHeight;
    float PixelAngle;    // a rendered pixel's height as an angle, radians (2 tan(fov / 2) / Height): option footprint_inputs
    uint GlassOutOfFactor; // 1: the check (Tests 65536): glass or water seen first left out of the light's factors, as before
};

// (Vulkan allows one block of push constants an entry point: Upscale_main's is g_Upscale, compiled with
// RAY_UPSCALE_PASS, Shaders.cfg; it reads nothing of g_Renderer.)
#if RAY_UPSCALE_PASS
ConstantBuffer<RendererConstants> g_Renderer : register(b0);
#else
RAY_PUSH_CONSTANT ConstantBuffer<RendererConstants> g_Renderer : register(b0);
#endif

Texture2D<float4> t_Noisy : register(t0);           // the composite with no denoiser: light, linear
Texture2D<uint4> t_GBufferDiffuse : register(t1);   // PackDiffuse: the albedo's r, g in x; b in y's low half
Texture2D<float4> t_GBufferNormal : register(t2);   // xyz the shaded normal (lengthened by the lift), w roughness
Texture2D<float> t_ViewZ : register(t3);
Texture2D<float4> t_Motion : register(t4);          // xy pixels to last frame, z the depth's change
ByteAddressBuffer Picture : register(t5);           // 4 halves a pixel: light rgb, 1 (RayDenoiserTemporal::Picture)

// The picture's light at pixel `index` (y x width + x).
float3 PictureLight(uint index)
{
    const uint2 w = Picture.Load2(index * 8);
    return float3(f16tof32(w.x & 0xffffu), f16tof32(w.x >> 16), f16tof32(w.y & 0xffffu));
}
Texture2D<uint4> t_GBufferSpecular : register(t8);  // PackSpecular: the F0's r, g in x; b in y's low half
Texture2D<float4> t_DiffuseLighting : register(t9); // the noisy diffuse light; w: how far its first bounce went
Texture2D<float4> t_SpecularLighting : register(t10); // the same, specular
Texture2D<float4> t_DiffuseFactor : register(t11);   // the light factors (Composite.hlsl): rgb the diffuse's, w the fog's
Texture2D<float4> t_SpecularFactor : register(t12);  // transmittance; rgb the specular's
Texture2D<float2> t_SpecularMotion : register(t13);  // where what the pixel reflects was last frame, pixels (option
                                                     // specular_history; (-1e4, -1e4): not on screen)
RWByteAddressBuffer Inputs : register(u0);          // 8 float4s a pixel (RayDenoiserTemporal::Inputs)
RWTexture2D<float4> u_Output : register(u1);

// As lighting/Bridge.hlsli's RenderPixelOf: the rendered pixel an output pixel shows.
uint2 RenderPixelOf(uint2 outputPixel)
{
    const float2 scale = float2(g_Renderer.Width, g_Renderer.Height) / float2(g_Renderer.OutputWidth, g_Renderer.OutputHeight);
    return min(uint2((float2(outputPixel) + 0.5) * scale), uint2(g_Renderer.Width - 1, g_Renderer.Height - 1));
}

// An output pixel that shows a rendered pixel (tools/denoiser/features.py's render_pixels_of): the composite at the
// output size holds each rendered pixel over the output pixels under it.
uint2 OutputPixelOf(uint2 renderPixel)
{
    const float2 scale = float2(g_Renderer.OutputWidth, g_Renderer.OutputHeight) / float2(g_Renderer.Width, g_Renderer.Height);
    return min(uint2((float2(renderPixel) + 0.5) * scale), uint2(g_Renderer.OutputWidth - 1, g_Renderer.OutputHeight - 1));
}

#include "Gather.hlsli"

[numthreads(8, 8, 1)]
void Gather_main(uint3 id : SV_DispatchThreadID)
{
    const uint2 p = id.xy;
    if (p.x >= g_Renderer.Width || p.y >= g_Renderer.Height)
        return;
    float4 parts[8];
    GatherParts(p, OutputPixelOf(p), g_Renderer.PixelAngle, g_Renderer.GlassOutOfFactor == 0, parts);
    const uint at = (p.y * g_Renderer.Width + p.x) * 128;
    [unroll] for (uint k = 0; k < 8; ++k)
        Inputs.Store4(at + k * 16, asuint(parts[k]));
}

[numthreads(8, 8, 1)]
// A thread an output pixel. Below Native each rendered pixel fills the output pixels under it, as the picture shows
// with no denoiser: blocky until the enlarging and anti-aliasing (step 6) replaces this.
void Show_main(uint3 id : SV_DispatchThreadID)
{
    const uint2 q = id.xy;
    if (q.x >= g_Renderer.OutputWidth || q.y >= g_Renderer.OutputHeight)
        return;
    const uint2 p = RenderPixelOf(q);
    const float3 light = PictureLight(p.y * g_Renderer.Width + p.x);
    u_Output[q] = float4(min(light, 65504.0), 1.0);   // (stays finite in the half-precision output)
}

// ---------------------------------------------------------------------------------------------------------------------
// Upscale: below Native, RayDenoiser's picture enlarged and anti-aliased over frames (docs/plans/raydenoiser-engine.md,
// step 6), as tools/denoiser/upsample.py (the research branch, variant A) does it, written from published sources:
// each output pixel gathers this frame's 3 x 3 rendered pixels around it, each weighted by how close its sample landed
// (Yang et al. 2009, "Amortized supersampling"), with a history kept at the output size, moved along the motion and
// tested on depth (Nehab et al. 2007, reverse reprojection), held within what this frame's samples around it span so it
// can't ghost (Karis 2014, "High quality temporal supersampling"). A thread an output pixel.

struct UpscaleConstants
{
    uint Width;          // the render size
    uint Height;
    uint OutputWidth;
    uint OutputHeight;
    float JitterX;       // where this frame's samples landed in their pixels (0 for a network trained on pixel centres)
    float JitterY;
    float Sharpness;     // a sample's weight: exp(-d^2 / (2 s^2)), d in output pixels
    float HistoryCap;    // the history counts at most as this many frames
    float Floor;         // a little of the plain enlarged picture always
    uint Restart;        // 1: no history
};

#if RAY_UPSCALE_PASS
RAY_PUSH_CONSTANT ConstantBuffer<UpscaleConstants> g_Upscale : register(b1);
#else
ConstantBuffer<UpscaleConstants> g_Upscale : register(b1);
#endif
ByteAddressBuffer FrameInputs : register(t6);       // RayDenoiserTemporal::Inputs: depth in part 0's w, motion in part 3
ByteAddressBuffer UpscaleHistory : register(t7);    // 8 floats an output pixel: light rgb, weight, depth, 3 spare
RWByteAddressBuffer NewUpscaleHistory : register(u2);

float3 PictureAt(int2 p)
{
    const uint2 c = uint2(clamp(p, int2(0, 0), int2(g_Upscale.Width - 1, g_Upscale.Height - 1)));
    return PictureLight(c.y * g_Upscale.Width + c.x);
}

float4 HistoryAt(uint2 q, uint part) { return asfloat(UpscaleHistory.Load4(((q.y * g_Upscale.OutputWidth + q.x) * 2 + part) * 16)); }

[numthreads(8, 8, 1)]
void Upscale_main(uint3 id : SV_DispatchThreadID)
{
    const uint2 q = id.xy;
    if (q.x >= g_Upscale.OutputWidth || q.y >= g_Upscale.OutputHeight)
        return;
    const float2 size = float2(g_Upscale.Width, g_Upscale.Height);
    const float2 outSize = float2(g_Upscale.OutputWidth, g_Upscale.OutputHeight);
    const float2 s = outSize / size;                     // output pixels a rendered pixel
    const float2 o = float2(q) + 0.5;                    // this output pixel's centre
    const int2 r = int2(min(floor(o / s), size - 1.0));  // the rendered pixel under it

    float3 total = 0.0, low = 1e30, high = -1e30;
    float weights = 0.0;
    [unroll] for (int dy = -1; dy <= 1; ++dy)
        [unroll] for (int dx = -1; dx <= 1; ++dx)
        {
            const int2 n = clamp(r + int2(dx, dy), int2(0, 0), int2(size) - 1);
            const float3 sample = PictureAt(n);
            const float2 landed = (float2(n) + 0.5 + float2(g_Upscale.JitterX, g_Upscale.JitterY)) * s;
            const float2 d = landed - o;
            const float w = exp(-dot(d, d) / (2.0 * g_Upscale.Sharpness * g_Upscale.Sharpness));
            total += sample * w;
            weights += w;
            low = min(low, sample);
            high = max(high, sample);
        }
    // (The plain enlarged picture: bilinear, pixel centres aligned, as PyTorch's interpolate without align_corners.)
    const float2 src = clamp(o / s - 0.5, 0.0, size - 1.0);
    const int2 a = int2(floor(src));
    const int2 b = min(a + 1, int2(size) - 1);
    const float2 f = src - float2(a);
    const float3 plain = lerp(lerp(PictureAt(a), PictureAt(int2(b.x, a.y)), f.x),
                              lerp(PictureAt(int2(a.x, b.y)), PictureAt(b), f.x), f.y);

    const uint pixel = uint(r.y) * g_Upscale.Width + uint(r.x);
    const float depth = asfloat(FrameInputs.Load((pixel * 8 + 0) * 16 + 12));
    float3 history = 0.0;
    float kept = 0.0;
    if (g_Upscale.Restart == 0)
    {
        const float3 motion = asfloat(FrameInputs.Load3((pixel * 8 + 3) * 16));
        const float2 c = o + motion.xy * s - 0.5;        // last frame's place, in output pixels (corners aligned)
        const float2 top = outSize - 1.0;
        const float2 p = clamp(c, 0.0, top);             // (grid_sample's border)
        const uint2 h0 = uint2(floor(p));
        const uint2 h1 = min(h0 + 1, uint2(top));
        const float2 g = p - floor(p);
        const float4 x00 = HistoryAt(h0, 0), x10 = HistoryAt(uint2(h1.x, h0.y), 0);
        const float4 x01 = HistoryAt(uint2(h0.x, h1.y), 0), x11 = HistoryAt(h1, 0);
        const float4 moved = lerp(lerp(x00, x10, g.x), lerp(x01, x11, g.x), g.y);
        const float was = HistoryAt(uint2(round(p)), 1).x;   // (its depth: the nearest, not blended)
        const float expected = depth + motion.z;
        const bool inside = all(c >= 0.0) && all(c <= top);
        const bool agrees = abs(was - expected) <= 0.05 * max(expected, 1e-3);
        kept = inside && agrees ? moved.w : 0.0;
        history = clamp(moved.rgb, low, high);
    }
    const float3 light = (history * kept + total + plain * g_Upscale.Floor) / (kept + weights + g_Upscale.Floor);
    const uint at = (q.y * g_Upscale.OutputWidth + q.x) * 32;
    NewUpscaleHistory.Store4(at, asuint(float4(light, min(kept + weights, g_Upscale.HistoryCap))));
    NewUpscaleHistory.Store4(at + 16, asuint(float4(depth, 0.0, 0.0, 0.0)));
    u_Output[q] = float4(min(light, 65504.0), 1.0);
}

// ---------------------------------------------------------------------------------------------------------------------
// FsrInputs: below Native with the enlarging set to AMD FidelityFX Super Resolution 3.1 (render/FsrUpscaler), its three
// images at the render size: RayDenoiser's picture, the depth as FSR wants it (inverted with no far plane: near over the
// view depth, 0 for the sky and where nothing was hit) and the motion as it is (rendered pixels to last frame, without
// the jitter: FSR's own layout). A thread a rendered pixel.

static const float kFsrNear = 0.1;   // (FsrUpscaler::kNear)

RWTexture2D<float4> u_FsrColour : register(u3);
RWTexture2D<float> u_FsrDepth : register(u4);
RWTexture2D<float2> u_FsrMotion : register(u5);

[numthreads(8, 8, 1)]
void FsrInputs_main(uint3 id : SV_DispatchThreadID)
{
    const uint2 p = id.xy;
    if (p.x >= g_Renderer.Width || p.y >= g_Renderer.Height)
        return;
    const float3 light = PictureLight(p.y * g_Renderer.Width + p.x);
    u_FsrColour[p] = float4(clamp(light, 0.0, 65504.0), 1.0);
    const float z = t_ViewZ[p];
    u_FsrDepth[p] = z > kFsrNear ? kFsrNear / z : (z > 0.0 ? 1.0 : 0.0);
    const float2 motion = t_Motion[p].xy;
    u_FsrMotion[p] = all(isfinite(motion)) ? clamp(motion, -32768.0, 32768.0) : float2(0.0, 0.0);
}
