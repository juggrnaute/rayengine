// RayEngine - the lighting's final pass: puts the image together, as linear light (the post pass,
// shaders/post/Post.hlsl, exposes, blooms and tone maps it).
// Emission seen directly + diffuse and specular light (denoised or raw), each multiplied back by the
// surface reflectance it was divided by before denoising. Also draws the debug views.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/Bridge.hlsli"
#include "lighting/SpecularMotion.hlsli"
#include "lighting/FogOverPixel.hlsli"
#include "lighting/Denoising.hlsli"

// Debug views (DebugView in src/Options.h): one ingredient of the image at a time, to find out
// where noise comes from. Light views go through the post pass like the final image; the others
// (distances, roughness, the fog's spike colours) are written with alpha 0, shown as they are.
static const uint c_ViewFinal = 0;
static const uint c_ViewReflections = 1;
static const uint c_ViewReflectionsNoisy = 2;
static const uint c_ViewDiffuse = 3;
static const uint c_ViewReflectionDistance = 4;
static const uint c_ViewRoughness = 5;
static const uint c_ViewFogLight = 6;        // the fog's light only (the scene hidden)
static const uint c_ViewFogThisFrame = 7;    // the same, from this frame alone (FogPass: FOG_DEBUG_THIS_FRAME)
static const uint c_ViewFogSpikes = 8;       // FogIntegrate's spike colours, shown as they are
// What DLSS Ray Reconstruction is told (DlssInputs.hlsl, written only while it runs), as colour, to
// find where it's told something that doesn't match what the pixel shows (2026-11-11: the
// edges of what's seen through glass breaking up in motion, with DLSS-RR only). Motion: grey still,
// red and green the screen's x and y (20 pixels a frame full), magenta no history. Normals: the
// world-space normal, darker the rougher.
static const uint c_ViewDlssMotion = 9;
static const uint c_ViewDlssNormals = 10;

// What one output pixel shows (outputPixel: only for DLSS-RR's image, the one thing read at the output size), and whether
// the frosted-glass blur needs its linear colour. The light factors are written here too, at the rendered pixel.
struct Composed
{
    float4 output;
    bool frost;
};

