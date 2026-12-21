// RayDenoiser: one 3x3 convolution layer of its network (Open Image Denoise's U-Net, as tools/denoiser/oidn_unet.py
// trains it), through Shader Model 6.10's matrix operations (Microsoft's DirectX blog, "Agility SDK 1.621 Retail and
// Shader Model 6.10", 2026-12-02; the API from DXC's dx/linalg.h). From the speed test (tools/speedtest on the research
// branch), where this kernel was timed and checked against plain shader code; docs/plans/raydenoiser-engine.md.
//
// The convolution as a matrix product over shifted input patches (Chellapilla, Puri and Simard, "High Performance
// Convolutional Neural Networks for Document Processing", 2006): for a strip of 16 pixels in one row, the output (16
// pixels x 16 output channels) is the sum, over the 9 taps and the input channels 16 at a time, of (16 pixels x 16
// input channels, shifted by the tap) times (16 x 16 weights). A group: 2 rows x 4 strips of 16 pixels; WAVES waves,
// each its own 16 output channels. For each 16 input channels the group loads the patch it needs once (its pixels and a
// border of one) into groupshared memory; the 9 taps read it shifted.
//
// The network's pooling, upsampling and joins are folded into how a layer reads its input, so every layer is one pass:
// its input channels come from up to two sources, the first InChannels0 from Source0 and the rest from Source1, each
// read one of three ways (Mode0, Mode1): 0 as it is (the same size as the output), 1 max-pooled (twice the size: the
// largest of each 2 x 2), 2 upsampled (half the size: each pixel used for 2 x 2). Outside the picture, zero (the
// network's own padding).
//
// Pictures: half precision, pixel after pixel with their channels side by side, each row Pitch pixels long (a
// multiple of 16; the picture itself Width wide), channels a multiple of 16. Weights: half, [tap][input channel]
// [output channel] (tap = row * 3 + column of the 3 x 3); biases: half, one an output channel. ReLU after, unless Relu
// is 0 (the last layer). Sums in single precision; out through groupshared memory, where each element's place is
// known (the matrix's own element order isn't).
// Fixed: tiles of 16 x 16 x 16 at wave 32 (RayDenoiserSupport checks the driver lists them). WAVES (1, 2 or 4 output
// tiles a group) is a permutation.

// (On both graphics APIs through Platform.hlsli: DirectX 12's matrix operations, Vulkan's cooperative matrices.)
#define RAY_TILE_A float16_t
#define RAY_TILE_B float16_t
#define RAY_TILE_SUM float
#define RAY_TILE_A_DX ComponentType::F16
#define RAY_TILE_B_DX ComponentType::F16
#define RAY_TILE_SUM_DX ComponentType::F32
#define RAY_TILE_M 16
#define RAY_TILE_N 16
#define RAY_TILE_K 16
#define RAY_TILE_GS_PER_ELEMENT 1   // (the patch: one half an element)
#define RAY_TILE_OPERANDS 0
#include "Platform.hlsli"

#define TILE 16
#define WAVE 32
#define STRIP (4 * TILE)
#define ROWS 2
#define PATCH_W (STRIP + 2)
#define PATCH_H (ROWS + 2)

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
    float InScale;       // (Conv3x3_8.hlsl's: unused here)
    uint InChannels8;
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
TILE_WEIGHTS Weights : register(t2);
ByteAddressBuffer Biases : register(t3);
RWByteAddressBuffer Output : register(u0);

groupshared float16_t Patch[PATCH_H * PATCH_W * TILE];   // pixels (row by row) x 16 channels
groupshared float Spill[WAVES * TILE * TILE];            // a wave's finished tile, on its way out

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

