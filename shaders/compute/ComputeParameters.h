// RayEngine - a Compute Pass's constants (compute/ComputeShader.hlsl, render/ComputePasses), shared
// with C++.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_COMPUTE_PARAMETERS_H
#define RAY_COMPUTE_PARAMETERS_H

// When a Compute Pass runs (its `when`; decision 0024).
#define COMPUTE_BEFORE_RENDERING 0u
#define COMPUTE_BEFORE_POST 1u
#define COMPUTE_AFTER_POST 2u

struct ComputeConstants
{
    uint   sizeX;       // the kernel's grid
    uint   sizeY;
    uint   sizeZ;
    uint   frame;       // frames the pass has run (0 the first)
    float3 position;    // its GameObject's place
    float  time;        // seconds, the game's
    float  deltaTime;
    uint   stage;       // COMPUTE_BEFORE_RENDERING, ...
    uint   hasScene;    // the scene's acceleration structure is bound (TraceScene finds things)
    uint   hasFrame;    // the frame's surfaces are this frame's (FrameSurfaceAt)
    uint2  renderSize;  // the size the frame's surfaces are rendered at
    uint2  pictureSize; // the picture's (ReadPicture, WritePicture; 0 before rendering)
    float3 camera;      // the camera's place
    uint   spare;
};

#endif // RAY_COMPUTE_PARAMETERS_H
