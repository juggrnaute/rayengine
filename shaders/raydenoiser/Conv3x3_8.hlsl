// RayDenoiser: one 3x3 convolution layer of its network in 8 bits (docs/plans/raydenoiser-engine.md, step 5): as
// Conv3x3.hlsl (its comments say how a layer reads its sources and folds in pooling, upsampling and joins), but each
// input value rounded to signed 8 bits with the layer's trained step as it's loaded, the weights stored as signed 8
// bits with a step an output channel (tools/denoiser/export_engine.py), the sums in 32-bit integers, then scaled back,
// the bias added, ReLU, half precision out: the arithmetic of oidn_unet.py's QuantConv (option qat). From the speed
// test's conv_matrix8.hlsl, which was checked exactly against the CPU.
// Defines: WAVES (1, 2 or 4 output tiles a group) and TILE_K (16 or 32: the input channels a step, the K of the i8
// shape the driver lists).

// (On both graphics APIs through Platform.hlsli: DirectX 12's matrix operations, Vulkan's cooperative matrices.)
#define RAY_TILE_A RayInt8
#define RAY_TILE_B RayInt8
#define RAY_TILE_SUM int
#define RAY_TILE_A_DX ComponentType::I8
#define RAY_TILE_B_DX ComponentType::I8
#define RAY_TILE_SUM_DX ComponentType::I32
#define RAY_TILE_M 16
#define RAY_TILE_N 16
#define RAY_TILE_K TILE_K
#define RAY_TILE_GS_PER_ELEMENT 4   // (the patch: four signed bytes a uint)
#define RAY_TILE_OPERANDS 0xF       // (A, B, the sum and the result all signed, not saturating: SPV_KHR_cooperative_matrix's flags)
#include "Platform.hlsli"

#define TILE 16   // (M and N; K is TILE_K, from the driver: RayDenoiserSupport::int8K)
#define WAVE 32
// A group's output: ROWS rows x STRIPS strips of 16 pixels (8 tiles a wave either way: 2 x 4, 4 x 2 or 8 x 1, chosen
// by the check's timing); its input patch is (ROWS + 2) x (STRIPS x 16 + 2) pixels, so taller groups load less extra.
#ifndef ROWS
#define ROWS 2
#endif
#define STRIPS (8 / ROWS)
#define STRIP (STRIPS * TILE)
#define PATCH_W (STRIP + 2)
#define PATCH_H (ROWS + 2)
// A wave's finished tiles go out through groupshared memory SPILL_TILES at a time, between two barriers (all 8 at
// once where it fits D3D12's 32 KB: with 4 waves, 4 at a time).
#define SPILL_TILES (WAVES == 4 ? 4 : 8)

struct LayerConstants
{
    uint Width;          // this layer's picture
    uint Height;
    uint Pitch;          // its rows' length in pixels, in the output and in any source the same size
    uint InChannels;     // all of them, a multiple of 16
    uint InChannels0;    // from Source0 (the rest from Source1)
    uint Mode0;          // 0 as it is, 1 max-pooled, 2 upsampled
    uint Mode1;
    uint Pitch0;         // Source0's and Source1's rows, in their own pixels
    uint Pitch1;
    uint OutChannels;    // a multiple of 16
    uint Relu;
    float InScale;       // 8-bit layers: the input's step (its trained range / 127)
    uint InChannels8;    // 8-bit layers: the weights' input rows, InChannels rounded up to TILE_K
    uint Format0;        // 8-bit layers: how Source0 and Source1 are stored: 0 half, 1 signed 8-bit (Step0, Step1 a step)
    uint Format1;
    float Step0;
    float Step1;
    uint OutFormat;      // 8-bit layers: 0 half out; 1 signed 8-bit out, at OutStep (its consumer's input step)
    float OutStep;
    float InScaleInv;    // 1 / InScale and 1 / OutStep: the rounding multiplies (a division a value cost time)
    float OutStepInv;
};
RAY_PUSH_CONSTANT ConstantBuffer<LayerConstants> g_Layer : register(b0);

