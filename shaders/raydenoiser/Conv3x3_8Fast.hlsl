// RayDenoiser: one 3x3 convolution layer of its network in 8 bits, as Conv3x3_8.hlsl (its comments say what a layer does) and to the
// same bytes, with fewer reads (docs/plans/raydenoiser-fast-kernel.md):
// - A tile of input pixels is loaded from groupshared memory once a column of the 3x3 and used for every row of output it
//   reaches (up to three), where Conv3x3_8.hlsl loads it again for each. After ZDisket's oidn3-vulkan (Apache 2.0;
//   devices/vulkan/compile_shaders.py), which found loading the matrices dearer than multiplying them; written here, not copied.
// - A wave can make 32 output channels from the same input tiles (OUTS 2), not only 16.
// - The output channels' scales and biases are read once a group, not once a pixel; only the form the layer stores is made.
// - REGISTERS 1: a thread takes the sums it holds straight from the registers, where 0 sends every tile out through groupshared
//   memory, with two waits. Also after ZDisket's (coopmat_direct.glsl), which reorders the weights to fit; here two neighbouring
//   threads swap halves of a word instead, so the weights stay as they are.
// Defines: WAVES (the waves a group), TILE_K (16 or 32, as Conv3x3_8.hlsl), ROWS (4 or 8 rows of 16 pixels a group), OUTS (1 or 2 tiles
// of 16 output channels a wave; 2 only for a layer whose output channels are a multiple of 32).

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
#define RAY_TILE_OPERANDS 0xF       // (all signed, not saturating: SPV_KHR_cooperative_matrix's flags)
#include "Platform.hlsli"
#include "Conv3x3_8Load.hlsli"

#define TILE 16
#define WAVE 32
#define PATCH_W (TILE + 2)
#define PATCH_H (ROWS + 2)
#define TILES (ROWS * OUTS)                     // a wave's tiles of sums
#define SPILL_TILES (WAVES * TILES > 16 ? 16 / WAVES : TILES)   // out through groupshared memory at a time (within 32 KB with the patch)

groupshared uint Patch[PATCH_H * PATCH_W * TILE_K / 4];     // pixels (row by row) x TILE_K channels, a byte each
#if !REGISTERS
groupshared int Spill[WAVES * SPILL_TILES * TILE * TILE];   // finished tiles, on their way out

// What a lane needs to finish its 8 output channels, the same for every pixel.
struct Channels8
{
    float scales[8];    // the input's step x the weights' step
    float biases[8];
};

Channels8 LoadChannels8(uint first)
{
    const uint4 b = Biases.Load4(first * 2);
    const float4 a0 = asfloat(Scales.Load4(first * 4)), a1 = asfloat(Scales.Load4((first + 4) * 4));
    Channels8 c;
    [unroll] for (uint j = 0; j < 4; ++j)
    {
        precise const float lo = g_Layer.InScale * a0[j], hi = g_Layer.InScale * a1[j];
        c.scales[j] = lo;
        c.scales[j + 4] = hi;
        c.biases[j * 2] = f16tof32(b[j] & 0xffff);
        c.biases[j * 2 + 1] = f16tof32(b[j] >> 16);
    }
    return c;
}

// 8 output channels of one of a tile's 16 pixels: scaled, the bias added, ReLU, stored as bytes at the next layer's step or as halves.
void Finish8(uint spillAt, uint lane, uint x, uint y, uint firstOut, Channels8 c)
{
    const uint pixel = lane / 2, part = lane % 2;
    float v[8];
    [unroll] for (uint j = 0; j < 8; ++j)
    {
        precise float value = float(Spill[spillAt + pixel * TILE + part * 8 + j]) * c.scales[j] + c.biases[j];   // (as Conv3x3_8.hlsl)
        if (g_Layer.Relu)
            value = max(value, 0.0);
        v[j] = value;
    }
    const uint pixelAt = ((y * g_Layer.Pitch) + x + pixel) * g_Layer.OutChannels + firstOut + part * 8;
    if (g_Layer.OutFormat == 1)
    {
        uint2 bytes = 0;
        [unroll] for (uint k = 0; k < 8; ++k)
            bytes[k / 4] |= (uint(int(clamp(round(v[k] * g_Layer.OutStepInv), -127.0, 127.0))) & 0xff) << (8 * (k % 4));
        Output.Store2(pixelAt, bytes);
    }
    else
    {
        uint4 halves;
        [unroll] for (uint h = 0; h < 4; ++h)
            halves[h] = f32tof16(v[h * 2]) | (f32tof16(v[h * 2 + 1]) << 16);
        Output.Store4(pixelAt * 2, halves);
    }
}

