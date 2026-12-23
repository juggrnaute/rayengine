// RayEngine - materials' property values on the GPU (step S2 of docs/plans/master-shaders.md):
// one block of SURFACE_BLOCK_BYTES per material, after the engine's own block (Time; SurfaceTime)
// the scene's Surface Effect's (SURFACE_EFFECT_BLOCK), the Sky's (SKY_BLOCK), the compute passes' textures (COMPUTE_BLOCK)
// and the Fog's Shader's (VOLUME_BLOCK),
// at the material's number (Donut's materialID; SurfaceBlockOf),
// laid out by src/assets/SurfaceShaders.cpp from the shader's header. Word 0 is the shader's
// number, word 1 the material's Alpha Clip (Cutout; 0 when opaque; its sign the material's Ignore Surface Effect); then each property in header order (a colour three words, everything else one; a
// texture its bindless index, -1 for none). The generated file binds the shaders' property names
// to these reads, so a shader only ever sees its names.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SURFACE_PROPERTIES_HLSLI
#define RAY_SURFACE_PROPERTIES_HLSLI

#define SURFACE_BLOCK_WORDS 128   // (src/assets/SurfaceShaders.h, kSurfaceBlockWords)
#define SURFACE_BLOCK_BYTES (SURFACE_BLOCK_WORDS * 4)

ByteAddressBuffer t_SurfaceProperties : register(t17);

// The block of the material being shaded (each thread its own copy), set by EvaluateSurfaceShader.
static uint s_SurfaceBlock;

// Where material `material`'s block starts: after the engine's block, the Surface Effect's, the Sky's,
// the compute passes' textures and the Fog's Shader's.
uint SurfaceBlockOf(uint material) { return (material + 5) * SURFACE_BLOCK_BYTES; }

// The scene's Surface Effect (surface effects, 2026-11-26; the Surface Effect component): a shader of
// the project's (`model SurfaceEffect`) run after every surface's own, on what that worked out. Its block
// is the one after the engine's (src/assets/SurfaceShaders.h, kSurfaceEffectOffset): its shader's
// number in word 0 (SURFACE_EFFECT_NONE: no effect on), then its settings as a material's.
#define SURFACE_EFFECT_BLOCK SURFACE_BLOCK_BYTES
#define SURFACE_EFFECT_NONE 0xFFFFFFFFu
uint SurfaceEffectShader() { return t_SurfaceProperties.Load(SURFACE_EFFECT_BLOCK); }

// The Sky's shader's settings (sky detail, 2026-11-26): the block after the Surface Effect's
// (src/assets/SurfaceShaders.h, kSkyBlockOffset). In the scene's buffer, word 0 is the shader's number
// when it has a SkyDetail function (`detail` on its [Shader] line), SKY_DETAIL_NONE otherwise; in the
// sky pass's own buffer it is the block its Sky function reads.
#define SKY_BLOCK (2 * SURFACE_BLOCK_BYTES)
#define SKY_DETAIL_NONE 0xFFFFFFFFu
uint SkyDetailShader() { return t_SurfaceProperties.Load(SKY_BLOCK); }

// The project's Compute Passes' textures (decision 0024): the block after the Sky's
// (src/assets/SurfaceShaders.h, kComputeBlockOffset), a word each, its bindless index (-1 while it
// isn't made). ComputeTexture(Name) reads it (surface/Compute.hlsli).
#define COMPUTE_BLOCK (3 * SURFACE_BLOCK_BYTES)

// The Fog's Shader (a Volume shader, decision 0025): the block after the compute passes'
// (src/assets/SurfaceShaders.h, kVolumeBlockOffset), its number in word 0, then its settings as a
// material's. Read only while the fog has one (FogConstants.shaded; fog/FogShader.hlsli).
#define VOLUME_BLOCK (4 * SURFACE_BLOCK_BYTES)

// A decal's shape from its map's alpha, for decal shaders (`model Decal`): the alpha as it is on a
// Blend material (a stain painted with soft edges), or solid over the material's Alpha Clip and
// absent under it on a Cutout one (a map made as a cutout, whose alpha is often uneven inside its
// shape): a crisp edge, a little soft so it doesn't crawl. (The Alpha Clip is the block's word 1,
// as a Cutout surface's: 0 for Blend.)
float DecalShape(float alpha)
{
    const float clip = abs(asfloat(t_SurfaceProperties.Load(s_SurfaceBlock + 4)));
    return clip > 0.0 ? smoothstep(clip - 0.04, clip + 0.04, alpha) : alpha;
}

// Seconds since the editor started (frozen while the reference path tracer accumulates; 1/60 s a
// frame when headless): SurfaceInput.time, for a Deform's or a pattern's own time. (The engine's
// block, surface/EngineBlock.h, word 0.)
float SurfaceTime() { return asfloat(t_SurfaceProperties.Load(0)); }
// Last frame's time (where things were, for motion vectors: a Deform's `input.time` is this when
// the engine works out last frame's place). (The engine's block, word 1.)
float SurfacePreviousTime() { return asfloat(t_SurfaceProperties.Load(4)); }

// The scene's Wind, as its component sets it: what WindAt (surface/Wind.hlsli) reads. (The engine's
// block, words 4 to 11.)
struct WindSettings
{
    float3 direction;   // the way it blows, level, unit length (0: no wind)
    float strength;
    float gustStrength;
    float gustSize;     // metres
    float gustSpeed;    // metres a second
    float turbulence;   // 0 to 1
};
// The scene's Wind now (its fields above; strength 0 and direction 0 with no Wind on).
WindSettings SurfaceWind()
{
    WindSettings w;
    w.direction = asfloat(t_SurfaceProperties.Load3(16));
    w.strength = asfloat(t_SurfaceProperties.Load(28));
    w.gustStrength = asfloat(t_SurfaceProperties.Load(32));
    w.gustSize = max(asfloat(t_SurfaceProperties.Load(36)), 0.5);
    w.gustSpeed = asfloat(t_SurfaceProperties.Load(40));
    w.turbulence = asfloat(t_SurfaceProperties.Load(44));
    return w;
}

float SurfaceFloat(uint word) { return asfloat(t_SurfaceProperties.Load(s_SurfaceBlock + word * 4)); }
float3 SurfaceFloat3(uint word) { return asfloat(t_SurfaceProperties.Load3(s_SurfaceBlock + word * 4)); }
int SurfaceInt(uint word) { return asint(t_SurfaceProperties.Load(s_SurfaceBlock + word * 4)); }
bool SurfaceBool(uint word) { return t_SurfaceProperties.Load(s_SurfaceBlock + word * 4) != 0; }

// The material's Alpha Clip (word 1): a Cutout surface is a hole where its Opacity is below it.
// (Without its sign, which is the material's Ignore Surface Effect.)
float SurfaceAlphaClip() { return abs(SurfaceFloat(1)); }

// The material's Ignore Surface Effect: the scene's Surface Effect leaves it alone. (Word 1's top bit,
// the Alpha Clip's sign: src/assets/SurfaceShaders.h, kSurfaceIgnoresEffectBit.)
#define SURFACE_IGNORES_EFFECT_BIT 0x80000000u
bool SurfaceIgnoresEffect() { return (t_SurfaceProperties.Load(s_SurfaceBlock + 4) & SURFACE_IGNORES_EFFECT_BIT) != 0; }

#endif // RAY_SURFACE_PROPERTIES_HLSLI
