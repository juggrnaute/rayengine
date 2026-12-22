// RayEngine - NVRHI on NRI: making things, and handing work to the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "NriBackend.h"
#include "NriObjects.h"
#include "NriTranslate.h"

using nvrhi::checked_cast;

namespace ray::mac
{
static void Forward(nri::Message type, const char* file, uint32_t line, const char* text, void* callback)
{
    if (type == nri::Message::INFO)
        return;
    const std::string message = std::string("NRI: ") + text + " (" + (file ? file : "") + ":" + std::to_string(line) + ")";
    static_cast<nvrhi::IMessageCallback*>(callback)->message(
        type == nri::Message::ERROR ? nvrhi::MessageSeverity::Error : nvrhi::MessageSeverity::Warning, message.c_str());
}

// A shader Apple's compiler refuses isn't the end: the engine has a fallback, or keeps the last one that worked. Any other
// error is a mistake in what we ask of NRI, and stops the program there, before the GPU gets it.
thread_local bool g_makingPipeline = false; // (some are made on a background thread)

MakingPipeline::MakingPipeline() { g_makingPipeline = true; }
MakingPipeline::~MakingPipeline() { g_makingPipeline = false; }

static void StopUnlessMakingPipeline(void*)
{
    if (!g_makingPipeline)
        __builtin_trap();
}

nvrhi::DeviceHandle CreateNriDevice(Gpu gpu, nvrhi::IMessageCallback* messages)
{
    Device* device = new Device(messages);
    nvrhi::DeviceHandle handle = nvrhi::DeviceHandle::Create(device);
    return device->Create(gpu) ? handle : nullptr;
}

nvrhi::Object Texture::getNativeObject(nvrhi::ObjectType type)
{
    return type == kMetalTexture && !m_device.pretend ? nvrhi::Object(m_device.core.GetTextureNativeObject(texture)) : nullptr;
}

std::string GpuName(nvrhi::IDevice* device)
{
    const Device* nriDevice = checked_cast<Device*>(device);
    return nriDevice->core.GetDeviceDesc(*nriDevice->device).adapterDesc.name;
}

static Device* g_newest = nullptr;

bool VideoMemory(uint64_t& used, uint64_t& budget)
{
    nri::VideoMemoryInfo info = {};
    if (!g_newest || g_newest->pretend || g_newest->helper.QueryVideoMemoryInfo(*g_newest->device, nri::MemoryLocation::DEVICE, info) != nri::Result::SUCCESS)
        return false;
    used = info.usageSize;
    budget = info.budgetSize;
    return budget > 0;
}

bool Device::Create(Gpu gpu)
{
    const nri::GraphicsAPI api = gpu == Gpu::None ? nri::GraphicsAPI::NONE : nri::GraphicsAPI::METAL;
    unsent = gpu == Gpu::MetalUnsent;
    nri::AdapterDesc adapter = {};
    uint32_t adapterCount = 1;
    nri::DeviceCreationDesc desc = {};
    desc.graphicsAPI = api;
    desc.enableNRIValidation = true;
    desc.callbackInterface.MessageCallback = Forward;
    desc.callbackInterface.AbortExecution = StopUnlessMakingPipeline;
    desc.callbackInterface.userArg = messages;
    if (api != nri::GraphicsAPI::NONE)
    {
        if (!Ok(nri::nriEnumerateAdapters(&adapter, adapterCount), "list the GPUs"))
            return false;
        desc.adapterDesc = &adapter;
    }
    pretend = api == nri::GraphicsAPI::NONE;
    if (!Ok(nri::nriCreateDevice(desc, device), "create the device")
        || !Ok(nri::nriGetInterface(*device, NRI_INTERFACE(nri::CoreInterface), &core), "get NRI's functions")
        || !Ok(nri::nriGetInterface(*device, NRI_INTERFACE(nri::HelperInterface), &helper), "get NRI's helpers"))
        return false;
    g_newest = this;
    hasRays = core.GetDeviceDesc(*device).tiers.rayTracing != 0;
    return (!hasRays || Ok(nri::nriGetInterface(*device, NRI_INTERFACE(nri::RayTracingInterface), &rays), "get NRI's ray tracing functions"))
        && Ok(core.GetQueue(*device, nri::QueueType::GRAPHICS, 0, queue), "get the queue")
        && Ok(core.CreateFence(*device, {}, m_fence), "create the fence");
}

Device::~Device()
{
    if (g_newest == this)
        g_newest = nullptr;
    if (queue)
        waitForIdle();
    m_clearLayout = nullptr;
    for (const auto& [instance, view] : m_retired)
        core.DestroyDescriptor(view);
    DestroyTimers();
    DestroyClassic();
    if (m_fence)
        core.DestroyFence(m_fence);
    if (device)
        nri::nriDestroyDevice(device);
}

bool Device::Ok(nri::Result result, const char* what)
{
    if (result == nri::Result::SUCCESS)
        return true;
    const std::string text = std::string("NRI couldn't ") + what + " (result " + std::to_string(int(result)) + ")";
    messages->message(nvrhi::MessageSeverity::Error, text.c_str());
    return false;
}

void Device::WaitFor(uint64_t instance)
{
    if (instance && !unsent)
        core.Wait(*m_fence, instance);
}

uint64_t Device::Finished()
{
    return pretend || unsent ? m_submitted : core.GetFenceValue(*m_fence);
}

void Device::Retire(nri::Descriptor* view)
{
    if (view)
        m_retired.push_back({ m_submitted, view });
}

void Device::runGarbageCollection()
{
    const uint64_t finished = Finished();
    size_t kept = 0;
    for (const auto& retired : m_retired)
    {
        if (retired.first > finished)
            m_retired[kept++] = retired;
        else
            core.DestroyDescriptor(retired.second);
    }
    m_retired.resize(kept);
}

bool Device::waitForIdle()
{
    return Ok(core.QueueWaitIdle(queue), "wait for the GPU");
}

Texture::~Texture()
{
    if (texture)
        m_device.core.DestroyTexture(texture);
}

static nri::TextureDesc NriDescOf(const nvrhi::TextureDesc& desc)
{
    using D = nvrhi::TextureDimension;
    nri::TextureDesc nriDesc = {};
    nriDesc.type = desc.dimension == D::Texture3D ? nri::TextureType::TEXTURE_3D
        : desc.dimension == D::Texture1D || desc.dimension == D::Texture1DArray ? nri::TextureType::TEXTURE_1D : nri::TextureType::TEXTURE_2D;
    nriDesc.usage = UsageOf(desc);
    nriDesc.format = ToNri(desc.format);
    nriDesc.width = nri::Dim_t(desc.width);
    nriDesc.height = nri::Dim_t(desc.height);
    nriDesc.depth = nri::Dim_t(desc.depth);
    nriDesc.mipNum = nri::Dim_t(desc.mipLevels);
    nriDesc.layerNum = nri::Dim_t(desc.arraySize);
    nriDesc.sampleNum = nri::Sample_t(desc.sampleCount);
    return nriDesc;
}

nvrhi::MemoryRequirements Device::getTextureMemoryRequirements(nvrhi::ITexture* t)
{
    nri::MemoryDesc memory = {};
    core.GetTextureMemoryDesc2(*device, NriDescOf(t->getDesc()), nri::MemoryLocation::DEVICE, memory);
    return { memory.size, memory.alignment };
}

nvrhi::TextureHandle Device::createTexture(const nvrhi::TextureDesc& desc)
{
    if (desc.isVirtual || desc.isTiled)
        Missing("createTexture without memory of its own, or in tiles");
    const nri::TextureDesc nriDesc = NriDescOf(desc);
    Texture* result = new Texture(*this, desc);
    nvrhi::TextureHandle handle = nvrhi::TextureHandle::Create(result);
    if (!Ok(core.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 0.0f, nriDesc, result->texture), "create a texture"))
        return nullptr;
    core.SetDebugName(result->texture, desc.debugName.c_str());
    return handle;
}

