// RayEngine - NVRHI on NRI: NVRHI's words in NRI's.
// Copyright (c) 2026 RayEngine contributors.

#include "NriObjects.h"
#include "NriTranslate.h"

namespace ray::mac
{
nri::Format ToNri(nvrhi::Format format)
{
    using F = nvrhi::Format;
    using N = nri::Format;
    switch (format)
    {
    case F::R8_UINT: return N::R8_UINT;
    case F::R8_SINT: return N::R8_SINT;
    case F::R8_UNORM: return N::R8_UNORM;
    case F::R8_SNORM: return N::R8_SNORM;
    case F::RG8_UINT: return N::RG8_UINT;
    case F::RG8_SINT: return N::RG8_SINT;
    case F::RG8_UNORM: return N::RG8_UNORM;
    case F::RG8_SNORM: return N::RG8_SNORM;
    case F::R16_UINT: return N::R16_UINT;
    case F::R16_SINT: return N::R16_SINT;
    case F::R16_UNORM: return N::R16_UNORM;
    case F::R16_SNORM: return N::R16_SNORM;
    case F::R16_FLOAT: return N::R16_SFLOAT;
    case F::B5G6R5_UNORM: return N::B5_G6_R5_UNORM;
    case F::B5G5R5A1_UNORM: return N::B5_G5_R5_A1_UNORM;
    case F::BGRA4_UNORM: return N::B4_G4_R4_A4_UNORM;
    case F::RGBA8_UINT: return N::RGBA8_UINT;
    case F::RGBA8_SINT: return N::RGBA8_SINT;
    case F::RGBA8_UNORM: return N::RGBA8_UNORM;
    case F::RGBA8_SNORM: return N::RGBA8_SNORM;
    case F::BGRA8_UNORM: return N::BGRA8_UNORM;
    case F::SRGBA8_UNORM: return N::RGBA8_SRGB;
    case F::SBGRA8_UNORM: return N::BGRA8_SRGB;
    case F::R10G10B10A2_UNORM: return N::R10_G10_B10_A2_UNORM;
    case F::R11G11B10_FLOAT: return N::R11_G11_B10_UFLOAT;
    case F::RG16_UINT: return N::RG16_UINT;
    case F::RG16_SINT: return N::RG16_SINT;
    case F::RG16_UNORM: return N::RG16_UNORM;
    case F::RG16_SNORM: return N::RG16_SNORM;
    case F::RG16_FLOAT: return N::RG16_SFLOAT;
    case F::R32_UINT: return N::R32_UINT;
    case F::R32_SINT: return N::R32_SINT;
    case F::R32_FLOAT: return N::R32_SFLOAT;
    case F::RGBA16_UINT: return N::RGBA16_UINT;
    case F::RGBA16_SINT: return N::RGBA16_SINT;
    case F::RGBA16_FLOAT: return N::RGBA16_SFLOAT;
    case F::RGBA16_UNORM: return N::RGBA16_UNORM;
    case F::RGBA16_SNORM: return N::RGBA16_SNORM;
    case F::RG32_UINT: return N::RG32_UINT;
    case F::RG32_SINT: return N::RG32_SINT;
    case F::RG32_FLOAT: return N::RG32_SFLOAT;
    case F::RGB32_UINT: return N::RGB32_UINT;
    case F::RGB32_SINT: return N::RGB32_SINT;
    case F::RGB32_FLOAT: return N::RGB32_SFLOAT;
    case F::RGBA32_UINT: return N::RGBA32_UINT;
    case F::RGBA32_SINT: return N::RGBA32_SINT;
    case F::RGBA32_FLOAT: return N::RGBA32_SFLOAT;
    case F::D16: return N::D16_UNORM;
    case F::D24S8: return N::D32_SFLOAT_S8_UINT; // Apple's GPUs have no 24-bit depth: the next finer one
    case F::D32: return N::D32_SFLOAT;
    case F::D32S8: return N::D32_SFLOAT_S8_UINT;
    case F::BC1_UNORM: return N::BC1_RGBA_UNORM;
    case F::BC1_UNORM_SRGB: return N::BC1_RGBA_SRGB;
    case F::BC2_UNORM: return N::BC2_RGBA_UNORM;
    case F::BC2_UNORM_SRGB: return N::BC2_RGBA_SRGB;
    case F::BC3_UNORM: return N::BC3_RGBA_UNORM;
    case F::BC3_UNORM_SRGB: return N::BC3_RGBA_SRGB;
    case F::BC4_UNORM: return N::BC4_R_UNORM;
    case F::BC4_SNORM: return N::BC4_R_SNORM;
    case F::BC5_UNORM: return N::BC5_RG_UNORM;
    case F::BC5_SNORM: return N::BC5_RG_SNORM;
    case F::BC6H_UFLOAT: return N::BC6H_RGB_UFLOAT;
    case F::BC6H_SFLOAT: return N::BC6H_RGB_SFLOAT;
    case F::BC7_UNORM: return N::BC7_RGBA_UNORM;
    case F::BC7_UNORM_SRGB: return N::BC7_RGBA_SRGB;
    default: return N::UNKNOWN; // BGRX8, SBGRX8 and the stencil-only views have no NRI format
    }
}

nri::AccessLayoutStage ToNri(nvrhi::ResourceStates state)
{
    using S = nvrhi::ResourceStates;
    using A = nri::AccessBits;
    using L = nri::Layout;
    using P = nri::StageBits;

    // Unknown and Common are where a new texture starts: nothing to wait for, nothing to keep.
    nri::AccessLayoutStage result = {};
    if (state == S::Unknown || state == S::Common)
        return result;

    auto add = [&](S bit, A access, L layout, P stages) {
        if ((state & bit) == 0)
            return;
        result.access = result.access | access;
        result.stages = result.stages | stages;
        // Several read states at once share one layout only if it is the general one.
        result.layout = result.layout == L::UNDEFINED || result.layout == layout ? layout : L::GENERAL;
    };
    const P otherShaders = P::VERTEX_SHADER | P::COMPUTE_SHADER | P::RAY_TRACING_SHADERS;
    add(S::PixelShaderResource, A::SHADER_RESOURCE, L::SHADER_RESOURCE, P::FRAGMENT_SHADER);
    add(S::NonPixelShaderResource, A::SHADER_RESOURCE, L::SHADER_RESOURCE, otherShaders);
    add(S::UnorderedAccess, A::SHADER_RESOURCE_STORAGE, L::SHADER_RESOURCE_STORAGE, otherShaders | P::FRAGMENT_SHADER | P::CLEAR_STORAGE);
    add(S::RenderTarget, A::COLOR_ATTACHMENT, L::COLOR_ATTACHMENT, P::COLOR_ATTACHMENT);
    add(S::DepthWrite, A::DEPTH_STENCIL_ATTACHMENT, L::DEPTH_STENCIL_ATTACHMENT, P::DEPTH_STENCIL_ATTACHMENT);
    add(S::DepthRead, A::DEPTH_STENCIL_ATTACHMENT_READ, L::DEPTH_STENCIL_READONLY, P::DEPTH_STENCIL_ATTACHMENT);
    add(S::CopyDest, A::COPY_DESTINATION, L::COPY_DESTINATION, P::COPY);
    add(S::CopySource, A::COPY_SOURCE, L::COPY_SOURCE, P::COPY);
    add(S::ResolveDest, A::RESOLVE_DESTINATION, L::RESOLVE_DESTINATION, P::RESOLVE);
    add(S::ResolveSource, A::RESOLVE_SOURCE, L::RESOLVE_SOURCE, P::RESOLVE);
    // Buffers have no layout.
    add(S::ConstantBuffer, A::CONSTANT_BUFFER, L::UNDEFINED, otherShaders | P::FRAGMENT_SHADER);
    add(S::VertexBuffer, A::VERTEX_BUFFER, L::UNDEFINED, P::VERTEX_SHADER);
    add(S::IndexBuffer, A::INDEX_BUFFER, L::UNDEFINED, P::INDEX_INPUT);
    add(S::IndirectArgument, A::ARGUMENT_BUFFER, L::UNDEFINED, P::INDIRECT);
    add(S::AccelStructBuildInput, A::SHADER_RESOURCE, L::UNDEFINED, P::ACCELERATION_STRUCTURE);
    add(S::AccelStructBuildBlas, A::ACCELERATION_STRUCTURE_READ, L::UNDEFINED, P::ACCELERATION_STRUCTURE);
    add(S::AccelStructWrite, A::ACCELERATION_STRUCTURE_WRITE, L::UNDEFINED, P::ACCELERATION_STRUCTURE);
    add(S::AccelStructRead, A::ACCELERATION_STRUCTURE_READ, L::UNDEFINED, P::COMPUTE_SHADER | P::RAY_TRACING_SHADERS);
    return result;
}

nri::TextureUsageBits UsageOf(const nvrhi::TextureDesc& desc)
{
    using U = nri::TextureUsageBits;
    U usage = U::NONE;
    if (desc.isShaderResource)
        usage = usage | U::SHADER_RESOURCE;
    if (desc.isUAV)
        usage = usage | U::SHADER_RESOURCE_STORAGE;
    if (desc.isRenderTarget)
    {
        const nvrhi::FormatInfo& format = nvrhi::getFormatInfo(desc.format);
        usage = usage | (format.hasDepth || format.hasStencil ? U::DEPTH_STENCIL_ATTACHMENT : U::COLOR_ATTACHMENT);
    }
    return usage;
}

nri::BufferUsageBits UsageOf(const nvrhi::BufferDesc& desc)
{
    using U = nri::BufferUsageBits;
    U usage = U::SHADER_RESOURCE; // NVRHI lets any buffer be read by a shader
    if (desc.canHaveUAVs)
        usage = usage | U::SHADER_RESOURCE_STORAGE;
    if (desc.isVertexBuffer)
        usage = usage | U::VERTEX;
    if (desc.isIndexBuffer)
        usage = usage | U::INDEX;
    if (desc.isConstantBuffer)
        usage = usage | U::CONSTANT;
    if (desc.isDrawIndirectArgs)
        usage = usage | U::ARGUMENT;
    if (desc.isShaderBindingTable)
        usage = usage | U::SHADER_BINDING_TABLE;
    if (desc.isAccelStructBuildInput)
        usage = usage | U::ACCELERATION_STRUCTURE_BUILD_INPUT;
    return usage;
}

nri::StageBits ToNri(nvrhi::ShaderType stages)
{
    using T = nvrhi::ShaderType;
    using P = nri::StageBits;
    P result = P::ALL; // no bits yet
    auto add = [&](T from, P to) {
        if ((stages & from) != 0)
            result = result | to;
    };
    add(T::Compute, P::COMPUTE_SHADER);
    add(T::Vertex, P::VERTEX_SHADER);
    add(T::Hull, P::TESS_CONTROL_SHADER);
    add(T::Domain, P::TESS_EVALUATION_SHADER);
    add(T::Geometry, P::GEOMETRY_SHADER);
    add(T::Pixel, P::FRAGMENT_SHADER);
    add(T::Amplification, P::TASK_SHADER);
    add(T::Mesh, P::MESH_SHADER);
    add(T::RayGeneration, P::RAYGEN_SHADER);
    add(T::AnyHit, P::ANY_HIT_SHADER);
    add(T::ClosestHit, P::CLOSEST_HIT_SHADER);
    add(T::Miss, P::MISS_SHADER);
    add(T::Intersection, P::INTERSECTION_SHADER);
    add(T::Callable, P::CALLABLE_SHADER);
    return result;
}

nri::CompareOp ToNri(nvrhi::ComparisonFunc func)
{
    using F = nvrhi::ComparisonFunc;
    using N = nri::CompareOp;
    switch (func)
    {
    case F::Never: return N::NEVER;
    case F::Less: return N::LESS;
    case F::Equal: return N::EQUAL;
    case F::LessOrEqual: return N::LESS_EQUAL;
    case F::Greater: return N::GREATER;
    case F::NotEqual: return N::NOT_EQUAL;
    case F::GreaterOrEqual: return N::GREATER_EQUAL;
    default: return N::ALWAYS;
    }
}

nri::StencilOp ToNri(nvrhi::StencilOp op)
{
    using O = nvrhi::StencilOp;
    using N = nri::StencilOp;
    switch (op)
    {
    case O::Zero: return N::ZERO;
    case O::Replace: return N::REPLACE;
    case O::IncrementAndClamp: return N::INCREMENT_AND_CLAMP;
    case O::DecrementAndClamp: return N::DECREMENT_AND_CLAMP;
    case O::Invert: return N::INVERT;
    case O::IncrementAndWrap: return N::INCREMENT_AND_WRAP;
    case O::DecrementAndWrap: return N::DECREMENT_AND_WRAP;
    default: return N::KEEP;
    }
}

nri::Topology ToNri(nvrhi::PrimitiveType type)
{
    using T = nvrhi::PrimitiveType;
    using N = nri::Topology;
    switch (type)
    {
    case T::PointList: return N::POINT_LIST;
    case T::LineList: return N::LINE_LIST;
    case T::LineStrip: return N::LINE_STRIP;
    case T::TriangleList: return N::TRIANGLE_LIST;
    case T::TriangleStrip: return N::TRIANGLE_STRIP;
    default: Missing("draw anything but points, lines and triangles");
    }
}

static nri::BlendFactor ToNri(nvrhi::BlendFactor factor)
{
    using F = nvrhi::BlendFactor;
    using N = nri::BlendFactor;
    switch (factor)
    {
    case F::One: return N::ONE;
    case F::SrcColor: return N::SRC_COLOR;
    case F::InvSrcColor: return N::ONE_MINUS_SRC_COLOR;
    case F::SrcAlpha: return N::SRC_ALPHA;
    case F::InvSrcAlpha: return N::ONE_MINUS_SRC_ALPHA;
    case F::DstAlpha: return N::DST_ALPHA;
    case F::InvDstAlpha: return N::ONE_MINUS_DST_ALPHA;
    case F::DstColor: return N::DST_COLOR;
    case F::InvDstColor: return N::ONE_MINUS_DST_COLOR;
    case F::SrcAlphaSaturate: return N::SRC_ALPHA_SATURATE;
    case F::ConstantColor: return N::CONSTANT_COLOR;
    case F::InvConstantColor: return N::ONE_MINUS_CONSTANT_COLOR;
    case F::Src1Color: return N::SRC1_COLOR;
    case F::InvSrc1Color: return N::ONE_MINUS_SRC1_COLOR;
    case F::Src1Alpha: return N::SRC1_ALPHA;
    case F::InvSrc1Alpha: return N::ONE_MINUS_SRC1_ALPHA;
    default: return N::ZERO;
    }
}

static nri::BlendOp ToNri(nvrhi::BlendOp op)
{
    using O = nvrhi::BlendOp;
    using N = nri::BlendOp;
    switch (op)
    {
    case O::Subtract: return N::SUBTRACT;
    case O::ReverseSubtract: return N::REVERSE_SUBTRACT;
    case O::Min: return N::MIN;
    case O::Max: return N::MAX;
    default: return N::ADD;
    }
}

nri::ColorAttachmentDesc ToNri(const nvrhi::BlendState::RenderTarget& target, nvrhi::Format format)
{
    static_assert(int(nvrhi::ColorMask::Red) == int(nri::ColorWriteBits::R) && int(nvrhi::ColorMask::Green) == int(nri::ColorWriteBits::G)
        && int(nvrhi::ColorMask::Blue) == int(nri::ColorWriteBits::B) && int(nvrhi::ColorMask::Alpha) == int(nri::ColorWriteBits::A));
    nri::ColorAttachmentDesc result = {};
    result.format = ToNri(format);
    result.colorWriteMask = nri::ColorWriteBits(target.colorWriteMask);
    result.blendEnabled = target.blendEnable;
    if (target.blendEnable)
    {
        result.colorBlend = { ToNri(target.srcBlend), ToNri(target.destBlend), ToNri(target.blendOp) };
        result.alphaBlend = { ToNri(target.srcBlendAlpha), ToNri(target.destBlendAlpha), ToNri(target.blendOpAlpha) };
    }
    return result;
}

nri::TextureView ViewOf(nvrhi::TextureDimension dimension, bool storage)
{
    using D = nvrhi::TextureDimension;
    using V = nri::TextureView;
    switch (dimension)
    {
    case D::Texture1DArray:
    case D::Texture2DArray:
    case D::Texture2DMSArray: return storage ? V::STORAGE_TEXTURE_ARRAY : V::TEXTURE_ARRAY;
    case D::TextureCube: return storage ? V::STORAGE_TEXTURE_ARRAY : V::TEXTURE_CUBE; // (a shader writes a cube as an array)
    case D::TextureCubeArray: return storage ? V::STORAGE_TEXTURE_ARRAY : V::TEXTURE_CUBE_ARRAY;
    default: return storage ? V::STORAGE_TEXTURE : V::TEXTURE;
    }
}

nri::PlaneBits PlanesOf(nvrhi::Format texture, nvrhi::Format view)
{
    const nvrhi::FormatInfo& format = nvrhi::getFormatInfo(texture);
    if (!format.hasDepth || !format.hasStencil)
        return nri::PlaneBits::ALL;
    return view == nvrhi::Format::X24G8_UINT || view == nvrhi::Format::X32G8_UINT ? nri::PlaneBits::STENCIL : nri::PlaneBits::DEPTH;
}
}
