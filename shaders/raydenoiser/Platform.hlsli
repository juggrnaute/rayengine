// RayDenoiser's shaders on both graphics APIs: DirectX 12 (DXIL, Shader Model 6.10's matrix operations, DXC's
// dx/linalg.h) and Vulkan (SPIR-V 1.6, VK_KHR_cooperative_matrix through inline SPIR-V).
// The network's kernels (Conv3x3.hlsl, Conv3x3_8.hlsl) use the matrix tiles only through what's here, so one copy of
// each kernel serves both. RAY_TILE_* below is set by the kernel before it includes this.
//
// What differs, and why:
// - Push constants: Vulkan marks them in the shader ([[vk::push_constant]]); DirectX binds them as a constant buffer.
// - A tile's place in groupshared memory and in the weights' buffer: DirectX counts in the tile's elements (groupshared)
//   and in bytes (a buffer); Vulkan counts in the elements of the array the tile is read from, which for the weights is
//   a buffer of uints (DirectX's ByteAddressBuffer is one too, underneath). RAY_TILE_GS_PER_ELEMENT is how many tile
//   elements one array element of the kernel's Patch holds (1 for half precision in a float16_t array, 4 for signed
//   bytes in a uint array).
// - Multiplying: DirectX's tiles multiply-accumulate in place; Vulkan's helper takes one element type for all three
//   tiles, so the mixed ones (halves to a float sum, signed bytes to an int sum) call the instruction itself
//   (OpCooperativeMatrixMulAddKHR), with the signed-bytes operand flags where they apply.
// - Wave 32: DirectX has [WaveSize(32)]; Vulkan has no attribute, so the engine asks for 32 lanes as it makes the pipeline
//   where the card wouldn't pick them itself (AMD's: 64; render/VulkanLanes), and runs these only where it can have them.
// - Which wave of the group a thread is in, and which lane of it: counted from the thread's number on DirectX; on Vulkan,
//   which doesn't promise that order, asked of the card (SubgroupId, SubgroupLocalInvocationId).

#ifndef RAY_RAYDENOISER_PLATFORM_HLSLI
#define RAY_RAYDENOISER_PLATFORM_HLSLI

#ifdef __spirv__
#define RAY_PUSH_CONSTANT [[vk::push_constant]]
#define RAY_WAVE_SIZE(lanes)   // (Vulkan: the engine asks for them with the pipeline instead)
[[vk::ext_capability(/* GroupNonUniform */ 61)]] [[vk::ext_builtin_input(/* SubgroupId */ 40)]] static const uint s_raySubgroup;
#define RAY_WAVE_INDEX(thread, lanes) s_raySubgroup
#define RAY_WAVE_LANE(thread, lanes) WaveGetLaneIndex()
// A value swapped between lanes 0 and 1, and 2 and 3, of each four. (The instruction itself: for QuadReadAcrossX in a compute shader DXC
// also declares ComputeDerivativeGroupLinear, a device feature this doesn't need and the engine doesn't turn on.)
[[vk::ext_capability(/* GroupNonUniformQuad */ 68)]] [[vk::ext_instruction(/* OpGroupNonUniformQuadSwap */ 366)]]
uint RaySpvQuadSwap(uint scope, uint value, uint direction);
#define RAY_SWAP_NEIGHBOURS(value) RaySpvQuadSwap(/* Subgroup */ 3, value, /* horizontal */ 0)
#else
#define RAY_PUSH_CONSTANT
#define RAY_WAVE_SIZE(lanes) [WaveSize(lanes)]
#define RAY_WAVE_INDEX(thread, lanes) ((thread) / (lanes))
#define RAY_WAVE_LANE(thread, lanes) ((thread) % (lanes))
#define RAY_SWAP_NEIGHBOURS(value) QuadReadAcrossX(value)
#endif

#ifdef RAY_TILE_A   // (a network kernel: the tiles)

#ifdef __spirv__
// The instructions themselves, declared here from SPV_KHR_cooperative_matrix (opcodes and operands as its spec lists
// them) with DXC's inline SPIR-V (vk::ext_instruction, built into the compiler): no header of DXC's needed, so the same
// file compiles with the Linux and the Windows DXC (Windows' download has no vk/ headers). Constants as SPIR-V's.
static const uint kRaySpvScopeWorkgroup = 2;
static const uint kRaySpvScopeSubgroup = 3;
static const uint kRaySpvRowMajor = 0;           // (CooperativeMatrixLayoutRowMajorKHR)
static const uint kRaySpvMatrixA = 0, kRaySpvMatrixB = 1, kRaySpvAccumulator = 2;   // (CooperativeMatrixUse)
// (MemoryAccess: NonPrivatePointer with MakePointerVisible for a load, MakePointerAvailable for a store: groupshared
// memory others in the group wrote or will read, under the Vulkan memory model.)
#define RAY_SPV_SHARED_LOAD (0x20 | 0x10)
#define RAY_SPV_SHARED_STORE (0x20 | 0x08)

