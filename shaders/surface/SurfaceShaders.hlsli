// RayEngine - the surface shaders the renderer can run, and the call that runs a material's one
// (decision 0004, option A: a switch over the shaders, in the passes that evaluate surfaces).
//
// The binding of each shader's property names to its material's property block, and the switch,
// are generated from the shaders' headers (SurfaceShaders.generated.hlsli, written by
// src/assets/SurfaceShaders.cpp; tests/SurfaceShaderTests.cpp keeps it up to date). A shader's own
// file never changes for this: only how its names are bound here.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SURFACE_SHADERS_HLSLI
#define RAY_SURFACE_SHADERS_HLSLI

#include "surface/Surface.hlsli"
#include "surface/SurfaceShading.hlsli"
#include "surface/SurfaceProperties.hlsli"
#include "surface/Wind.hlsli"
#include "surface/Waves.hlsli"
#include "surface/Terrain.hlsli"
#include "surface/Noise.hlsli"
#include "surface/CloudNoise.hlsli"
#include "surface/Ocean.hlsli"
#include "surface/Particle.hlsli"
#include "surface/Compute.hlsli"
#include "surface/Volume.hlsli"
// The engine's library, as built with the engine; when the editor compiles a project's shaders
// (step S3), the same file made for the project's shaders, from the project's cache folder. (A
// different name, so the copy beside this file, found first for quoted includes, can't shadow it.)
#ifdef RAY_PROJECT_SURFACE_SHADERS
#include "ProjectSurfaceShaders.generated.hlsli"
#else
#include "surface/SurfaceShaders.generated.hlsli"
#endif

// One surface shader's hit group in a ray tracing pipeline compiled apart (decision 0004, per-shader
// compiling: ShaderBuild compiles `m(i)` alone with RAY_SURFACE_HIT=i). Through this macro so `i` is the
// number before the hit group's macro pastes it onto its entry points' names (ClosestHit3).
#define SURFACE_HIT_GROUP_OF(m, i) m(i)

#endif // RAY_SURFACE_SHADERS_HLSLI
