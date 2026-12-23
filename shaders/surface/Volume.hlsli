// RayEngine - what a Volume shader is given and what it answers (`model Volume`: docs/shaders.md,
// "Volume shaders"; decision 0025). The Fog's Shader is one: fog/FogVolume.hlsl runs it for each cell of
// the fog's grid, the Reference renderer along each path (fog/FogShader.hlsli). A Volume component's is the other: fog/VolumeFill.hlsl
// runs it for each cell of its box.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_VOLUME_HLSLI
#define RAY_VOLUME_HLSLI

// What a Volume shader's `void Volume(VolumeInput input, inout VolumeOutput o)` is given for a point in the air.
struct VolumeInput
{
    float3 position;    // where in the world, in metres
    float3 local;       // a Volume: where in its box, 0 to 1 along each side (x, y up, z); 0.5 all round in the Fog
    float footprint;    // how much space the answer stands for, in metres across: detail finer than this only shimmers (0: all of it)
    float density;      // how thick the component has it there (a Fog: its thickness at this height; a Volume: its Density), per metre
    float3 color;       // the component's colour (a Fog: its Albedo; a Volume: its Color)
    float time;         // seconds, running (the game's time while playing)
};

// What it answers. Each starts as the component has it, so a function that sets nothing changes nothing.
struct VolumeOutput
{
    float density;      // how thick, per metre: 0 clear air, 0.01 you see about 100 m, 1 about a metre
    float3 color;       // the share of light it scatters rather than soaks up, each colour 0 to 1
    float3 emission;    // light of its own, per metre looked through (0 to start with); seen, but it lights nothing round it
};

#endif // RAY_VOLUME_HLSLI
