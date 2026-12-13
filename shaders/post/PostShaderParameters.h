// RayEngine - the Post Shader pass's constants (post/PostShader.hlsl, render/PostShaderPass), shared
// with C++.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_POST_SHADER_PARAMETERS_H
#define RAY_POST_SHADER_PARAMETERS_H

struct PostShaderConstants
{
    float2 size;        // the picture's size in pixels
    float  time;        // seconds
    uint   shader;      // the Post shader's number (the generated RunPostShader's)
};

#endif // RAY_POST_SHADER_PARAMETERS_H