StagingTexture::~StagingTexture()
{
    if (buffer)
        m_device.core.DestroyBuffer(buffer);
}

nvrhi::StagingTextureHandle Device::createStagingTexture(const nvrhi::TextureDesc& desc, nvrhi::CpuAccessMode access)
{
    const nvrhi::FormatInfo& format = nvrhi::getFormatInfo(desc.format);
    if (access != nvrhi::CpuAccessMode::Read || desc.mipLevels != 1 || desc.arraySize != 1 || desc.depth != 1 || format.blockSize != 1)
        Missing("createStagingTexture of anything but one readable, uncompressed 2D image");
    auto align = [](uint32_t value, uint32_t to) { return to ? (value + to - 1) / to * to : value; };
    const auto& alignment = core.GetDeviceDesc(*device).memoryAlignment;
    StagingTexture* result = new StagingTexture(*this, desc);
    nvrhi::StagingTextureHandle handle = nvrhi::StagingTextureHandle::Create(result);
    result->layout.rowPitch = align(desc.width * format.bytesPerBlock, alignment.uploadBufferTextureRow);
    result->layout.slicePitch = align(result->layout.rowPitch * desc.height, alignment.uploadBufferTextureSlice);
    nri::BufferDesc bufferDesc = {};
    bufferDesc.size = result->layout.slicePitch;
    if (!Ok(core.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 0.0f, bufferDesc, result->buffer), "create a staging texture"))
        return nullptr;
    return handle;
}

