// Which thread holds which element of a tile of sums, and which two threads a quad swap pairs: the driver's choice, so the engine
// asks, once, before it uses the kernels that read their sums from the registers (Conv3x3_8Fast.hlsl's REGISTERS;
// render/RayDenoiserNetwork, ReadElements). A tile is loaded with each element's own number (row x 16 + column) and read back by index.
#define RAY_TILE_A RayInt8
#define RAY_TILE_B RayInt8
#define RAY_TILE_SUM int
#define RAY_TILE_A_DX ComponentType::I8
#define RAY_TILE_B_DX ComponentType::I8
#define RAY_TILE_SUM_DX ComponentType::I32
#define RAY_TILE_M 16
#define RAY_TILE_N 16
#define RAY_TILE_K 32
#define RAY_TILE_GS_PER_ELEMENT 4
#define RAY_TILE_OPERANDS 0xF
#include "Platform.hlsli"

RWByteAddressBuffer Answers : register(u0);   // a thread: 8 elements' numbers (0xffffffff: it holds fewer), its quad neighbour, how many it holds
groupshared int Numbers[16 * 16];

RAY_WAVE_SIZE(32)
[numthreads(128, 1, 1)]   // (four waves, as the kernels' largest group, so the order of threads in waves is asked too)
void main(uint thread : SV_GroupIndex)
{
    for (uint i = thread; i < 16 * 16; i += 128)
        Numbers[i] = int(i);
    GroupMemoryBarrierWithGroupSync();
    // (Threads by wave and lane, as the kernels count them: Vulkan doesn't promise SV_GroupIndex goes the same way.)
    const uint self = RAY_WAVE_INDEX(thread, 32) * 32 + RAY_WAVE_LANE(thread, 32);
    TileSum tile = TILE_LOAD_SUM(Numbers, 0, 16);
    const uint held = TILE_LENGTH(tile);
    uint numbers[8];
#define ASK(k) numbers[k] = k < held ? uint(TILE_GET(tile, k)) : 0xffffffff;
    ASK(0) ASK(1) ASK(2) ASK(3) ASK(4) ASK(5) ASK(6) ASK(7)
    [unroll] for (uint k = 0; k < 8; ++k)
        Answers.Store((self * 10 + k) * 4, numbers[k]);
    Answers.Store((self * 10 + 8) * 4, RAY_SWAP_NEIGHBOURS(self));
    Answers.Store((self * 10 + 9) * 4, held);
}
