// A development readout (--raydenoiser-watch <layer>): what one layer of RayDenoiser's network reads, against the
// range it rounds to 8 bits in. Counts, a channel of the layer's first source: the largest value, how many lie above
// the range (cut off at its top), how many under half a step (rounded to nothing), how many aren't zero. the author,
// 2026-12-19: a frame turning pink in a scene with no sun, cured by dec_conv1b in half precision: cut off, or rounded
// away? The source is kept in half precision while watched (RayDenoiserNetwork), so these are the values before rounding.
#include "Platform.hlsli"

struct WatchConstants
{
    uint Width, Height, Pitch, Channels;
    float Top, HalfStep;
    uint Format;   // 0: halves; 1: signed bytes at Step (the network's input as stored: already rounded, so "above"
    float Step;    // counts the bytes at the top, +-127, and none are under half a step)
};
RAY_PUSH_CONSTANT ConstantBuffer<WatchConstants> g_Watch : register(b0);

ByteAddressBuffer Source : register(t0);   // halves [y][x][channel], Pitch pixels a row
RWByteAddressBuffer Stats : register(u0);  // a channel: largest (its bits: positive floats order as uints), above,
                                           // under half a step, not zero

#define BLOCK 16

// A thread a channel, a group a 16 x 16 block of pixels (z: which 32 channels).
[numthreads(32, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    const uint channel = group.z * 32 + thread;
    if (channel >= g_Watch.Channels)
        return;
    float largest = 0.0;
    uint above = 0, under = 0, some = 0;
    for (uint dy = 0; dy < BLOCK; ++dy)
    {
        const uint y = group.y * BLOCK + dy;
        if (y >= g_Watch.Height)
            break;
        for (uint dx = 0; dx < BLOCK; ++dx)
        {
            const uint x = group.x * BLOCK + dx;
            if (x >= g_Watch.Width)
                break;
            float v;
            bool over;
            if (g_Watch.Format == 1)
            {
                const uint at = (y * g_Watch.Pitch + x) * g_Watch.Channels + channel;
                const int q = int(((Source.Load(at & ~3u) >> (8 * (at & 3))) & 0xff) << 24) >> 24;
                v = float(abs(q)) * g_Watch.Step;
                over = abs(q) >= 127;
            }
            else
            {
                const uint at = ((y * g_Watch.Pitch + x) * g_Watch.Channels + channel) * 2;
                v = abs(f16tof32((Source.Load(at & ~3u) >> (8 * (at & 2))) & 0xffff));
                over = v > g_Watch.Top;
            }
            largest = max(largest, v);
            above += over ? 1 : 0;
            under += v > 0.0 && v < g_Watch.HalfStep ? 1 : 0;
            some += v > 0.0 ? 1 : 0;
        }
    }
    uint was;
    Stats.InterlockedMax(channel * 16, asuint(largest), was);
    Stats.InterlockedAdd(channel * 16 + 4, above, was);
    Stats.InterlockedAdd(channel * 16 + 8, under, was);
    Stats.InterlockedAdd(channel * 16 + 12, some, was);
}