void* Device::mapStagingTexture(nvrhi::IStagingTexture* t, const nvrhi::TextureSlice& slice, nvrhi::CpuAccessMode, size_t* rowPitch)
{
    if (slice.x || slice.y || slice.z || slice.mipLevel || slice.arraySlice)
        Missing("mapStagingTexture of part of a texture");
    StagingTexture* staging = checked_cast<StagingTexture*>(t);
    WaitFor(staging->lastInstance); // the copy into it may still be running
    *rowPitch = staging->layout.rowPitch;
    return core.MapBuffer(*staging->buffer, 0, nri::WHOLE_SIZE);
}

void Device::unmapStagingTexture(nvrhi::IStagingTexture* t)
{
    core.UnmapBuffer(*checked_cast<StagingTexture*>(t)->buffer);
}

nvrhi::ShaderHandle Device::createShader(const nvrhi::ShaderDesc& desc, const void* code, size_t size)
{
    return nvrhi::ShaderHandle::Create(new Shader(desc, code, size));
}

Framebuffer::~Framebuffer()
{
    for (nri::Descriptor* color : colors)
        m_device.core.DestroyDescriptor(color);
    if (depth)
        m_device.core.DestroyDescriptor(depth);
}

nvrhi::FramebufferHandle Device::createFramebuffer(const nvrhi::FramebufferDesc& desc)
{
    if (desc.shadingRateAttachment.texture)
        Missing("createFramebuffer with a shading rate");
    Framebuffer* result = new Framebuffer(*this, desc);
    nvrhi::FramebufferHandle handle = nvrhi::FramebufferHandle::Create(result);
    auto add = [&](const nvrhi::FramebufferAttachment& attachment, nri::TextureView type) -> nri::Descriptor* {
        Texture* texture = checked_cast<Texture*>(attachment.texture);
        const nvrhi::TextureSubresourceSet part = attachment.subresources.resolve(texture->getDesc(), true);
        nri::TextureViewDesc view = {};
        view.texture = texture->texture;
        view.type = type;
        if (type == nri::TextureView::DEPTH_STENCIL_ATTACHMENT && attachment.isReadOnly)
            view.layout = nri::Layout::DEPTH_STENCIL_READONLY;
        view.format = ToNri(attachment.format == nvrhi::Format::UNKNOWN ? texture->getDesc().format : attachment.format);
        view.mipOffset = nri::Dim_t(part.baseMipLevel);
        view.mipNum = 1;
        view.layerOffset = nri::Dim_t(part.baseArraySlice);
        view.layerNum = nri::Dim_t(part.numArraySlices);
        nri::Descriptor* target = nullptr;
        if (!Ok(core.CreateTextureView(view, target), "create a render target's view"))
            return nullptr;
        result->textures.push_back(texture);
        return target;
    };
    for (const nvrhi::FramebufferAttachment& attachment : desc.colorAttachments)
    {
        nri::Descriptor* color = add(attachment, nri::TextureView::COLOR_ATTACHMENT);
        if (!color)
            return nullptr;
        result->colors.push_back(color);
    }
    if (desc.depthAttachment.texture && !(result->depth = add(desc.depthAttachment, nri::TextureView::DEPTH_STENCIL_ATTACHMENT)))
        return nullptr;
    return handle;
}