void Finish(TileSum sum, uint wave, uint lane, uint x, uint y, uint firstOut)
{
    // Lane by lane: 8 output channels of one of the 16 pixels.
    const uint pixel = lane / 2;
    const uint part = lane % 2;
    const uint4 biases = Biases.Load4((firstOut + part * 8) * 2);
    uint4 packed;
    [unroll] for (uint j = 0; j < 8; j += 2)
    {
        const uint at = wave * TILE * TILE + pixel * TILE + part * 8 + j;
        const uint b = biases[j / 2];
        float lo = Spill[at] + f16tof32(b & 0xffff);
        float hi = Spill[at + 1] + f16tof32(b >> 16);
        if (g_Layer.Relu)
        {
            lo = max(lo, 0.0);
            hi = max(hi, 0.0);
        }
        packed[j / 2] = f32tof16(lo) | (f32tof16(hi) << 16);
    }
    Output.Store4((((y * g_Layer.Pitch) + x + pixel) * g_Layer.OutChannels + firstOut + part * 8) * 2, packed);
}

#define FOR_TILES(X) X(0, 0) X(0, 1) X(0, 2) X(0, 3) X(1, 0) X(1, 1) X(1, 2) X(1, 3)
#define DECLARE(r, t) TileSum sum##r##t = TileSum::Splat(0);
#define MULTIPLY(r, t) TILE_ADD(sum##r##t, TILE_LOAD_A(Patch, ((r + dy) * PATCH_W + t * TILE + dx) * TILE, TILE), weights);
// (The barriers outside the tests, so every wave of the group reaches them.)
#define FINISH(r, t)                                                                                               \
    GroupMemoryBarrierWithGroupSync();                                                                             \
    if (active)                                                                                                    \
        TILE_STORE(sum##r##t, Spill, wave * TILE * TILE, TILE);                                                    \
    GroupMemoryBarrierWithGroupSync();                                                                             \
    if (active && y0 + r < g_Layer.Height && x0 + t * TILE < g_Layer.Width)                                       \
        Finish(sum##r##t, wave, RAY_WAVE_LANE(thread, WAVE), x0 + t * TILE, y0 + r, firstOut);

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

    for (uint channel = 0; channel < g_Layer.InChannels; channel += TILE)
    {
        GroupMemoryBarrierWithGroupSync();
        for (uint v = thread; v < PATCH_H * PATCH_W * 2; v += WAVE * WAVES)
        {
            const uint pixel = v / 2;
            const uint part = v % 2;
            const int x = int(x0 + pixel % PATCH_W) - 1;
            const int y = int(y0 + pixel / PATCH_W) - 1;
            uint4 packed = 0;
            if (x >= 0 && y >= 0 && x < int(g_Layer.Width) && y < int(g_Layer.Height))
            {
                const uint c = channel + part * 8;
                packed = c < g_Layer.InChannels0
                    ? Read8(Source0, g_Layer.Mode0, g_Layer.Pitch0, g_Layer.InChannels0, c, uint(x), uint(y))
                    : Read8(Source1, g_Layer.Mode1, g_Layer.Pitch1, channels1, c - g_Layer.InChannels0, uint(x), uint(y));
            }
            const uint at = pixel * TILE + part * 8;
            [unroll] for (uint j = 0; j < 4; ++j)
            {
                Patch[at + 2 * j] = asfloat16(uint16_t(packed[j] & 0xffff));
                Patch[at + 2 * j + 1] = asfloat16(uint16_t(packed[j] >> 16));
            }
        }
        GroupMemoryBarrierWithGroupSync();

        if (active)
        {
            [unroll] for (uint tap = 0; tap < 9; ++tap)
            {
                const uint dy = tap / 3, dx = tap % 3;   // (in the patch, whose border is the -1)
                const TileB weights = TILE_LOAD_B(Weights,
                    ((tap * g_Layer.InChannels + channel) * g_Layer.OutChannels + firstOut) * 2,
                    g_Layer.OutChannels * 2);
                FOR_TILES(MULTIPLY)
            }
        }
    }

    FOR_TILES(FINISH)
}
