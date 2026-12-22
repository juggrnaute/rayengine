// RayEngine - NVRHI on NRI: recording what the GPU does.
// Copyright (c) 2026 RayEngine contributors.

#include "NriObjects.h"
#include "NriTranslate.h"

#include <cstring>

using nvrhi::checked_cast;

namespace ray::mac
{
CommandList::CommandList(Device& device, const nvrhi::CommandListParameters& params)
    : m_device(device), m_params(params), m_states(device.messages)
{
}

CommandList::~CommandList()
{
    for (const auto& recording : m_recordings)
    {
        m_device.WaitFor(recording->lastInstance);
        Release(*recording);
        for (nri::CommandBuffer* part : recording->parts)
            m_device.core.DestroyCommandBuffer(part);
        if (recording->allocator)
            m_device.core.DestroyCommandAllocator(recording->allocator);
    }
}

bool CommandList::Create()
{
    return AddRecording();
}

bool CommandList::AddRecording()
{
    m_recordings.push_back(std::make_unique<Recording>());
    m_recording = m_recordings.back().get();
    if (!m_device.Ok(m_device.core.CreateCommandAllocator(*m_device.queue, m_recording->allocator), "create a command allocator"))
        return false;
    return true;
}

// The next command buffer of the recording, begun. One allocator serves them all, as only one at a time is open.
bool CommandList::BeginPart()
{
    Recording& recording = *m_recording;
    if (recording.partsUsed == recording.parts.size())
    {
        nri::CommandBuffer* part = nullptr;
        if (!m_device.Ok(m_device.core.CreateCommandBuffer(*recording.allocator, part), "create a command buffer"))
            return false;
        recording.parts.push_back(part);
    }
    commands = recording.parts[recording.partsUsed++];
    m_lastStamp = UINT32_MAX; // a timestamp is copied out by the buffer that wrote it
    return m_device.Ok(m_device.core.BeginCommandBuffer(*commands, nullptr), "begin a command list");
}

bool RecordClassic(nvrhi::ICommandList* commandList, const std::function<void(void*)>& record)
{
    commandList->commitBarriers();
    CommandList* ours = static_cast<CommandList*>(commandList->getNativeObject(kMacCommandList).pointer);
    const bool recorded = ours && ours->RecordClassic(record);
    commandList->clearState();
    return recorded;
}

void CommandList::Release(Recording& recording)
{
    for (nri::Buffer* buffer : recording.temporary)
        m_device.core.DestroyBuffer(buffer);
    recording.temporary.clear();
    recording.classic.clear();
    recording.partsUsed = 0;
    recording.used.clear();
}

void CommandList::open()
{
    m_boundSets.resize(0); // before what they point at goes
    m_currentVersions.clear();
    m_readbacks.clear();
    m_readBuffers.clear();
    m_timers.clear();
    m_newStamps.clear();
    m_indirect = nullptr;
    const uint64_t finished = m_device.Finished();
    Recording* free = nullptr;
    for (const auto& recording : m_recordings)
        if (recording->lastInstance <= finished)
        {
            Release(*recording);
            free = recording.get();
        }
    if (free)
    {
        m_recording = free;
        m_device.core.ResetCommandAllocator(*free->allocator);
    }
    else if (!AddRecording())
        return;
    BeginPart();
}

void CommandList::close()
{
    EndRendering();
    m_states.keepBufferInitialStates();
    m_states.keepTextureInitialStates();
    commitBarriers();
    CopyTimers();
    m_device.Ok(m_device.core.EndCommandBuffer(*commands), "end a command list");
}

void CommandList::Submitted(uint64_t instance)
{
    m_recording->lastInstance = instance;
    for (const auto& [buffer, version] : m_usedVersions)
    {
        buffer->versions[version].lastInstance = instance;
        buffer->versions[version].recording = false;
    }
    m_usedVersions.clear();
    for (StagingTexture* staging : m_readbacks)
        staging->lastInstance = instance;
    for (Buffer* buffer : m_readBuffers)
        buffer->lastInstance = instance;
    for (TimerQuery* timer : m_timers)
        timer->lastInstance = instance;
    m_states.commandListSubmitted();
}

void CommandList::clearState()
{
    EndRendering();
}

void CommandList::EndRendering()
{
    if (!m_rendering)
        return;
    m_device.core.CmdEndRendering(*commands);
    m_rendering = nullptr;
}

// NRI clears a render target only as rendering to it begins, so a clear is an empty pass, one for each mip and slice.
void CommandList::ClearByRendering(const nvrhi::FramebufferDesc& target, nri::AttachmentDesc attachment, const nri::AttachmentDesc* stencil)
{
    nvrhi::FramebufferHandle handle = m_device.createFramebuffer(target);
    if (!handle)
        return;
    Keep(handle);
    const Framebuffer* framebuffer = checked_cast<Framebuffer*>(handle.Get());
    nri::RenderingDesc rendering = {};
    attachment.storeOp = nri::StoreOp::STORE;
    if (framebuffer->depth)
    {
        attachment.descriptor = framebuffer->depth;
        rendering.depth = attachment;
        if (stencil)
        {
            rendering.stencil = *stencil;
            rendering.stencil.descriptor = framebuffer->depth;
            rendering.stencil.storeOp = nri::StoreOp::STORE;
        }
    }
    else
    {
        attachment.descriptor = framebuffer->colors[0];
        rendering.colors = &attachment;
        rendering.colorNum = 1;
    }
    m_device.core.CmdBeginRendering(Work(), rendering);
    m_device.core.CmdEndRendering(*commands);
}

void CommandList::clearTextureFloat(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nvrhi::Color& color)
{
    nri::Color value = {};
    if (nvrhi::getFormatInfo(t->getDesc().format).kind == nvrhi::FormatKind::Integer)
        value.ui = { uint32_t(color.r), uint32_t(color.g), uint32_t(color.b), uint32_t(color.a) };
    else
        value.f = { color.r, color.g, color.b, color.a };
    ClearColor(t, subresources, value);
}

void CommandList::clearTextureUInt(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, uint32_t number)
{
    nri::Color value = {};
    if (nvrhi::getFormatInfo(t->getDesc().format).kind == nvrhi::FormatKind::Integer)
        value.ui = { number, number, number, number };
    else
        value.f = { float(number), float(number), float(number), float(number) };
    ClearColor(t, subresources, value);
}

void CommandList::ClearColor(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nri::Color& value)
{
    const nvrhi::TextureDesc& desc = t->getDesc();
    subresources = subresources.resolve(desc, false);
    EndRendering();
    if (!desc.isRenderTarget)
    {
        if (!desc.isUAV)
            Missing("clear a texture that's neither a render target nor writable by shaders");
        ClearStorage(t, subresources, value);
        return;
    }
    if (m_automaticBarriers)
        setTextureState(t, subresources, nvrhi::ResourceStates::RenderTarget);
    commitBarriers();
    nri::AttachmentDesc attachment = {};
    attachment.loadOp = nri::LoadOp::CLEAR;
    attachment.clearValue.color = value;
    for (uint32_t mip = 0; mip < subresources.numMipLevels; mip++)
        for (uint32_t slice = 0; slice < subresources.numArraySlices; slice++)
            ClearByRendering(nvrhi::FramebufferDesc().addColorAttachment(t,
                nvrhi::TextureSubresourceSet(subresources.baseMipLevel + mip, 1, subresources.baseArraySlice + slice, 1)), attachment, nullptr);
}

void CommandList::clearDepthStencilTexture(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, bool clearDepth, float depth,
    bool clearStencil, uint8_t stencil)
{
    const nvrhi::TextureDesc& desc = t->getDesc();
    clearStencil = clearStencil && nvrhi::getFormatInfo(desc.format).hasStencil;
    if (!clearDepth && !clearStencil)
        return;
    subresources = subresources.resolve(desc, false);
    EndRendering();
    if (m_automaticBarriers)
        setTextureState(t, subresources, nvrhi::ResourceStates::DepthWrite);
    commitBarriers();
    nri::AttachmentDesc depthPart = {};
    depthPart.loadOp = clearDepth ? nri::LoadOp::CLEAR : nri::LoadOp::LOAD;
    depthPart.clearValue.depthStencil = { depth, stencil };
    nri::AttachmentDesc stencilPart = depthPart;
    stencilPart.loadOp = clearStencil ? nri::LoadOp::CLEAR : nri::LoadOp::LOAD;
    const bool separate = nvrhi::getFormatInfo(desc.format).hasStencil && clearDepth != clearStencil;
    for (uint32_t mip = 0; mip < subresources.numMipLevels; mip++)
        for (uint32_t slice = 0; slice < subresources.numArraySlices; slice++)
            ClearByRendering(nvrhi::FramebufferDesc().setDepthAttachment(t,
                nvrhi::TextureSubresourceSet(subresources.baseMipLevel + mip, 1, subresources.baseArraySlice + slice, 1)),
                depthPart, separate ? &stencilPart : nullptr);
}

static nri::TextureRegionDesc RegionOf(const nvrhi::TextureSlice& slice)
{
    nri::TextureRegionDesc region = {};
    region.x = nri::Dim_t(slice.x);
    region.y = nri::Dim_t(slice.y);
    region.z = nri::Dim_t(slice.z);
    region.width = nri::Dim_t(slice.width);
    region.height = nri::Dim_t(slice.height);
    region.depth = nri::Dim_t(slice.depth);
    region.mipOffset = nri::Dim_t(slice.mipLevel);
    region.layerOffset = nri::Dim_t(slice.arraySlice);
    return region;
}

void CommandList::copyTexture(nvrhi::ITexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src, const nvrhi::TextureSlice& srcSlice)
{
    const nvrhi::TextureSlice from = srcSlice.resolve(src->getDesc());
    nvrhi::TextureSlice to = destSlice.resolve(dest->getDesc());
    to.width = from.width; // the source says how much
    to.height = from.height;
    to.depth = from.depth;
    EndRendering();
    Keep(dest);
    Keep(src);
    if (m_automaticBarriers)
    {
        setTextureState(dest, nvrhi::TextureSubresourceSet(to.mipLevel, 1, to.arraySlice, 1), nvrhi::ResourceStates::CopyDest);
        setTextureState(src, nvrhi::TextureSubresourceSet(from.mipLevel, 1, from.arraySlice, 1), nvrhi::ResourceStates::CopySource);
    }
    commitBarriers();
    const nri::TextureRegionDesc toRegion = RegionOf(to), fromRegion = RegionOf(from);
    m_device.core.CmdCopyTexture(Work(), *checked_cast<Texture*>(dest)->texture, &toRegion, *checked_cast<Texture*>(src)->texture, &fromRegion);
}

void CommandList::copyTexture(nvrhi::IStagingTexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src,
    const nvrhi::TextureSlice& srcSlice)
{
    StagingTexture* staging = checked_cast<StagingTexture*>(dest);
    Texture* texture = checked_cast<Texture*>(src);
    const nvrhi::TextureSlice to = destSlice.resolve(staging->getDesc());
    const nvrhi::TextureSlice from = srcSlice.resolve(texture->getDesc());
    if (to.x || to.y || to.z || to.mipLevel || to.arraySlice)
        Missing("copyTexture into part of a staging texture");
    if (from.width > to.width || from.height > to.height || from.depth > to.depth)
        Missing("copyTexture of more than the staging texture holds");

    Keep(dest);
    m_readbacks.push_back(staging);
    EndRendering();
    if (m_automaticBarriers)
        setTextureState(src, nvrhi::TextureSubresourceSet(from.mipLevel, 1, from.arraySlice, 1), nvrhi::ResourceStates::CopySource);
    commitBarriers();

    const nri::TextureRegionDesc region = RegionOf(from);
    m_device.core.CmdReadbackTextureToBuffer(Work(), *staging->buffer, staging->layout, *texture->texture, region);
}

void CommandList::writeTexture(nvrhi::ITexture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch)
{
    Texture* texture = checked_cast<Texture*>(dest);
    const nvrhi::TextureDesc& desc = texture->getDesc();
    const nvrhi::FormatInfo& format = nvrhi::getFormatInfo(desc.format);
    const uint32_t width = std::max(desc.width >> mipLevel, 1u), height = std::max(desc.height >> mipLevel, 1u);
    const uint32_t depth = std::max(desc.depth >> mipLevel, 1u);
    const uint32_t rows = (height + format.blockSize - 1) / format.blockSize;
    const size_t rowBytes = size_t(width + format.blockSize - 1) / format.blockSize * format.bytesPerBlock;
    const auto& alignment = m_device.core.GetDeviceDesc(*m_device.device).memoryAlignment;
    auto align = [](size_t value, size_t to) { return to ? (value + to - 1) / to * to : value; };

    nri::TextureDataLayoutDesc layout = {};
    layout.rowPitch = uint32_t(align(rowBytes, alignment.uploadBufferTextureRow));
    layout.slicePitch = uint32_t(align(size_t(layout.rowPitch) * rows, alignment.uploadBufferTextureSlice));
    std::vector<char> spaced(size_t(layout.slicePitch) * depth); // the rows as far apart as the GPU wants them
    for (uint32_t slice = 0; slice < depth; slice++)
        for (uint32_t row = 0; row < rows; row++)
            std::memcpy(spaced.data() + size_t(slice) * layout.slicePitch + size_t(row) * layout.rowPitch,
                static_cast<const char*>(data) + slice * depthPitch + row * rowPitch, rowBytes);
    nri::Buffer* upload = Upload(spaced.data(), spaced.size(), nri::BufferUsageBits::NONE);
    if (!upload)
        return;

    EndRendering();
    Keep(dest);
    if (m_automaticBarriers)
        setTextureState(dest, nvrhi::TextureSubresourceSet(mipLevel, 1, arraySlice, 1), nvrhi::ResourceStates::CopyDest);
    commitBarriers();
    nri::TextureRegionDesc region = {};
    region.width = nri::Dim_t(width);
    region.height = nri::Dim_t(height);
    region.depth = nri::Dim_t(depth);
    region.mipOffset = nri::Dim_t(mipLevel);
    region.layerOffset = nri::Dim_t(arraySlice);
    m_device.core.CmdUploadBufferToTexture(Work(), *texture->texture, region, *upload, layout);
}

void CommandList::setGraphicsState(const nvrhi::GraphicsState& state)
{
    if (state.indirectCountBuffer)
        Missing("setGraphicsState with a buffer that says how many to draw");
    GraphicsPipeline* pipeline = checked_cast<GraphicsPipeline*>(state.pipeline);
    Framebuffer* framebuffer = checked_cast<Framebuffer*>(state.framebuffer);
    Keep(pipeline);
    Keep(framebuffer);

    if (m_automaticBarriers)
    {
        setResourceStatesForFramebuffer(framebuffer);
        for (nvrhi::IBindingSet* set : state.bindings)
            setResourceStatesForBindingSet(set);
        for (const nvrhi::VertexBufferBinding& binding : state.vertexBuffers)
            setBufferState(binding.buffer, nvrhi::ResourceStates::VertexBuffer);
        if (state.indexBuffer.buffer)
            setBufferState(state.indexBuffer.buffer, nvrhi::ResourceStates::IndexBuffer);
        if (state.indirectParams)
            setBufferState(state.indirectParams, nvrhi::ResourceStates::IndirectArgument);
    }
    for (const nvrhi::VertexBufferBinding& binding : state.vertexBuffers)
        Keep(binding.buffer);
    Keep(state.indexBuffer.buffer);
    Keep(state.indirectParams);
    m_indirect = state.indirectParams ? checked_cast<Buffer*>(state.indirectParams) : nullptr;
    // Barriers can't be placed inside rendering.
    if (framebuffer != m_rendering || !m_states.getTextureBarriers().empty() || !m_states.getBufferBarriers().empty())
        EndRendering();
    commitBarriers();

    nri::CoreInterface& core = m_device.core;
    if (!m_rendering)
    {
        std::vector<nri::AttachmentDesc> attachments;
        for (nri::Descriptor* color : framebuffer->colors)
        {
            nri::AttachmentDesc attachment = {};
            attachment.descriptor = color;
            attachment.loadOp = nri::LoadOp::LOAD;
            attachment.storeOp = nri::StoreOp::STORE;
            attachments.push_back(attachment);
        }
        nri::RenderingDesc rendering = {};
        rendering.colors = attachments.data();
        rendering.colorNum = uint32_t(attachments.size());
        if (framebuffer->depth)
        {
            rendering.depth.descriptor = framebuffer->depth;
            rendering.depth.loadOp = nri::LoadOp::LOAD;
            rendering.depth.storeOp = nri::StoreOp::STORE;
        }
        core.CmdBeginRendering(Work(), rendering);
        m_rendering = framebuffer;
    }

    const bool scissorOn = pipeline->getDesc().renderState.rasterState.scissorEnable;
    std::vector<nri::Viewport> viewports;
    std::vector<nri::Rect> scissors;
    for (size_t i = 0; i < state.viewport.viewports.size(); i++)
    {
        const nvrhi::Viewport& v = state.viewport.viewports[i];
        viewports.push_back({ v.minX, v.minY, v.width(), v.height(), v.minZ, v.maxZ });
        nvrhi::Rect r(int(framebuffer->getFramebufferInfo().width), int(framebuffer->getFramebufferInfo().height));
        if (scissorOn && i < state.viewport.scissorRects.size())
            r = state.viewport.scissorRects[i];
        scissors.push_back({ int16_t(r.minX), int16_t(r.minY), nri::Dim_t(r.width()), nri::Dim_t(r.height()) });
    }
    core.CmdSetViewports(*commands, viewports.data(), uint32_t(viewports.size()));
    core.CmdSetScissors(*commands, scissors.data(), uint32_t(scissors.size()));
    Bind(nri::BindPoint::GRAPHICS, pipeline->bindings, state.bindings);
    core.CmdSetPipeline(*commands, *pipeline->pipeline);
    const nvrhi::RenderState& renderState = pipeline->getDesc().renderState;
    if (renderState.blendState.usesConstantColor(uint32_t(framebuffer->colors.size())))
        core.CmdSetBlendConstants(*commands, { state.blendConstantColor.r, state.blendConstantColor.g, state.blendConstantColor.b, state.blendConstantColor.a });
    if (renderState.depthStencilState.stencilEnable)
    {
        const uint8_t reference = renderState.depthStencilState.dynamicStencilRef ? state.dynamicStencilRefValue : renderState.depthStencilState.stencilRefValue;
        core.CmdSetStencilReference(*commands, reference, reference);
    }
    for (const nvrhi::VertexBufferBinding& binding : state.vertexBuffers)
    {
        nri::VertexBufferDesc buffer = {};
        buffer.buffer = checked_cast<Buffer*>(binding.buffer)->buffer;
        buffer.offset = binding.offset;
        if (pipeline->getDesc().inputLayout)
            for (const nvrhi::VertexAttributeDesc& attribute : checked_cast<InputLayout*>(pipeline->getDesc().inputLayout.Get())->attributes)
                if (attribute.bufferIndex == binding.slot)
                    buffer.stride = attribute.elementStride;
        core.CmdSetVertexBuffers(*commands, binding.slot, &buffer, 1);
    }
    if (state.indexBuffer.buffer)
        core.CmdSetIndexBuffer(*commands, *checked_cast<Buffer*>(state.indexBuffer.buffer)->buffer, state.indexBuffer.offset,
            state.indexBuffer.format == nvrhi::Format::R16_UINT ? nri::IndexType::UINT16 : nri::IndexType::UINT32);
}

void CommandList::PrepareDraw()
{
    if (m_volatileWritten)
        BindSets();
}

void CommandList::draw(const nvrhi::DrawArguments& args)
{
    PrepareDraw();
    m_device.core.CmdDraw(Work(), { args.vertexCount, args.instanceCount, args.startVertexLocation, args.startInstanceLocation });
}

void CommandList::drawIndexed(const nvrhi::DrawArguments& args)
{
    PrepareDraw();
    m_device.core.CmdDrawIndexed(Work(), { args.vertexCount, args.instanceCount, args.startIndexLocation, int32_t(args.startVertexLocation),
        args.startInstanceLocation });
}

void CommandList::drawIndirect(uint32_t offset, uint32_t count)
{
    PrepareDraw();
    m_device.core.CmdDrawIndirect(Work(), *m_indirect->buffer, offset, count, sizeof(nvrhi::DrawIndirectArguments), nullptr, 0);
}

void CommandList::drawIndexedIndirect(uint32_t offset, uint32_t count)
{
    PrepareDraw();
    m_device.core.CmdDrawIndexedIndirect(Work(), *m_indirect->buffer, offset, count, sizeof(nvrhi::DrawIndexedIndirectArguments), nullptr, 0);
}

void CommandList::setComputeState(const nvrhi::ComputeState& state)
{
    ComputePipeline* pipeline = checked_cast<ComputePipeline*>(state.pipeline);
    Keep(pipeline);
    Keep(state.indirectParams);
    m_indirect = state.indirectParams ? checked_cast<Buffer*>(state.indirectParams) : nullptr;
    EndRendering();
    if (m_automaticBarriers)
    {
        for (nvrhi::IBindingSet* set : state.bindings)
            setResourceStatesForBindingSet(set);
        if (state.indirectParams)
            setBufferState(state.indirectParams, nvrhi::ResourceStates::IndirectArgument);
    }
    commitBarriers();
    Bind(nri::BindPoint::COMPUTE, pipeline->bindings, state.bindings);
    m_device.core.CmdSetPipeline(*commands, *pipeline->pipeline);
}

void CommandList::dispatch(uint32_t x, uint32_t y, uint32_t z)
{
    PrepareDraw();
    m_device.core.CmdDispatch(Work(), { x, y, z });
}

void CommandList::dispatchIndirect(uint32_t offset)
{
    PrepareDraw();
    m_device.core.CmdDispatchIndirect(Work(), *m_indirect->buffer, offset);
}

void CommandList::beginMarker(const char* name)
{
    m_device.core.CmdBeginAnnotation(*commands, name, 0);
}

void CommandList::endMarker()
{
    m_device.core.CmdEndAnnotation(*commands);
}

void CommandList::beginTrackingTextureState(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, nvrhi::ResourceStates state)
{
    m_states.beginTrackingTextureState(checked_cast<Texture*>(t), subresources, state);
}

void CommandList::setTextureState(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, nvrhi::ResourceStates state)
{
    Keep(t);
    m_states.requireTextureState(checked_cast<Texture*>(t), subresources, state);
}

void CommandList::setPermanentTextureState(nvrhi::ITexture* t, nvrhi::ResourceStates state)
{
    Keep(t);
    m_states.setPermanentTextureState(checked_cast<Texture*>(t), nvrhi::AllSubresources, state);
}

void CommandList::setEnableUavBarriersForTexture(nvrhi::ITexture* t, bool enable)
{
    m_states.setEnableUavBarriersForTexture(checked_cast<Texture*>(t), enable);
}

nvrhi::ResourceStates CommandList::getTextureSubresourceState(nvrhi::ITexture* t, nvrhi::ArraySlice slice, nvrhi::MipLevel mip)
{
    return m_states.getTextureSubresourceState(checked_cast<Texture*>(t), slice, mip);
}

void CommandList::commitBarriers()
{
    std::vector<nri::TextureBarrierDesc> barriers;
    for (const nvrhi::TextureBarrier& wanted : m_states.getTextureBarriers())
    {
        nri::TextureBarrierDesc barrier = {};
        barrier.texture = static_cast<Texture*>(wanted.texture)->texture;
        barrier.before = ToNri(wanted.stateBefore);
        barrier.after = ToNri(wanted.stateAfter);
        barrier.mipOffset = nri::Dim_t(wanted.entireTexture ? 0 : wanted.mipLevel);
        barrier.mipNum = wanted.entireTexture ? nri::REMAINING : nri::Dim_t(1);
        barrier.layerOffset = nri::Dim_t(wanted.entireTexture ? 0 : wanted.arraySlice);
        barrier.layerNum = wanted.entireTexture ? nri::REMAINING : nri::Dim_t(1);
        barriers.push_back(barrier);
    }
    std::vector<nri::BufferBarrierDesc> bufferBarriers;
    std::vector<nri::GlobalBarrierDesc> globalBarriers;
    for (const nvrhi::BufferBarrier& wanted : m_states.getBufferBarriers())
    {
        const nri::AccessLayoutStage before = ToNri(wanted.stateBefore), after = ToNri(wanted.stateAfter);
        nri::BufferBarrierDesc barrier = {};
        barrier.buffer = static_cast<TrackedBuffer*>(wanted.buffer)->buffer;
        if (!barrier.buffer)
        {
            globalBarriers.push_back({ { before.access, before.stages }, { after.access, after.stages } });
            continue;
        }
        barrier.before = { before.access, before.stages };
        barrier.after = { after.access, after.stages };
        bufferBarriers.push_back(barrier);
    }
    m_states.clearBarriers();
    if (barriers.empty() && bufferBarriers.empty() && globalBarriers.empty())
        return;
    EndRendering();
    nri::BarrierDesc desc = {};
    desc.textures = barriers.data();
    desc.textureNum = uint32_t(barriers.size());
    desc.buffers = bufferBarriers.data();
    desc.bufferNum = uint32_t(bufferBarriers.size());
    desc.globals = globalBarriers.data();
    desc.globalNum = uint32_t(globalBarriers.size());
    m_device.core.CmdBarrier(*commands, desc);
}

nvrhi::IDevice* CommandList::getDevice()
{
    return &m_device;
}
}
