// RayEngine - the light coupling's gain (Couple.hlsl) at a pixel, for Finish: straight lines between the 4 x 4 cells' middles, held
// at the edges. The file that includes this declares LightGain, the gains as Couple.hlsl's WideY stores them.
// Copyright (c) 2026 RayEngine contributors.

static const float kCoupleUsable = 0.02;   // (the least reflectance whose light counts: below it the pixel is left as it is)

float3 GainCell(uint x, uint y, uint cellsAcross)
{
    const uint2 words = LightGain.Load2((y * cellsAcross + x) * 8);
    return float3(f16tof32(words.x & 0xffffu), f16tof32(words.x >> 16), f16tof32(words.y & 0xffffu));
}

float3 GainAt(uint2 pixel, uint cellsAcross, uint cellsDown)
{
    const float cx = clamp((float(pixel.x) + 0.5) / 4.0 - 0.5, 0.0, float(cellsAcross - 1));
    const float cy = clamp((float(pixel.y) + 0.5) / 4.0 - 0.5, 0.0, float(cellsDown - 1));
    const uint x0 = uint(cx), y0 = uint(cy);
    const uint x1 = min(x0 + 1, cellsAcross - 1), y1 = min(y0 + 1, cellsDown - 1);
    const float fx = cx - float(x0), fy = cy - float(y0);
    return lerp(lerp(GainCell(x0, y0, cellsAcross), GainCell(x1, y0, cellsAcross), fx),
                lerp(GainCell(x0, y1, cellsAcross), GainCell(x1, y1, cellsAcross), fx), fy);
}