ByteAddressBuffer Source0 : register(t0);
ByteAddressBuffer Source1 : register(t1);
TILE_WEIGHTS Weights : register(t2);   // signed 8-bit, [tap][InChannels8][OutChannels]
ByteAddressBuffer Biases : register(t3);    // half
ByteAddressBuffer Scales : register(t4);    // float, one an output channel: its weights' step
RWByteAddressBuffer Output : register(u0);

groupshared uint Patch[PATCH_H * PATCH_W * TILE_K / 4];   // pixels (row by row) x TILE_K channels, a byte each
groupshared int Spill[WAVES * SPILL_TILES * TILE * TILE]; // a wave's finished tiles, on their way out

// 8 halves (a uint4) as their largest with another 8, element by element.
uint4 Max8(uint4 a, uint4 b)
{
    uint4 r;
    [unroll] for (uint i = 0; i < 4; ++i)
    {
        const float lo = max(f16tof32(a[i] & 0xffff), f16tof32(b[i] & 0xffff));
        const float hi = max(f16tof32(a[i] >> 16), f16tof32(b[i] >> 16));
        r[i] = f32tof16(lo) | (f32tof16(hi) << 16);
    }
    return r;
}

// 8 channels (from the channel'th, of a source with `channels` a pixel) of the source pixel for picture pixel (x, y).
uint4 Read8(ByteAddressBuffer source, uint mode, uint pitch, uint channels, uint channel, uint x, uint y)
{
    if (mode == 2)
        return source.Load4((((y / 2) * pitch + x / 2) * channels + channel) * 2);
    if (mode == 1)
    {
        const uint at = ((2 * y) * pitch + 2 * x) * channels + channel;
        const uint down = pitch * channels;
        return Max8(Max8(source.Load4(at * 2), source.Load4((at + channels) * 2)),
                    Max8(source.Load4((at + down) * 2), source.Load4((at + down + channels) * 2)));
    }
    return source.Load4(((y * pitch + x) * channels + channel) * 2);
}

uint2 Quantize8(uint4 halves);