GraphicsPipeline::~GraphicsPipeline()
{
    if (pipeline)
        m_device.core.DestroyPipeline(pipeline);
    if (bindings.layout)
        m_device.core.DestroyPipelineLayout(bindings.layout);
}

nvrhi::InputLayoutHandle Device::createInputLayout(const nvrhi::VertexAttributeDesc* attributes, uint32_t count, nvrhi::IShader*)
{
    return nvrhi::InputLayoutHandle::Create(new InputLayout(attributes, count));
}

static nri::ShaderDesc ToNri(const nvrhi::IShader* handle, nri::StageBits stage)
{
    const Shader* shader = checked_cast<const Shader*>(handle);
    nri::ShaderDesc result = {};
    result.stage = stage;
    result.bytecode = shader->bytecode.data();
    result.size = shader->bytecode.size();
    result.entryPointName = shader->getDesc().entryName.c_str();
    return result;
}

static nri::StencilDesc ToNri(const nvrhi::DepthStencilState& state, const nvrhi::DepthStencilState::StencilOpDesc& face)
{
    return { ToNri(face.stencilFunc), ToNri(face.failOp), ToNri(face.passOp), ToNri(face.depthFailOp), state.stencilWriteMask, state.stencilReadMask };
}

nvrhi::GraphicsPipelineHandle Device::createGraphicsPipeline(const nvrhi::GraphicsPipelineDesc& desc, nvrhi::FramebufferInfo const& info)
{
    const nvrhi::RasterState& raster = desc.renderState.rasterState;
    const nvrhi::DepthStencilState& depthStencil = desc.renderState.depthStencilState;
    if (!desc.VS || desc.HS || desc.DS || desc.GS)
        Missing("createGraphicsPipeline with geometry or tessellation shaders");
    if (raster.conservativeRasterEnable)
        Missing("createGraphicsPipeline with conservative raster");

    GraphicsPipeline* result = new GraphicsPipeline(*this, desc, info);
    nvrhi::GraphicsPipelineHandle handle = nvrhi::GraphicsPipelineHandle::Create(result);
    std::vector<nri::ShaderDesc> shaders = { ToNri(desc.VS.Get(), nri::StageBits::VERTEX_SHADER) };
    nri::StageBits stages = nri::StageBits::VERTEX_SHADER;
    if (desc.PS)
    {
        shaders.push_back(ToNri(desc.PS.Get(), nri::StageBits::FRAGMENT_SHADER));
        stages = stages | nri::StageBits::FRAGMENT_SHADER;
    }
    if (!CreatePipelineLayout(desc.bindingLayouts, stages, result->bindings))
        return nullptr;

    std::vector<nri::VertexAttributeDesc> attributes;
    std::vector<nri::VertexStreamDesc> streams; // one for each vertex buffer
    if (desc.inputLayout)
        for (const nvrhi::VertexAttributeDesc& from : checked_cast<InputLayout*>(desc.inputLayout.Get())->attributes)
        {
            size_t stream = 0;
            while (stream < streams.size() && streams[stream].bindingSlot != from.bufferIndex)
                stream++;
            if (stream == streams.size())
            {
                nri::VertexStreamDesc added = {};
                added.bindingSlot = uint16_t(from.bufferIndex);
                added.stepRate = from.isInstanced ? nri::VertexStreamStepRate::PER_INSTANCE : nri::VertexStreamStepRate::PER_VERTEX;
                added.stride = uint16_t(from.elementStride);
                streams.push_back(added);
            }
            for (uint32_t i = 0; i < from.arraySize; i++)
            {
                nri::VertexAttributeDesc attribute = {};
                attribute.d3d = { from.name.c_str(), i };
                attribute.vk.location = uint32_t(attributes.size());
                attribute.offset = from.offset + i * nvrhi::getFormatInfo(from.format).bytesPerBlock;
                attribute.format = ToNri(from.format);
                attribute.streamIndex = uint16_t(stream);
                attributes.push_back(attribute);
            }
        }
    const nri::VertexInputDesc vertexInput = { attributes.data(), uint8_t(attributes.size()), streams.data(), uint8_t(streams.size()) };

    std::vector<nri::ColorAttachmentDesc> colors;
    for (size_t i = 0; i < info.colorFormats.size(); i++)
        colors.push_back(ToNri(desc.renderState.blendState.targets[i], info.colorFormats[i]));
    nri::MultisampleDesc multisample = {};
    multisample.sampleMask = nri::ALL;
    multisample.sampleNum = nri::Sample_t(info.sampleCount);
    multisample.alphaToCoverage = desc.renderState.blendState.alphaToCoverageEnable;

    nri::GraphicsPipelineDesc nriDesc = {};
    nriDesc.pipelineLayout = result->bindings.layout;
    nriDesc.vertexInput = attributes.empty() ? nullptr : &vertexInput;
    nriDesc.inputAssembly.topology = ToNri(desc.primType);
    nriDesc.rasterization.fillMode = raster.fillMode == nvrhi::RasterFillMode::Solid ? nri::FillMode::SOLID : nri::FillMode::WIREFRAME;
    nriDesc.rasterization.cullMode = raster.cullMode == nvrhi::RasterCullMode::None ? nri::CullMode::NONE
        : raster.cullMode == nvrhi::RasterCullMode::Front ? nri::CullMode::FRONT : nri::CullMode::BACK;
    nriDesc.rasterization.frontCounterClockwise = raster.frontCounterClockwise;
    nriDesc.rasterization.depthClamp = !raster.depthClipEnable;
    nriDesc.rasterization.depthBias = { float(raster.depthBias), raster.depthBiasClamp, raster.slopeScaledDepthBias };
    nriDesc.multisample = info.sampleCount > 1 ? &multisample : nullptr;
    nriDesc.outputMerger.colors = colors.data();
    nriDesc.outputMerger.colorNum = uint32_t(colors.size());
    if (info.depthFormat != nvrhi::Format::UNKNOWN)
    {
        nriDesc.outputMerger.depthStencilFormat = ToNri(info.depthFormat);
        if (depthStencil.depthTestEnable) // (with the test off nothing is written either, as in D3D12)
        {
            nriDesc.outputMerger.depth.compareOp = ToNri(depthStencil.depthFunc);
            nriDesc.outputMerger.depth.write = depthStencil.depthWriteEnable;
        }
        if (depthStencil.stencilEnable)
        {
            nriDesc.outputMerger.stencil.front = ToNri(depthStencil, depthStencil.frontFaceStencil);
            nriDesc.outputMerger.stencil.back = ToNri(depthStencil, depthStencil.backFaceStencil);
        }
    }
    nriDesc.shaders = shaders.data();
    nriDesc.shaderNum = uint32_t(shaders.size());
    const MakingPipeline making;
    if (!Ok(core.CreateGraphicsPipeline(*device, nriDesc, result->pipeline), "create a pipeline (converts the shaders)"))
        return nullptr;
    return handle;
}