// A pointer into groupshared memory (OpTypePointer, storage class Workgroup), and getting one (OpCopyObject).
template <typename Pointee>
using RaySharedPointer = const vk::SpirvOpaqueType</* OpTypePointer */ 32, vk::Literal<vk::integral_constant<uint, 4> >, Pointee>;
template <typename T>
[[vk::ext_instruction(/* OpCopyObject */ 83)]] RaySharedPointer<T> RaySharedAddress([[vk::ext_reference]] T v);

template <typename Result, typename Pointee>
[[vk::ext_instruction(/* OpCooperativeMatrixLoadKHR */ 4457)]] Result RaySpvLoadShared(RaySharedPointer<Pointee> pointer,
    uint layout, uint stride, [[vk::ext_literal]] uint memoryAccess, uint scope);
template <typename Result, typename Pointer>
[[vk::ext_instruction(/* OpCooperativeMatrixLoadKHR */ 4457)]] Result RaySpvLoad([[vk::ext_reference]] Pointer pointer,
    uint layout, uint stride, [[vk::ext_literal]] uint memoryAccess);
template <typename Object, typename Pointee>
[[vk::ext_instruction(/* OpCooperativeMatrixStoreKHR */ 4458)]] void RaySpvStoreShared(RaySharedPointer<Pointee> pointer,
    Object object, uint layout, uint stride, [[vk::ext_literal]] uint memoryAccess, uint scope);
template <typename Result, typename A, typename B, typename C>
[[vk::ext_instruction(/* OpCooperativeMatrixMulAddKHR */ 4459)]] Result RaySpvMulAdd(A a, B b, C c, [[vk::ext_literal]] uint operands);
template <typename Result, typename Element>
[[vk::ext_instruction(/* OpCompositeConstruct */ 80)]] Result RaySpvSplat(Element value);

// A signed byte, which HLSL has no type for: SPIR-V's own (OpTypeInt 8, signed). Only ever inside a tile here.
typedef vk::SpirvType</* OpTypeInt */ 21, 8, 8, vk::Literal<vk::integral_constant<uint, 8> >,
                      vk::Literal<vk::integral_constant<uint, 1> > > RayInt8;

// A tile of the subgroup (OpTypeCooperativeMatrixKHR: element type, scope, rows, columns, use).
#define RAY_TILE_TYPE(element, rows, columns, use)                                                                 \
    vk::SpirvOpaqueType</* OpTypeCooperativeMatrixKHR */ 4456, element, vk::integral_constant<uint, kRaySpvScopeSubgroup>, \
                        vk::integral_constant<uint, rows>, vk::integral_constant<uint, columns>,                    \
                        vk::integral_constant<uint, use> >
typedef RAY_TILE_TYPE(RAY_TILE_A, RAY_TILE_M, RAY_TILE_K, kRaySpvMatrixA) RayTileA;
typedef RAY_TILE_TYPE(RAY_TILE_B, RAY_TILE_K, RAY_TILE_N, kRaySpvMatrixB) RayTileB;
typedef RAY_TILE_TYPE(RAY_TILE_SUM, RAY_TILE_M, RAY_TILE_N, kRaySpvAccumulator) RayTileSum;

// (The extension and its capabilities, declared where the tiles are held; signed bytes need Int8 too.)
#define RAY_TILE_HELD                                                                                               \
    [[vk::ext_extension("SPV_KHR_cooperative_matrix")]] [[vk::ext_capability(/* CooperativeMatrixKHR */ 6022)]]     \
    [[vk::ext_capability(/* VulkanMemoryModel */ 5345)]] [[vk::ext_capability(/* Int8 */ 39)]]
struct TileA { RAY_TILE_HELD RayTileA m; };
struct TileB { RAY_TILE_HELD RayTileB m; };
struct TileSum
{
    RAY_TILE_HELD RayTileSum m;
    static TileSum Splat(RAY_TILE_SUM v)
    {
        TileSum r;
        r.m = RaySpvSplat<RayTileSum>(v);
        return r;
    }
};

// A tile from groupshared memory (row by row; `stride` in the array's elements), visible to the whole group's writes.
template <class Element>
TileA RayTileLoadShared(RaySharedPointer<Element> at, uint stride)
{
    TileA r;
    r.m = RaySpvLoadShared<RayTileA>(at, kRaySpvRowMajor, stride, RAY_SPV_SHARED_LOAD, kRaySpvScopeWorkgroup);
    return r;
}

