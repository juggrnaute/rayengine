// RayEngine - RayDenoiser's light coupling (docs/plans/raydenoiser-light-coupling.md): the light's broad level from the raw
// light, its detail from the network.
//
//     light = net x K(raw / a) / K(net / a)
//
// net: the network's light this frame, before the surfaces' colours go on. raw: the noisy light it was given. a: the network's
// brightness over 4 x 4 pixels, so a sunlit window counts no more than the dark wall beside it. K: a Gaussian of 32 rendered
// pixels. So a smooth gain, one a colour: a pixel is only ever scaled by it, never given a neighbour's light, and never below 0.
// The idea is the author's (2026-12-31: "AC-couple only the output"): a complementary filter, as sensor fusion has it. The same
// arithmetic as tools/denoiser/coupling.py (the research branch), kind "gain"; tests/LightCouplingTests.cpp runs this file
// on the processor against its numbers.
//
// The full-size work is done by passes that hold those pixels anyway (Frame.hlsl with COUPLED): Pack adds the raw light up over
// 4 x 4 cells (CellRaw), Finish multiplies by the gain (GainAt). Here, a thread a cell or a line of cells: Shrink (the network's
// light over the cells, both over a), WideX, WideY (K, and the gain). (First built as six passes, four of them reading full-size
// pictures again: 0.35 ms at Performance and 2.3 at Native on the author's laptop, 2027-01-01.)
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_COUPLE_TEST
#include "Platform.hlsli"   // (push constants on both graphics APIs)
#endif

struct CoupleConstants
{
    uint PaddedWidth;    // the network's size: multiples of 16
    uint PaddedHeight;
    uint OutChannels;    // the network's output channels as stored, a half each
};

#ifndef RAY_COUPLE_TEST
RAY_PUSH_CONSTANT ConstantBuffer<CoupleConstants> g_Couple : register(b0);
ByteAddressBuffer RawCells : register(t0);       // from Pack, a 4 x 4 cell: the raw light's sum over the pixels that count, / 16; which pixels count, a bit each
ByteAddressBuffer Output : register(t1);         // the network's: its light through the curve in channels 0 to 2
RWByteAddressBuffer SmallA : register(u0);       // two float4s a cell: the raw light over a, the share that counts; the network's over a
RWByteAddressBuffer SmallB : register(u1);
RWByteAddressBuffer Gain : register(u2);         // three halves a cell (and a spare): the gain
#endif

static const float kFloor = 0.0018;              // (a's least: 1% of the exposure's level, 0.18)
static const float kEven = 0.02;                 // (added to both sides of the gain: where neither has any light it is 1)
static const int kWideRadius = 24;               // (sigma 8 cells: 32 pixels)
static const uint kGroup = 64;

// The PU curve as Frame.hlsl has it (Aydin et al. 2008, with Open Image Denoise's constants).
static const float PU_A = 1.41283765e+03;
static const float PU_B = 1.64593172e+00;
static const float PU_C = 4.31384981e-01;
static const float PU_D = -2.94139609e-03;
static const float PU_E = 1.92653254e-01;
static const float PU_F = 6.26026094e-03;
static const float PU_G = 9.98620152e-01;
static const float PU_Y0 = 1.57945760e-06;
static const float PU_Y1 = 3.22087631e-02;
static const float PU_X0 = 2.23151711e-03;
static const float PU_X1 = 3.70974749e-01;

float PuNormScale() { return 1.0 / (PU_E * log(65504.0 + PU_F) + PU_G); }

float PuForward(float y)
{
    if (y <= PU_Y0)
        return PU_A * y;
    if (y <= PU_Y1)
        return PU_B * pow(max(y, PU_Y0), PU_C) + PU_D;
    return PU_E * log(y + PU_F) + PU_G;
}

float PuInverse(float x)
{
    if (x <= PU_X0)
        return x / PU_A;
    if (x <= PU_X1)
        return pow(max((x - PU_D) / PU_B, 0.0), 1.0 / PU_C);
    return exp((x - PU_G) / PU_E) - PU_F;
}

// An index past an end, mirrored about the end one (and held, where the line is shorter than the blur).
uint Mirrored(int i, uint count)
{
    const int last = int(count) - 1;
    const int m = i < 0 ? -i : i > last ? 2 * last - i : i;
    return uint(clamp(m, 0, last));
}

uint CellsAcross() { return g_Couple.PaddedWidth / 4; }
uint CellsDown() { return g_Couple.PaddedHeight / 4; }