ComputePipeline::~ComputePipeline()
{
    if (pipeline)
        m_device.core.DestroyPipeline(pipeline);
    if (bindings.layout)
        m_device.core.DestroyPipelineLayout(bindings.layout);
}

nvrhi::ComputePipelineHandle Device::createComputePipeline(const nvrhi::ComputePipelineDesc& desc)
{
    ComputePipeline* result = new ComputePipeline(*this, desc);
    nvrhi::ComputePipelineHandle handle = nvrhi::ComputePipelineHandle::Create(result);
    if (!CreatePipelineLayout(desc.bindingLayouts, nri::StageBits::COMPUTE_SHADER, result->bindings))
        return nullptr;
    nri::ComputePipelineDesc nriDesc = {};
    nriDesc.pipelineLayout = result->bindings.layout;
    nriDesc.shader = ToNri(desc.CS.Get(), nri::StageBits::COMPUTE_SHADER);
    const MakingPipeline making;
    return Ok(core.CreateComputePipeline(*device, nriDesc, result->pipeline), "create a compute pipeline (converts the shader)") ? handle : nullptr;
}

void Device::setEventQuery(nvrhi::IEventQuery* query, nvrhi::CommandQueue)
{
    checked_cast<EventQuery*>(query)->instance = m_submitted;
}

