// RayEngine - NVRHI on NRI: NVRHI's words for formats, resource states and pipeline settings, in NRI's.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include "NRI.h"

namespace ray::mac
{
nri::Format ToNri(nvrhi::Format format); // UNKNOWN where NRI has no match
nri::AccessLayoutStage ToNri(nvrhi::ResourceStates state);
nri::TextureUsageBits UsageOf(const nvrhi::TextureDesc& desc);
nri::BufferUsageBits UsageOf(const nvrhi::BufferDesc& desc);
nri::StageBits ToNri(nvrhi::ShaderType stages);
nri::CompareOp ToNri(nvrhi::ComparisonFunc func);
nri::StencilOp ToNri(nvrhi::StencilOp op);
nri::Topology ToNri(nvrhi::PrimitiveType type);
nri::ColorAttachmentDesc ToNri(const nvrhi::BlendState::RenderTarget& target, nvrhi::Format format);
// The view of a texture a shader reads (or, `storage`, writes) through.
nri::TextureView ViewOf(nvrhi::TextureDimension dimension, bool storage);
// Which of a depth-stencil texture's two parts a shader reads: `view` is the format it's bound as.
nri::PlaneBits PlanesOf(nvrhi::Format texture, nvrhi::Format view);
}
