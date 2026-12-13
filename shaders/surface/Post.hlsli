// RayEngine - what a Post shader is given (a project's own full-screen effect, `model Post`:
// docs/shaders.md, "Post shaders"). The pass that runs them (post/PostShader.hlsl) has the picture.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_POST_HLSLI
#define RAY_POST_HLSLI

// What a Post shader's `float3 Post(PostInput input)` is given for the pixel it colours.
struct PostInput
{
    float2 uv;      // where the pixel is in the picture: 0, 0 its top left corner to 1, 1 its bottom right
    int2 pixel;     // the pixel itself, counted from the top left
    float2 size;    // the picture's size in pixels
    float2 texel;   // one pixel's size in uv (1 / size)
    float time;     // seconds, running (the game's time while playing)
    float3 color;   // the picture's colour at this pixel, as it will be shown (0 to 1, after tone mapping)
};

// The picture's colour at a place (uv 0 to 1), smoothed between the pixels around it; past its edges,
// the edge. As it will be shown: 0 to 1, after exposure, tone mapping and grading.
float3 ScreenColor(float2 uv)
{
    return t_PostPicture.SampleLevel(s_PostLinear, uv, 0).rgb;
}

// The picture's colour at a pixel, exactly (no smoothing); past its edges, the edge's pixel.
float3 ScreenPixel(int2 pixel)
{
    return t_PostPicture.Load(int3(clamp(pixel, int2(0, 0), int2(g_PostShader.size) - 1), 0)).rgb;
}

// How bright a colour looks (0 black to 1 white), for effects that work on light and dark.
float PostLuminance(float3 color)
{
    return dot(color, float3(0.2126, 0.7152, 0.0722));
}

#endif // RAY_POST_HLSLI