bool Device::pollEventQuery(nvrhi::IEventQuery* query)
{
    return checked_cast<EventQuery*>(query)->instance <= Finished();
}

void Device::waitEventQuery(nvrhi::IEventQuery* query)
{
    WaitFor(checked_cast<EventQuery*>(query)->instance);
}

void Device::resetEventQuery(nvrhi::IEventQuery* query)
{
    checked_cast<EventQuery*>(query)->instance = 0;
}

nvrhi::CommandListHandle Device::createCommandList(const nvrhi::CommandListParameters& params)
{
    if (params.queueType != nvrhi::CommandQueue::Graphics)
        Missing("createCommandList for the compute or copy queue");
    CommandList* result = new CommandList(*this, params);
    nvrhi::CommandListHandle handle = nvrhi::CommandListHandle::Create(result);
    return result->Create() ? handle : nullptr;
}

uint64_t Device::executeCommandLists(nvrhi::ICommandList* const* lists, size_t count, nvrhi::CommandQueue executionQueue)
{
    if (executionQueue != nvrhi::CommandQueue::Graphics)
        Missing("executeCommandLists on the compute or copy queue");
    nri::FenceSubmitDesc signal = {};
    signal.fence = m_fence;
    signal.value = m_submitted + 1;
    signal.stages = nri::StageBits::ALL;
    std::vector<nri::CommandBuffer*> buffers;
    bool classic = false;
    for (size_t i = 0; i < count; i++)
    {
        const Recording& recording = checked_cast<CommandList*>(lists[i])->Recorded();
        buffers.insert(buffers.end(), recording.parts.begin(), recording.parts.begin() + recording.partsUsed);
        classic = classic || !recording.classic.empty();
    }
    if (classic && count > 1)
        Missing("executeCommandLists of several lists, one with classic Metal work in it");
    nri::QueueSubmitDesc submit = {};
    submit.commandBuffers = buffers.data();
    submit.commandBufferNum = uint32_t(buffers.size());
    submit.signalFences = &signal;
    submit.signalFenceNum = 1;
    if (!unsent && classic && !SubmitWithClassic(checked_cast<CommandList*>(lists[0])->Recorded(), signal))
        return 0;
    if (!unsent && !classic && !Ok(core.QueueSubmit(*queue, submit), "submit to the GPU"))
        return 0;
    m_submitted++;
    for (size_t i = 0; i < count; i++)
        checked_cast<CommandList*>(lists[i])->Submitted(m_submitted);
    return m_submitted;
}
}