// A tile from a buffer of uints (row by row; `index` and `stride` in uints).
TileB RayTileLoadBuffer(StructuredBuffer<uint> buffer, uint index, uint stride)
{
    TileB r;
    r.m = RaySpvLoad<RayTileB>(buffer[index], kRaySpvRowMajor, stride, /* None */ 0);
    return r;
}

// The sum into groupshared memory (row by row; `stride` in its elements), made available to the group.
template <class Element>
void RayTileStoreShared(TileSum sum, RaySharedPointer<Element> at, uint stride)
{
    RaySpvStoreShared(at, sum.m, kRaySpvRowMajor, stride, RAY_SPV_SHARED_STORE, kRaySpvScopeWorkgroup);
}

// How many of a tile's elements this thread holds (OpCooperativeMatrixLengthKHR). It takes a type, not a value, which an inline
// instruction can't be given: this name is DXC's own hook for it (its vk/khr/cooperative_matrix.impl).
template <class MatrixType> uint __builtin_spv_CooperativeMatrixLengthKHR();

// One of the sums this thread holds, by its index among them; a tile of sums from groupshared memory (Elements.hlsl).
[[vk::ext_instruction(/* OpCompositeExtract */ 81)]] int RaySpvElement(RayTileSum tile, [[vk::ext_literal]] uint index);
template <class Element>
TileSum RayTileLoadSum(RaySharedPointer<Element> at, uint stride)
{
    TileSum r;
    r.m = RaySpvLoadShared<RayTileSum>(at, kRaySpvRowMajor, stride, RAY_SPV_SHARED_LOAD, kRaySpvScopeWorkgroup);
    return r;
}

// sum + a x b.
TileSum TileMultiplyAdd(TileA a, TileB b, TileSum sum)
{
    TileSum r;
    r.m = RaySpvMulAdd<RayTileSum>(a.m, b.m, sum.m, RAY_TILE_OPERANDS);
    return r;
}

// A tile from groupshared memory: `at` and `stride` in the tile's elements, as DirectX counts them.
#define TILE_LOAD_A(patch, at, stride) \
    RayTileLoadShared(RaySharedAddress(patch[(at) / RAY_TILE_GS_PER_ELEMENT]), (stride) / RAY_TILE_GS_PER_ELEMENT)
// A tile from the weights' buffer: `byteAt` and `byteStride` in bytes, as DirectX counts them (both multiples of 4).
#define TILE_LOAD_B(buffer, byteAt, byteStride) RayTileLoadBuffer(buffer, (byteAt) / 4, (byteStride) / 4)
// The sum into groupshared memory: `at` and `stride` in its elements.
#define TILE_STORE(sum, spill, at, stride) RayTileStoreShared(sum, RaySharedAddress(spill[at]), stride)
#define TILE_ADD(sum, a, b) sum = TileMultiplyAdd(a, b, sum)
// The k-th (a constant) of the sums this thread holds, how many it holds, and a tile of them from groupshared memory (int sums only).
#define TILE_GET(sum, k) RaySpvElement(sum.m, k)
#define TILE_LENGTH(sum) __builtin_spv_CooperativeMatrixLengthKHR<RayTileSum>()
#define TILE_LOAD_SUM(numbers, at, stride) RayTileLoadSum(RaySharedAddress(numbers[at]), stride)
// The weights' buffer as a tile load reads it (a ByteAddressBuffer underneath either way).
#define TILE_WEIGHTS StructuredBuffer<uint>

#else   // DirectX 12

#include <dx/linalg.h>
using namespace dx::linalg;

typedef Matrix<RAY_TILE_A_DX, RAY_TILE_M, RAY_TILE_K, MatrixUse::A, MatrixScope::Wave> TileA;
typedef Matrix<RAY_TILE_B_DX, RAY_TILE_K, RAY_TILE_N, MatrixUse::B, MatrixScope::Wave> TileB;
typedef Matrix<RAY_TILE_SUM_DX, RAY_TILE_M, RAY_TILE_N, MatrixUse::Accumulator, MatrixScope::Wave> TileSum;

#define TILE_LOAD_A(patch, at, stride) TileA::Load(patch, at, stride, MatrixLayout::RowMajor)
#define TILE_LOAD_B(buffer, byteAt, byteStride) TileB::Load(buffer, byteAt, byteStride, MatrixLayout::RowMajor)
#define TILE_STORE(sum, spill, at, stride) sum.Store(spill, at, stride, MatrixLayout::RowMajor)
#define TILE_ADD(sum, a, b) sum.MultiplyAccumulate(a, b)
#define TILE_GET(sum, k) sum.Get(k)
#define TILE_LENGTH(sum) sum.Length()
#define TILE_LOAD_SUM(numbers, at, stride) TileSum::Load(numbers, at, stride, MatrixLayout::RowMajor)
#define TILE_WEIGHTS ByteAddressBuffer

#endif
#endif   // RAY_TILE_A

#endif