// 8 signed bytes (a uint2) as their largest with another 8, byte by byte (max pooling commutes with the rounding).
uint2 MaxBytes(uint2 a, uint2 b)
{
    uint2 r = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const int x = int(((a[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        const int y = int(((b[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        r[j / 4] |= (uint(max(x, y)) & 0xff) << (8 * (j % 4));
    }
    return r;
}

// 8 channels of an 8-bit source (one byte a channel), read as Read8 reads a half one.
uint2 Read8Bytes(ByteAddressBuffer source, uint mode, uint pitch, uint channels, uint channel, uint x, uint y)
{
    if (mode == 2)
        return source.Load2(((y / 2) * pitch + x / 2) * channels + channel);
    if (mode == 1)
    {
        const uint at = ((2 * y) * pitch + 2 * x) * channels + channel;
        const uint down = pitch * channels;
        return MaxBytes(MaxBytes(source.Load2(at), source.Load2(at + channels)),
                        MaxBytes(source.Load2(at + down), source.Load2(at + down + channels)));
    }
    return source.Load2((y * pitch + x) * channels + channel);
}

// 8 signed bytes stored at another step, rounded again to this layer's (a source read by two layers, stored at the
// first's step: enc_conv1, 2 and 3's outputs feed the decoder too).
uint2 Restep(uint2 packed, float from)
{
    const float ratio = from * g_Layer.InScaleInv;
    uint2 r = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const int q = int(((packed[j / 4] >> (8 * (j % 4))) & 0xff) << 24) >> 24;
        const int n = int(clamp(round(float(q) * ratio), -127.0, 127.0));
        r[j / 4] |= (uint(n) & 0xff) << (8 * (j % 4));
    }
    return r;
}

// 8 channels of a source as this layer's signed bytes, whichever way it's stored.
uint2 Load8(ByteAddressBuffer source, uint format, float step, uint mode, uint pitch, uint channels, uint channel,
            uint x, uint y)
{
    if (format == 1)
    {
        const uint2 bytes = Read8Bytes(source, mode, pitch, channels, channel, x, y);
        return step == g_Layer.InScale ? bytes : Restep(bytes, step);
    }
    return Quantize8(Read8(source, mode, pitch, channels, channel, x, y));
}

// 8 halves rounded to signed 8 bits with the layer's input step, as oidn_unet.py's fake_quantize (times the step's
// inverse rather than divided by it: off from PyTorch by a step only when a value lands within a rounding of a half):
// round to the nearest, ties to even (HLSL's round), held to -127..127; packed 4 a uint, the first in the lowest byte.
uint2 Quantize8(uint4 halves)
{
    uint2 packed = 0;
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        const uint h = (halves[j / 2] >> (16 * (j % 2))) & 0xffff;
        const int q = int(clamp(round(f16tof32(h) * g_Layer.InScaleInv), -127.0, 127.0));
        packed[j / 4] |= (uint(q) & 0xff) << (8 * (j % 4));
    }
    return packed;
}

void Finish8(uint spillAt, uint lane, uint x, uint y, uint firstOut)
{
    // Lane by lane: 8 output channels of one of the 16 pixels; the sums back to their size (input step x the output
    // channel's weight step), the bias added, ReLU, half precision out.
    const uint pixel = lane / 2;
    const uint part = lane % 2;
    const uint4 biases = Biases.Load4((firstOut + part * 8) * 2);
    const float4 scaleA = asfloat(Scales.Load4((firstOut + part * 8) * 4));
    const float4 scaleB = asfloat(Scales.Load4((firstOut + part * 8 + 4) * 4));
    const float scales[8] = { scaleA.x, scaleA.y, scaleA.z, scaleA.w, scaleB.x, scaleB.y, scaleB.z, scaleB.w };
    uint4 packed;
    uint2 bytes = 0;
    [unroll] for (uint j = 0; j < 8; j += 2)
    {
        const uint at = spillAt + pixel * TILE + part * 8 + j;
        const uint b = biases[j / 2];
        float lo = float(Spill[at]) * (g_Layer.InScale * scales[j]) + f16tof32(b & 0xffff);
        float hi = float(Spill[at + 1]) * (g_Layer.InScale * scales[j + 1]) + f16tof32(b >> 16);
        if (g_Layer.Relu)
        {
            lo = max(lo, 0.0);
            hi = max(hi, 0.0);
        }
        packed[j / 2] = f32tof16(lo) | (f32tof16(hi) << 16);
        // (8-bit out: rounded now with the step the next layer rounds its input with, as it would on loading.)
        const int qlo = int(clamp(round(lo * g_Layer.OutStepInv), -127.0, 127.0));
        const int qhi = int(clamp(round(hi * g_Layer.OutStepInv), -127.0, 127.0));
        bytes[j / 4] |= ((uint(qlo) & 0xff) | ((uint(qhi) & 0xff) << 8)) << (8 * (j % 4));
    }
    const uint pixelAt = ((y * g_Layer.Pitch) + x + pixel) * g_Layer.OutChannels + firstOut + part * 8;
    if (g_Layer.OutFormat == 1)
        Output.Store2(pixelAt, bytes);
    else
        Output.Store4(pixelAt * 2, packed);
}


// The 8 tiles, k = 0..7: row k / STRIPS, strip k % STRIPS of the group's output.
#define FOR_TILES(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define DECLARE(k) TileSum sum##k = TileSum::Splat(0);
// (Groupshared offsets in bytes for 8-bit tiles: the speed test's check against the CPU, 2026-12-04, GS_DIV = 1.)
#define MULTIPLY(k) TILE_ADD(sum##k, TILE_LOAD_A(Patch,                                                         \
        (((k) / STRIPS + dy) * PATCH_W + ((k) % STRIPS) * TILE + dx) * TILE_K, TILE_K), weights);
#define SPILL(k)                                                                                                   \
    if ((k) / SPILL_TILES == batch)                                                                                 \
        TILE_STORE(sum##k, Spill, (wave * SPILL_TILES + (k) % SPILL_TILES) * TILE * TILE, TILE);
#define WRITE(k)                                                                                                   \
    if ((k) / SPILL_TILES == batch && y0 + (k) / STRIPS < g_Layer.Height && x0 + ((k) % STRIPS) * TILE < g_Layer.Width) \
        Finish8((wave * SPILL_TILES + (k) % SPILL_TILES) * TILE * TILE, RAY_WAVE_LANE(thread, WAVE), x0 + ((k) % STRIPS) * TILE,      \
                y0 + (k) / STRIPS, firstOut);

RAY_WAVE_SIZE(WAVE)
[numthreads(WAVE * WAVES, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    const uint x0 = group.x * STRIP;
    const uint y0 = group.y * ROWS;
    const uint wave = RAY_WAVE_INDEX(thread, WAVE);
    const uint firstOut = (group.z * WAVES + wave) * TILE;
    const bool active = firstOut < g_Layer.OutChannels;   // (the same for a whole wave)
    const uint channels1 = g_Layer.InChannels - g_Layer.InChannels0;

    FOR_TILES(DECLARE)

    for (uint channel = 0; channel < g_Layer.InChannels8; channel += TILE_K)
    {
        GroupMemoryBarrierWithGroupSync();
        for (uint v = thread; v < PATCH_H * PATCH_W * (TILE_K / 8); v += WAVE * WAVES)
        {
            const uint pixel = v / (TILE_K / 8);
            const uint part = v % (TILE_K / 8);
            const int x = int(x0 + pixel % PATCH_W) - 1;
            const int y = int(y0 + pixel / PATCH_W) - 1;
            const uint c = channel + part * 8;
            uint2 packed = 0;   // (zero beyond the picture and past the input's channels)
            if (c < g_Layer.InChannels && x >= 0 && y >= 0 && x < int(g_Layer.Width) && y < int(g_Layer.Height))
                packed = c < g_Layer.InChannels0
                    ? Load8(Source0, g_Layer.Format0, g_Layer.Step0, g_Layer.Mode0, g_Layer.Pitch0, g_Layer.InChannels0, c,
                            uint(x), uint(y))
                    : Load8(Source1, g_Layer.Format1, g_Layer.Step1, g_Layer.Mode1, g_Layer.Pitch1, channels1,
                            c - g_Layer.InChannels0, uint(x), uint(y));
            const uint at = (pixel * TILE_K + part * 8) / 4;
            Patch[at] = packed.x;
            Patch[at + 1] = packed.y;
        }
        GroupMemoryBarrierWithGroupSync();

        if (active)
        {
            [unroll] for (uint tap = 0; tap < 9; ++tap)
            {
                const uint dy = tap / 3, dx = tap % 3;   // (in the patch, whose border is the -1)
                const TileB weights = TILE_LOAD_B(Weights,
                    (tap * g_Layer.InChannels8 + channel) * g_Layer.OutChannels + firstOut,
                    g_Layer.OutChannels);
                FOR_TILES(MULTIPLY)
            }
        }
    }

    // Out: SPILL_TILES tiles at a time through groupshared memory (the barriers outside the tests, so every wave of
    // the group reaches them).
    [unroll] for (uint batch = 0; batch < 8 / SPILL_TILES; ++batch)
    {
        GroupMemoryBarrierWithGroupSync();
        if (active)
        {
            FOR_TILES(SPILL)
        }
        GroupMemoryBarrierWithGroupSync();
        if (active)
        {
            FOR_TILES(WRITE)
        }
    }
}