#else   // REGISTERS

// What a thread holds of a 16 x 16 tile of sums, on NVIDIA's cards (the engine asks first: Elements.hlsl, RayDenoiserElementsFit):
// with column = lane % 4, elements 0 to 3 are the channels 2 column, 2 column + 1, and the same + 8, of the pixel lane / 4; 4 to 7
// those of the pixel lane / 4 + 8.
struct Channels4
{
    float4 scales;   // the input's step x the weights' step
    float4 biases;
};

Channels4 LoadChannels4(uint firstOut, uint column)
{
    const uint a = firstOut + column * 2, b = a + 8;
    const uint2 halves = uint2(Biases.Load(a * 2), Biases.Load(b * 2));
    Channels4 c;
    precise const float4 scales = g_Layer.InScale * asfloat(uint4(Scales.Load2(a * 4), Scales.Load2(b * 4)));
    c.scales = scales;
    c.biases = f16tof32(uint4(halves.x & 0xffff, halves.x >> 16, halves.y & 0xffff, halves.y >> 16));
    return c;
}

// Four channels of one pixel, as Finish8 finishes eight.
void Finish4(int4 sums, uint x, uint y, uint firstOut, uint column, Channels4 c)
{
    precise float4 v = float4(sums) * c.scales + c.biases;   // (as Conv3x3_8.hlsl)
    if (g_Layer.Relu)
        v = max(v, 0.0);
    const uint pixelAt = (y * g_Layer.Pitch + x) * g_Layer.OutChannels + firstOut;
    if (g_Layer.OutFormat == 1)
    {
        const uint4 q = uint4(int4(clamp(round(v * g_Layer.OutStepInv), -127.0, 127.0))) & 0xff;
        const uint mine = q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
        // (Two channels and the two 8 further on: the neighbour has the two next to each. The even thread stores the first word.)
        const uint next = RAY_SWAP_NEIGHBOURS(mine);
        const bool odd = (column & 1) != 0;
        Output.Store(pixelAt + (column & 2) * 2 + (odd ? 8 : 0),
                     odd ? (next >> 16) | (mine & 0xffff0000) : (mine & 0xffff) | (next << 16));
    }
    else
    {
        const uint4 h = f32tof16(v);
        Output.Store((pixelAt + column * 2) * 2, h.x | (h.y << 16));
        Output.Store((pixelAt + column * 2 + 8) * 2, h.z | (h.w << 16));
    }
}
#endif

#if ROWS == 8
#define FOR_ROWS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#else
#define FOR_ROWS(X) X(0) X(1) X(2) X(3)
#endif
#if OUTS == 2
#define SECOND(x) x
#else
#define SECOND(x)
#endif

// The sums: row r of the group's output, its first 16 channels (first) and, with OUTS 2, the next 16 (second).
#define DECLARE(r) TileSum first##r = TileSum::Splat(0); SECOND(TileSum second##r = TileSum::Splat(0);)
// The loaded pixels (row r + dy of the patch) times the weights of the 3x3's row dy, into output row r.
#define INTO(r, dy) TILE_ADD(first##r, pixels, weights##dy); SECOND(TILE_ADD(second##r, pixels, more##dy);)
#define PATCH_ROW(row, uses)                                                                                        \
    {                                                                                                               \
        const TileA pixels = TILE_LOAD_A(Patch, ((row) * PATCH_W + dx) * TILE_K, TILE_K);                           \
        uses                                                                                                        \
    }
#define WEIGHTS(dy)                                                                                                 \
    const TileB weights##dy = TILE_LOAD_B(Weights,                                                                  \
        (((dy) * 3 + dx) * g_Layer.InChannels8 + channel) * g_Layer.OutChannels + firstOut, g_Layer.OutChannels);   \
    SECOND(const TileB more##dy = TILE_LOAD_B(Weights,                                                              \
        (((dy) * 3 + dx) * g_Layer.InChannels8 + channel) * g_Layer.OutChannels + firstOut + TILE, g_Layer.OutChannels);)

#if !REGISTERS
// Tile t of a wave's: row t % ROWS, the first or second 16 channels.
#define SPILL_TILE(sum, t)                                                                                          \
    if ((t) / SPILL_TILES == batch)                                                                                 \
        TILE_STORE(sum, Spill, (wave * SPILL_TILES + (t) % SPILL_TILES) * TILE * TILE, TILE);
