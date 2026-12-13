// RayEngine - the random numbers the renderer's own code draws (foam's cover, fog in reflections,
// bounce light's paths, direct light's candidates in the camera pass).
//
//   RandomState                          a stream of numbers
//   RandomStart(pixel, frame, purpose)   a stream of its own for a pixel, a frame and a purpose
//   RandomNext(state)                    the next number in [0, 1)
//
// Ours: the PCG hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020, after O'Neill's
// PCG, 2014), its state stepped as an LCG and each number its output permuted; a stream's start is
// the hash of the pixel, the frame and the purpose, nested so neighbouring pixels and frames share
// nothing (OwnLights.hlsli's seeding, the same).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_RANDOM_HLSLI
#define RAY_LIGHTING_RANDOM_HLSLI

uint RandomHash(uint v)
{
    v = v * 747796405u + 2891336453u;
    const uint word = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (word >> 22u) ^ word;
}

struct RandomState
{
    uint state;
};

RandomState RandomStart(uint2 pixel, uint frame, uint purpose)
{
    RandomState s;
    s.state = RandomHash(pixel.x + RandomHash(pixel.y + RandomHash(frame + RandomHash(purpose))));
    return s;
}

float RandomNext(inout RandomState s)
{
    s.state = s.state * 747796405u + 2891336453u;
    uint word = ((s.state >> ((s.state >> 28u) + 4u)) ^ s.state) * 277803737u;
    word = (word >> 22u) ^ word;
    return float(word >> 8u) * (1.0 / 16777216.0);
}

#endif // RAY_LIGHTING_RANDOM_HLSLI