Composed Compose(uint2 pixel, uint2 outputPixel)
{
    Composed c;
    c.frost = false;
    const uint view = g_Const.debugView;
    if (view == c_ViewDlssMotion)
    {
        const float2 m = u_DlssMotionVectors[pixel];
        c.output = float4(m.x < -1e3 ? float3(1.0, 0.0, 1.0) : float3(saturate(0.5 + m / 40.0), 0.5), 0.0);
        return c;
    }
    if (view == c_ViewDlssNormals)
    {
        const float4 nr = u_DlssNormalRoughness[pixel];
        c.output = float4(saturate(0.5 + 0.5 * nr.xyz) * (1.0 - 0.6 * saturate(nr.w)), 0.0);
        return c;
    }
    const bool fogView = view >= c_ViewFogLight && view <= c_ViewFogSpikes;
    // With DLSS Ray Reconstruction its output is the whole lit image (emission included); with
    // another denoiser the light is put back together here from its denoised diffuse and specular parts.
    const bool rr = g_Const.denoiserRR != 0;
    float3 color = view == c_ViewFinal ? SanitizeRadiance(rr ? t_DlssOutput[outputPixel].rgb : u_Lighting[pixel].rgb) : 0;

    PathSurface surface = PathGetGBufferSurface(pixel, false);
    // The light factors for RayDenoiser's option demod (Bridge.hlsli): no surface, none; the fog's transmittance below.
    // (A render pixel under several output pixels gets the same values.)
    float3 factorDiffuse = 0, factorSpecular = 0;
    float fogThrough = 1.0;
    if (PathIsSurfaceValid(surface))
    {
        float3 noisyDiffuse = u_DiffuseLighting[pixel].rgb;
        float4 noisySpecular = u_SpecularLighting[pixel];
        float3 diffuse = noisyDiffuse;
        float3 specular = noisySpecular.rgb;

        float3 diffFactor, specFactor;
        GetMaterialFactors(surface, diffFactor, specFactor);
        factorDiffuse = diffFactor;
        factorSpecular = specFactor;

        if (view == c_ViewReflections)
            color = SanitizeRadiance(specular) * specFactor;
        else if (view == c_ViewReflectionsNoisy)
            color = SanitizeRadiance(noisySpecular.rgb) * specFactor;
        else if (view == c_ViewDiffuse)
            color = SanitizeRadiance(diffuse) * diffFactor;
        else if (view == c_ViewReflectionDistance)
        {
            // 0 m black, 1 m mid grey, far white; no hit (0) shows red.
            float d = noisySpecular.w;
            c.output = float4(d > 0 ? (d / (d + 1)).xxx : float3(0.6, 0, 0), 0.0);
            return c;
        }
        else if (view == c_ViewRoughness)
        {
            c.output = float4(SurfaceRoughness(surface).xxx, 0.0);
            return c;
        }
        else if (!fogView && !rr)
            color += SanitizeRadiance(diffuse) * diffFactor + SanitizeRadiance(specular) * specFactor;
    }

    // Height fog: what's behind it dimmed by the fog between it and the camera, and the light the
    // fog scatters towards the camera added (FogOverPixel.hlsli). With DLSS Ray Reconstruction it
    // is already in its image (handed to it as its transparency layer).
    if (view == c_ViewFinal ? !rr : fogView)
    {
        const FogOverPixelResult fogged = FogOverPixel(float2(pixel) + 0.5, surface);
        fogThrough = fogged.transmittance;
        if (view == c_ViewFogSpikes)
        {
            c.output = float4(fogged.grid.rgb, 0.0);
            return c;
        }
        color = fogView ? fogged.light : color * fogged.transmittance + fogged.light;
    }

    u_CaptureDiffuseFactor[pixel] = float4(factorDiffuse, fogThrough);
    // (w: what glass or water seen first reflects of the pixel, for RayDenoiser's Gather: its reflection is in the specular
    // light, so it's divided by that as well as by the surface behind's factors (2026-12-13).)
    {
        const GlassMirrorInfo glassFirst = ReadGlassMirror(pixel);
        u_CaptureSpecularFactor[pixel] = float4(factorSpecular, glassFirst.found ? glassFirst.reflectance : 0.0);
    }
    {
        // (RayDenoiser's option specular_history: the reflection's own motion, as the research branch's capture records it.
        // No surface, the sky: the hit distance taken as endless, so it moves as a direction.)
        const bool valid = PathIsSurfaceValid(surface);
        u_SpecularMotion[pixel] = SpecularMotionAt(float2(pixel) + 0.5 + g_Const.pixelJitter,
            valid ? u_SpecularLighting[pixel].w : 65504.0, u_MotionVectors[pixel].xy, valid ? surface.viewDepth : 0.0,
            ReadGlassMirror(pixel));
    }
    c.output = float4(SanitizeRadiance(color), 1.0);
    // (The linear colour, for blurring what frosted glass shows: FrostBlur.hlsl, S5c.)
    c.frost = view == c_ViewFinal && u_Frost[pixel] > 0.0;
    return c;
}

void Write(uint2 outputPixel, Composed c)
{
    u_Output[outputPixel] = c.output;
    if (c.frost)
        u_CompositeLinear[outputPixel] = c.output;
}

// Without DLSS-RR below Native (RayDenoiser), what an output pixel shows depends only on the rendered pixel under it, so
// the work is done once a rendered pixel and written to each output pixel under it: at Performance a quarter of the
// fog and material work (2026-12-06: Composite 1.20 ms with RayDenoiser against 0.29 with DLSS-RR). LightingPass
// dispatches over the render size then, on the same condition.
bool PerRenderPixel()
{
    return g_Const.denoiserRR == 0 && any(g_Const.outputSize != g_Const.viewportSize);
}

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 id : SV_DispatchThreadID)
{
    if (PerRenderPixel())
    {
        if (any(id >= uint2(g_Const.viewportSize)))
            return;
        const Composed c = Compose(id, id);
        // (The output pixels under it, as RenderPixelOf counts them: its range in output pixels, one either side checked.)
        const float2 perPixel = g_Const.outputSize / max(g_Const.viewportSize, 1.0);
        const int2 first = int2(floor(float2(id) * perPixel)) - 1;
        const int2 last = int2(ceil(float2(id + 1) * perPixel)) + 1;
        const int2 top = int2(g_Const.outputSize) - 1;
        for (int y = max(first.y, 0); y <= min(last.y, top.y); ++y)
            for (int x = max(first.x, 0); x <= min(last.x, top.x); ++x)
                if (all(RenderPixelOf(uint2(x, y)) == id))
                    Write(uint2(x, y), c);
        return;
    }
    // Over the output; what was rendered read at the pixel under it (R4: the same at Native).
    if (any(id >= uint2(g_Const.outputSize)))
        return;
    Write(id, Compose(RenderPixelOf(id), id));
}