float3 NetLight(uint x, uint y)
{
    const uint2 words = Output.Load2((y * g_Couple.PaddedWidth + x) * g_Couple.OutChannels * 2);
    const float inverse = 1.0 / PuNormScale();
    const float r = f16tof32(words.x & 0xffffu), g = f16tof32(words.x >> 16), b = f16tof32(words.y & 0xffffu);
    return float3(max(PuInverse(min(r, 1.0) * inverse), 0.0), max(PuInverse(min(g, 1.0) * inverse), 0.0),
                  max(PuInverse(min(b, 1.0) * inverse), 0.0));
}

struct Cell
{
    float4 raw;    // (w: the share of it that counts)
    float4 net;
};

// A group's stretch of a line of cells with the blur's reach on both sides: 64 + 2 x 24.
groupshared Cell s_Line[112];

void ShrinkCell(uint2 cell)
{
    if (cell.x >= CellsAcross() || cell.y >= CellsDown())
        return;
    const uint index = cell.y * CellsAcross() + cell.x;
    const uint4 words = RawCells.Load4(index * 16);
    float4 net = float4(0.0, 0.0, 0.0, 0.0);
    float a = 0.0, count = 0.0;
    for (uint i = 0; i < 16; ++i)
    {
        const float3 light = NetLight(cell.x * 4 + i % 4, cell.y * 4 + i / 4);
        a += (light.x * 0.2126 + light.y * 0.7152 + light.z * 0.0722) / 16.0;
        const float counts = float((words.w >> i) & 1u);
        net += float4(light.x, light.y, light.z, 0.0) * (counts / 16.0);
        count += counts;
    }
    const float over = 1.0 / (a + kFloor);
    SmallA.Store4(index * 32, asuint(float4(asfloat(words.x) * over, asfloat(words.y) * over, asfloat(words.z) * over, count / 16.0)));
    SmallA.Store4(index * 32 + 16, asuint(net * over));
}

Cell WideLineAt(uint thread)
{
    float4 raw = float4(0.0, 0.0, 0.0, 0.0), net = float4(0.0, 0.0, 0.0, 0.0);
    float weights = 0.0;
    for (int d = -kWideRadius; d <= kWideRadius; ++d)
    {
        const float w = exp(-float(d * d) / 128.0);
        raw += s_Line[int(thread) + kWideRadius + d].raw * w;
        net += s_Line[int(thread) + kWideRadius + d].net * w;
        weights += w;
    }
    Cell c;
    c.raw = raw * (1.0 / weights);
    c.net = net * (1.0 / weights);
    return c;
}

void WideXFill(uint2 group, uint thread)
{
    for (uint i = thread; i < 112; i += kGroup)
    {
        const uint at = (group.y * CellsAcross() + Mirrored(int(group.x * kGroup + i) - kWideRadius, CellsAcross())) * 32;
        s_Line[i].raw = asfloat(SmallA.Load4(at));
        s_Line[i].net = asfloat(SmallA.Load4(at + 16));
    }
}

void WideXWrite(uint2 group, uint thread)
{
    const uint x = group.x * kGroup + thread;
    if (x >= CellsAcross())
        return;
    const Cell c = WideLineAt(thread);
    const uint at = (group.y * CellsAcross() + x) * 32;
    SmallB.Store4(at, asuint(c.raw));
    SmallB.Store4(at + 16, asuint(c.net));
}

void WideYFill(uint2 group, uint thread)
{
    for (uint i = thread; i < 112; i += kGroup)
    {
        const uint at = (Mirrored(int(group.y * kGroup + i) - kWideRadius, CellsDown()) * CellsAcross() + group.x) * 32;
        s_Line[i].raw = asfloat(SmallB.Load4(at));
        s_Line[i].net = asfloat(SmallB.Load4(at + 16));
    }
}

float OneGain(float raw, float net, float even) { return min((raw + even) / max(net + even, 1e-6), 65504.0); }

void WideYWrite(uint2 group, uint thread)
{
    const uint y = group.y * kGroup + thread;
    if (y >= CellsDown())
        return;
    const Cell c = WideLineAt(thread);
    const float even = kEven * c.raw.w;
    Gain.Store2((y * CellsAcross() + group.x) * 8,
                uint2(f32tof16(OneGain(c.raw.x, c.net.x, even)) | (f32tof16(OneGain(c.raw.y, c.net.y, even)) << 16),
                      f32tof16(OneGain(c.raw.z, c.net.z, even))));
}

#ifndef RAY_COUPLE_TEST
[numthreads(8, 8, 1)]
void Shrink_main(uint3 id : SV_DispatchThreadID)
{
    ShrinkCell(id.xy);
}

[numthreads(64, 1, 1)]
void WideX_main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    WideXFill(group.xy, thread);
    GroupMemoryBarrierWithGroupSync();
    WideXWrite(group.xy, thread);
}

[numthreads(64, 1, 1)]
void WideY_main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    WideYFill(group.xy, thread);
    GroupMemoryBarrierWithGroupSync();
    WideYWrite(group.xy, thread);
}
#endif