#define SPILL(r) SPILL_TILE(first##r, r) SECOND(SPILL_TILE(second##r, ROWS + r))
#define WRITE_TILE(t, out, channels)                                                                                \
    if ((t) / SPILL_TILES == batch && y0 + (t) % ROWS < g_Layer.Height)                                             \
        Finish8((wave * SPILL_TILES + (t) % SPILL_TILES) * TILE * TILE, lane, x0, y0 + (t) % ROWS, out, channels);
#define WRITE(r) WRITE_TILE(r, firstOut, firstChannels) SECOND(WRITE_TILE(ROWS + r, firstOut + TILE, secondChannels))
#else
#define FINISH_TILE(sum, r, out, channels)                                                                          \
    {                                                                                                               \
        Finish4(int4(TILE_GET(sum, 0), TILE_GET(sum, 1), TILE_GET(sum, 2), TILE_GET(sum, 3)), x0 + lane / 4, y0 + (r), out, column, channels);      \
        Finish4(int4(TILE_GET(sum, 4), TILE_GET(sum, 5), TILE_GET(sum, 6), TILE_GET(sum, 7)), x0 + lane / 4 + 8, y0 + (r), out, column, channels);  \
    }
#define FINISH(r)                                                                                                   \
    if (y0 + (r) < g_Layer.Height)                                                                                  \
    {                                                                                                               \
        FINISH_TILE(first##r, r, firstOut, firstChannels)                                                           \
        SECOND(FINISH_TILE(second##r, r, firstOut + TILE, secondChannels))                                          \
    }
#endif

RAY_WAVE_SIZE(WAVE)
[numthreads(WAVE * WAVES, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    const uint x0 = group.x * TILE;
    const uint y0 = group.y * ROWS;
    const uint wave = RAY_WAVE_INDEX(thread, WAVE);
    const uint lane = RAY_WAVE_LANE(thread, WAVE);
    const uint firstOut = (group.z * WAVES + wave) * TILE * OUTS;
    const bool active = firstOut < g_Layer.OutChannels;   // (the same for a whole wave)
    const uint channels1 = g_Layer.InChannels - g_Layer.InChannels0;

    FOR_ROWS(DECLARE)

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
            [unroll] for (uint dx = 0; dx < 3; ++dx)
            {
                WEIGHTS(0)
                WEIGHTS(1)
                WEIGHTS(2)
                PATCH_ROW(0, INTO(0, 0))
                PATCH_ROW(1, INTO(0, 1) INTO(1, 0))
                PATCH_ROW(2, INTO(0, 2) INTO(1, 1) INTO(2, 0))
                PATCH_ROW(3, INTO(1, 2) INTO(2, 1) INTO(3, 0))
#if ROWS == 8
                PATCH_ROW(4, INTO(2, 2) INTO(3, 1) INTO(4, 0))
                PATCH_ROW(5, INTO(3, 2) INTO(4, 1) INTO(5, 0))
                PATCH_ROW(6, INTO(4, 2) INTO(5, 1) INTO(6, 0))
                PATCH_ROW(7, INTO(5, 2) INTO(6, 1) INTO(7, 0))
                PATCH_ROW(8, INTO(6, 2) INTO(7, 1))
                PATCH_ROW(9, INTO(7, 2))
#else
                PATCH_ROW(4, INTO(2, 2) INTO(3, 1))
                PATCH_ROW(5, INTO(3, 2))
#endif
            }
        }
    }

#if REGISTERS
    if (active)
    {
        const uint column = lane % 4;
        const Channels4 firstChannels = LoadChannels4(firstOut, column);
        SECOND(const Channels4 secondChannels = LoadChannels4(firstOut + TILE, column);)
        FOR_ROWS(FINISH)
    }
#else
    // Out, SPILL_TILES tiles at a time (the barriers outside the tests, so every wave of the group reaches them).
    const Channels8 firstChannels = LoadChannels8(min(firstOut, g_Layer.OutChannels - TILE) + (lane % 2) * 8);
    SECOND(const Channels8 secondChannels = LoadChannels8(min(firstOut + TILE, g_Layer.OutChannels - TILE) + (lane % 2) * 8);)
    [unroll] for (uint batch = 0; batch < TILES / SPILL_TILES; ++batch)
    {
        GroupMemoryBarrierWithGroupSync();
        if (active)
        {
            FOR_ROWS(SPILL)
        }
        GroupMemoryBarrierWithGroupSync();
        if (active)
        {
            FOR_ROWS(WRITE)
        }
    }
#endif
}
