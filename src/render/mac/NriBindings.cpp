// RayEngine - NVRHI on NRI: buffers, and giving shaders their data.
// Copyright (c) 2026 RayEngine contributors.

#include "NriObjects.h"
#include "NriRays.h"
#include "NriTranslate.h"

#include <algorithm>
#include <cstring>

using nvrhi::checked_cast;

namespace ray::mac
{
Buffer::~Buffer()
{
    for (const Version& version : versions)
        if (version.view)
            m_device.core.DestroyDescriptor(version.view);
    if (buffer)
        m_device.core.DestroyBuffer(buffer);
}

nvrhi::GpuVirtualAddress Buffer::getGpuVirtualAddress() const
{
    return m_device.core.GetBufferDeviceAddress(*buffer);
}

static nri::MemoryLocation MemoryOf(const nvrhi::BufferDesc& desc)
{
    return desc.cpuAccess == nvrhi::CpuAccessMode::Read ? nri::MemoryLocation::HOST_READBACK
        : desc.cpuAccess == nvrhi::CpuAccessMode::Write ? nri::MemoryLocation::HOST_UPLOAD : nri::MemoryLocation::DEVICE;
}

static nri::BufferDesc NriDescOf(const nvrhi::BufferDesc& desc)
{
    nri::BufferDesc nriDesc = {};
    nriDesc.size = desc.byteSize;
    nriDesc.structureStride = desc.structStride;
    nriDesc.byteAddress = desc.canHaveRawViews;
    // (One the CPU reads is only ever copied into.)
    nriDesc.usage = desc.cpuAccess == nvrhi::CpuAccessMode::Read ? nri::BufferUsageBits::NONE : UsageOf(desc);
    return nriDesc;
}

nvrhi::MemoryRequirements Device::getBufferMemoryRequirements(nvrhi::IBuffer* b)
{
    nri::MemoryDesc memory = {};
    core.GetBufferMemoryDesc2(*device, NriDescOf(b->getDesc()), MemoryOf(b->getDesc()), memory);
    return { memory.size, memory.alignment };
}

void* Device::mapBuffer(nvrhi::IBuffer* b, nvrhi::CpuAccessMode)
{
    Buffer* buffer = checked_cast<Buffer*>(b);
    if (buffer->getDesc().cpuAccess == nvrhi::CpuAccessMode::None)
        Missing("mapBuffer of a buffer made without CPU access");
    WaitFor(buffer->lastInstance); // the copy into it may still be running
    return core.MapBuffer(*buffer->buffer, 0, nri::WHOLE_SIZE);
}

void Device::unmapBuffer(nvrhi::IBuffer* b)
{
    core.UnmapBuffer(*checked_cast<Buffer*>(b)->buffer);
}

nvrhi::BufferHandle Device::createBuffer(const nvrhi::BufferDesc& desc)
{
    if (desc.isVirtual)
        Missing("createBuffer without memory of its own");
    nri::BufferDesc nriDesc = NriDescOf(desc);
    Buffer* result = new Buffer(*this, desc);
    nvrhi::BufferHandle handle = nvrhi::BufferHandle::Create(result);
    if (desc.isVolatile)
    {
        if (!desc.isConstantBuffer || !desc.maxVersions)
            Missing("createBuffer of a volatile buffer that isn't a constant buffer with a number of versions");
        result->versionStride = (desc.byteSize + 255) / 256 * 256; // what D3D12 wants; Metal is content with less
        result->versions.resize(desc.maxVersions);
        nriDesc.size = result->versionStride * desc.maxVersions;
        nriDesc.usage = nri::BufferUsageBits::CONSTANT;
        if (!Ok(core.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_UPLOAD, 0.0f, nriDesc, result->buffer), "create a volatile buffer"))
            return nullptr;
        for (uint32_t i = 0; i < desc.maxVersions; i++)
        {
            nri::BufferViewDesc view = {};
            view.buffer = result->buffer;
            view.type = nri::BufferView::CONSTANT_BUFFER;
            view.offset = i * result->versionStride;
            view.size = result->versionStride;
            if (!Ok(core.CreateBufferView(view, result->versions[i].view), "create a volatile buffer's view"))
                return nullptr;
        }
        core.SetDebugName(result->buffer, desc.debugName.c_str());
        return handle;
    }
    if (!Ok(core.CreateCommittedBuffer(*device, MemoryOf(desc), 0.0f, nriDesc, result->buffer), "create a buffer"))
        return nullptr;
    core.SetDebugName(result->buffer, desc.debugName.c_str());
    return handle;
}

nvrhi::ShaderLibraryHandle Device::createShaderLibrary(const void* code, size_t size)
{
    return nvrhi::ShaderLibraryHandle::Create(new ShaderLibrary(code, size));
}

static nri::DescriptorType DescriptorTypeOf(nvrhi::ResourceType type)
{
    using R = nvrhi::ResourceType;
    using D = nri::DescriptorType;
    switch (type)
    {
    case R::Texture_SRV: return D::TEXTURE;
    case R::Texture_UAV: return D::STORAGE_TEXTURE;
    case R::TypedBuffer_SRV: return D::BUFFER;
    case R::TypedBuffer_UAV: return D::STORAGE_BUFFER;
    case R::StructuredBuffer_SRV:
    case R::RawBuffer_SRV: return D::STRUCTURED_BUFFER;
    case R::StructuredBuffer_UAV:
    case R::RawBuffer_UAV: return D::STORAGE_STRUCTURED_BUFFER;
    case R::ConstantBuffer: return D::CONSTANT_BUFFER;
    case R::RayTracingAccelStruct: return D::ACCELERATION_STRUCTURE;
    // Volatile constant buffers change address with every write, so they'd suit NRI's root descriptors; but NRI wants
    // those in a register space no set uses, and the engine's shaders keep everything in space 0. So: BindingSet::SetFor.
    case R::VolatileConstantBuffer: return D::CONSTANT_BUFFER;
    case R::Sampler: return D::SAMPLER;
    default: Missing("bind this kind of resource");
    }
}

Sampler::~Sampler()
{
    if (view)
        m_device.core.DestroyDescriptor(view);
}

nvrhi::SamplerHandle Device::createSampler(const nvrhi::SamplerDesc& desc)
{
    if (desc.reductionType != nvrhi::SamplerReductionType::Standard)
        Missing("createSampler that compares, or takes the smallest or largest");
    auto filter = [](bool linear) { return linear ? nri::Filter::LINEAR : nri::Filter::NEAREST; };
    auto address = [](nvrhi::SamplerAddressMode mode) {
        switch (mode)
        {
        case nvrhi::SamplerAddressMode::Wrap: return nri::AddressMode::REPEAT;
        case nvrhi::SamplerAddressMode::Border: return nri::AddressMode::CLAMP_TO_BORDER;
        case nvrhi::SamplerAddressMode::Mirror: return nri::AddressMode::MIRRORED_REPEAT;
        case nvrhi::SamplerAddressMode::MirrorOnce: return nri::AddressMode::MIRROR_CLAMP_TO_EDGE;
        default: return nri::AddressMode::CLAMP_TO_EDGE;
        }
    };
    nri::SamplerDesc nriDesc = {};
    nriDesc.filters = { filter(desc.minFilter), filter(desc.magFilter), filter(desc.mipFilter), nri::FilterOp::AVERAGE };
    nriDesc.anisotropy = uint8_t(desc.maxAnisotropy);
    nriDesc.mipBias = desc.mipBias;
    nriDesc.mipMax = 1000.0f;
    nriDesc.addressModes = { address(desc.addressU), address(desc.addressV), address(desc.addressW) };
    // NRI's checks refuse a border colour nothing uses; NVRHI's default is white.
    const nvrhi::SamplerAddressMode border = nvrhi::SamplerAddressMode::Border;
    if (desc.addressU == border || desc.addressV == border || desc.addressW == border)
        nriDesc.borderColor.f = { desc.borderColor.r, desc.borderColor.g, desc.borderColor.b, desc.borderColor.a };
    Sampler* result = new Sampler(*this, desc);
    nvrhi::SamplerHandle handle = nvrhi::SamplerHandle::Create(result);
    return Ok(core.CreateSampler(*device, nriDesc, result->view), "create a sampler") ? handle : nullptr;
}

BindingLayout::~BindingLayout()
{
    if (setLayout)
        m_device.core.DestroyPipelineLayout(setLayout);
}

nvrhi::BindingLayoutHandle Device::createBindingLayout(const nvrhi::BindingLayoutDesc& desc)
{
    BindingLayout* result = new BindingLayout(*this, desc);
    nvrhi::BindingLayoutHandle handle = nvrhi::BindingLayoutHandle::Create(result);
    for (const nvrhi::BindingLayoutItem& item : desc.bindings)
    {
        if (item.type == nvrhi::ResourceType::PushConstants)
            continue;
        nri::DescriptorRangeDesc range = {};
        range.baseRegisterIndex = item.slot;
        range.descriptorNum = item.getArraySize();
        range.descriptorType = DescriptorTypeOf(item.type);
        range.shaderStages = ToNri(desc.visibility);
        if (range.descriptorNum > 1)
            range.flags = nri::DescriptorRangeBits::ARRAY | nri::DescriptorRangeBits::PARTIALLY_BOUND;
        result->ranges.push_back(range);
    }
    PipelineBindings bindings;
    nvrhi::BindingLayoutVector one;
    one.push_back(handle);
    if (!CreatePipelineLayout(one, ToNri(desc.visibility), bindings))
        return nullptr;
    result->setLayout = bindings.layout;
    return handle;
}

bool Device::CreatePipelineLayout(const nvrhi::BindingLayoutVector& layouts, nri::StageBits stages, PipelineBindings& result)
{
    std::vector<nri::DescriptorSetDesc> sets;
    std::vector<std::vector<nri::DescriptorRangeDesc>> ranges(layouts.size());
    auto addSet = [&](uint32_t space, const nri::DescriptorRangeDesc* first, size_t count) {
        for (const nri::DescriptorSetDesc& other : sets)
            if (other.registerSpace == space)
                Missing("a pipeline with two binding layouts in one register space");
        nri::DescriptorSetDesc set = {};
        set.registerSpace = space;
        set.ranges = first;
        set.rangeNum = uint32_t(count);
        sets.push_back(set);
    };
    nri::RootConstantDesc constants = {};
    uint32_t constantsSpace = 0;
    for (size_t i = 0; i < layouts.size(); i++)
    {
        if (const nvrhi::BindlessLayoutDesc* bindless = layouts[i]->getBindlessDesc())
        {
            ranges[i] = checked_cast<BindlessLayout*>(layouts[i].Get())->ranges;
            result.setIndices.push_back(int(sets.size()));
            for (size_t space = 0; space < ranges[i].size(); space++)
            {
                ranges[i][space].shaderStages = nri::StageBits(ranges[i][space].shaderStages & stages);
                addSet(bindless->registerSpaces[space].slot, &ranges[i][space], 1);
            }
            continue;
        }
        const BindingLayout* layout = checked_cast<BindingLayout*>(layouts[i].Get());
        const nvrhi::BindingLayoutDesc& desc = *layout->getDesc();
        for (const nvrhi::BindingLayoutItem& item : desc.bindings)
        {
            if (item.type != nvrhi::ResourceType::PushConstants)
                continue;
            constants.registerIndex = item.slot;
            constants.size = item.size;
            constants.shaderStages = stages;
            constantsSpace = desc.registerSpace;
        }
        ranges[i] = layout->ranges;
        for (nri::DescriptorRangeDesc& range : ranges[i])
            range.shaderStages = nri::StageBits(range.shaderStages & stages); // a layout may allow stages this pipeline hasn't got
        result.setIndices.push_back(ranges[i].empty() ? -1 : int(sets.size()));
        if (ranges[i].empty())
            continue;
        addSet(desc.registerSpace, ranges[i].data(), ranges[i].size());
    }
    result.pushConstantSize = constants.size;

    nri::PipelineLayoutDesc desc = {};
    desc.descriptorSets = sets.data();
    desc.descriptorSetNum = uint32_t(sets.size());
    desc.rootRegisterSpace = constantsSpace;
    desc.rootConstants = &constants;
    desc.rootConstantNum = constants.size ? 1 : 0;
    desc.shaderStages = stages;
    return Ok(core.CreatePipelineLayout(*device, desc, result.layout), "create a pipeline layout");
}

BindingSet::~BindingSet()
{
    for (nri::Descriptor* view : views)
        m_device.core.DestroyDescriptor(view);
    for (nri::DescriptorPool* pool : m_pools)
        m_device.core.DestroyDescriptorPool(pool);
}

nri::DescriptorSet* BindingSet::SetFor(const std::vector<uint32_t>& versions)
{
    const auto found = m_sets.find(versions);
    if (found != m_sets.end())
        return found->second;

    nri::CoreInterface& core = m_device.core;
    if (!m_poolSpace)
    {
        const uint32_t count = volatiles.empty() ? 1 : 16;
        nri::DescriptorSetDesc setDesc = {};
        setDesc.registerSpace = m_layout->getDesc()->registerSpace;
        setDesc.ranges = m_layout->ranges.data();
        setDesc.rangeNum = uint32_t(m_layout->ranges.size());
        nri::DescriptorPoolDesc poolDesc = {};
        nri::DescriptorPool* pool = nullptr;
        if (!m_device.Ok(nri::nriAccumulateDescriptorPoolDesc(poolDesc, setDesc, count, 0), "size a descriptor pool")
            || !m_device.Ok(core.CreateDescriptorPool(*m_device.device, poolDesc, pool), "create a descriptor pool"))
            return nullptr;
        m_pools.push_back(pool);
        m_poolSpace = count;
    }
    nri::DescriptorSet* set = nullptr;
    if (!m_device.Ok(core.AllocateDescriptorSets(*m_pools.back(), *m_layout->setLayout, 0, &set, 1, 0), "allocate a descriptor set"))
        return nullptr;
    m_poolSpace--;
    for (const Write& write : writes)
    {
        const nri::UpdateDescriptorRangeDesc update = { set, write.range, write.element, &write.view, 1 };
        core.UpdateDescriptorRanges(&update, 1);
    }
    for (size_t i = 0; i < volatiles.size(); i++)
    {
        const nri::UpdateDescriptorRangeDesc update = { set, volatiles[i].second, 0, &volatiles[i].first->versions[versions[i]].view, 1 };
        core.UpdateDescriptorRanges(&update, 1);
    }
    m_sets[versions] = set;
    return set;
}

static nri::Descriptor* CreateView(Device& device, const nvrhi::BindingSetItem& item)
{
    using R = nvrhi::ResourceType;
    nri::Descriptor* view = nullptr;
    if (item.type == R::Texture_SRV || item.type == R::Texture_UAV)
    {
        Texture* texture = checked_cast<Texture*>(item.resourceHandle);
        const nvrhi::TextureSubresourceSet part = item.subresources.resolve(texture->getDesc(), item.type == R::Texture_UAV);
        const nvrhi::TextureDesc& textureDesc = texture->getDesc();
        const nvrhi::TextureDimension dimension = item.dimension == nvrhi::TextureDimension::Unknown ? textureDesc.dimension : item.dimension;
        nri::TextureViewDesc desc = {};
        desc.texture = texture->texture;
        desc.type = ViewOf(dimension, item.type == R::Texture_UAV);
        desc.planes = PlanesOf(textureDesc.format, item.format);
        // (A depth texture's parts are told apart by `planes`; its format stays the texture's.)
        const bool isDepth = nvrhi::getFormatInfo(textureDesc.format).hasDepth;
        desc.format = ToNri(isDepth || item.format == nvrhi::Format::UNKNOWN ? textureDesc.format : item.format);
        desc.mipOffset = nri::Dim_t(part.baseMipLevel);
        desc.mipNum = nri::Dim_t(part.numMipLevels);
        desc.layerOffset = nri::Dim_t(part.baseArraySlice);
        desc.layerNum = nri::Dim_t(part.numArraySlices);
        device.Ok(device.core.CreateTextureView(desc, view), "create a texture's view");
        return view;
    }

    Buffer* buffer = checked_cast<Buffer*>(item.resourceHandle);
    if (!buffer)
        Missing("bind an empty buffer slot");
    const nvrhi::BufferDesc& bufferDesc = buffer->getDesc();
    const nvrhi::BufferRange range = item.range.resolve(bufferDesc);
    nri::BufferViewDesc desc = {};
    desc.buffer = buffer->buffer;
    desc.offset = range.byteOffset;
    desc.size = range.byteSize;
    switch (item.type)
    {
    case R::StructuredBuffer_SRV: desc.type = nri::BufferView::STRUCTURED_BUFFER; break;
    case R::StructuredBuffer_UAV: desc.type = nri::BufferView::STORAGE_STRUCTURED_BUFFER; break;
    case R::RawBuffer_SRV: desc.type = nri::BufferView::BYTE_ADDRESS_BUFFER; break;
    case R::RawBuffer_UAV: desc.type = nri::BufferView::STORAGE_BYTE_ADDRESS_BUFFER; break;
    case R::TypedBuffer_SRV: desc.type = nri::BufferView::BUFFER; break;
    case R::TypedBuffer_UAV: desc.type = nri::BufferView::STORAGE_BUFFER; break;
    default: desc.type = nri::BufferView::CONSTANT_BUFFER; break;
    }
    if (item.type == R::StructuredBuffer_SRV || item.type == R::StructuredBuffer_UAV)
        desc.structureStride = bufferDesc.structStride;
    if (item.type == R::TypedBuffer_SRV || item.type == R::TypedBuffer_UAV)
        desc.format = ToNri(item.format == nvrhi::Format::UNKNOWN ? bufferDesc.format : item.format);
    device.Ok(device.core.CreateBufferView(desc, view), "create a buffer's view");
    return view;
}

nvrhi::BindingSetHandle Device::createBindingSet(const nvrhi::BindingSetDesc& desc, nvrhi::IBindingLayout* bindingLayout)
{
    if (bindingLayout->getBindlessDesc())
        Missing("createBindingSet for a bindless layout");
    BindingLayout* layout = checked_cast<BindingLayout*>(bindingLayout);
    BindingSet* result = new BindingSet(*this, desc, layout);
    nvrhi::BindingSetHandle handle = nvrhi::BindingSetHandle::Create(result);
    if (layout->ranges.empty())
        return handle;

    for (const nvrhi::BindingSetItem& item : desc.bindings)
    {
        if (item.type == nvrhi::ResourceType::PushConstants)
            continue;
        result->resources.push_back(item.resourceHandle);
        // The same slot number can be a texture, a UAV and a constant buffer at once (t0, u0, b0): the type decides.
        const nri::DescriptorType type = DescriptorTypeOf(item.type);
        uint32_t range = 0;
        while (range < layout->ranges.size()
            && (layout->ranges[range].baseRegisterIndex != item.slot || layout->ranges[range].descriptorType != type))
            range++;
        if (range == layout->ranges.size())
            Missing("bind a resource whose slot isn't in the layout");

        nri::Descriptor* view = nullptr;
        if (item.type == nvrhi::ResourceType::VolatileConstantBuffer)
        {
            result->volatiles.push_back({ checked_cast<Buffer*>(item.resourceHandle), range });
            continue;
        }
        if (item.type == nvrhi::ResourceType::RayTracingAccelStruct)
            view = checked_cast<AccelStruct*>(item.resourceHandle)->view;
        else if (item.type == nvrhi::ResourceType::Sampler)
            view = checked_cast<Sampler*>(item.resourceHandle)->view;
        else if ((view = CreateView(*this, item)))
            result->views.push_back(view);
        if (!view)
            return nullptr;
        result->writes.push_back({ range, item.arrayElement, view });
    }
    if (result->volatiles.empty() && !result->SetFor({}))
        return nullptr;
    return handle;
}

BindlessLayout::~BindlessLayout()
{
    if (setLayout)
        m_device.core.DestroyPipelineLayout(setLayout);
}

nvrhi::BindingLayoutHandle Device::createBindlessLayout(const nvrhi::BindlessLayoutDesc& desc)
{
    if (desc.layoutType != nvrhi::BindlessLayoutDesc::LayoutType::Immutable)
        Missing("createBindlessLayout for shaders that index the heap directly");
    BindlessLayout* result = new BindlessLayout(*this, desc);
    nvrhi::BindingLayoutHandle handle = nvrhi::BindingLayoutHandle::Create(result);
    for (const nvrhi::BindingLayoutItem& space : desc.registerSpaces)
    {
        nri::DescriptorRangeDesc range = {};
        range.baseRegisterIndex = desc.firstSlot;
        range.descriptorNum = desc.maxCapacity;
        range.descriptorType = DescriptorTypeOf(space.type);
        range.shaderStages = ToNri(desc.visibility);
        range.flags = nri::DescriptorRangeBits::ARRAY | nri::DescriptorRangeBits::PARTIALLY_BOUND | nri::DescriptorRangeBits::ALLOW_UPDATE_AFTER_SET;
        result->ranges.push_back(range);
    }
    PipelineBindings bindings;
    nvrhi::BindingLayoutVector one;
    one.push_back(handle);
    if (!CreatePipelineLayout(one, ToNri(desc.visibility), bindings))
        return nullptr;
    result->setLayout = bindings.layout;
    return handle;
}

DescriptorTable::~DescriptorTable()
{
    for (nri::Descriptor* view : views)
        m_device.Retire(view);
    if (pool)
        m_device.core.DestroyDescriptorPool(pool);
}

nvrhi::DescriptorTableHandle Device::createDescriptorTable(nvrhi::IBindingLayout* bindingLayout)
{
    BindlessLayout* layout = checked_cast<BindlessLayout*>(bindingLayout);
    DescriptorTable* result = new DescriptorTable(*this, layout);
    nvrhi::DescriptorTableHandle handle = nvrhi::DescriptorTableHandle::Create(result);
    nri::DescriptorPoolDesc poolDesc = {};
    for (const nri::DescriptorRangeDesc& range : layout->ranges)
    {
        nri::DescriptorSetDesc setDesc = {};
        setDesc.ranges = &range;
        setDesc.rangeNum = 1;
        if (!Ok(nri::nriAccumulateDescriptorPoolDesc(poolDesc, setDesc, 1, 0), "size a bindless table"))
            return nullptr;
    }
    if (!Ok(core.CreateDescriptorPool(*device, poolDesc, result->pool), "create a bindless table"))
        return nullptr;
    result->sets.resize(layout->ranges.size());
    for (uint32_t i = 0; i < result->sets.size(); i++)
        if (!Ok(core.AllocateDescriptorSets(*result->pool, *layout->setLayout, i, &result->sets[i], 1, 0), "allocate a bindless table"))
            return nullptr;
    return handle;
}

void Device::resizeDescriptorTable(nvrhi::IDescriptorTable* t, uint32_t newSize, bool)
{
    DescriptorTable* table = checked_cast<DescriptorTable*>(t);
    if (newSize > table->getLayout()->getBindlessDesc()->maxCapacity)
    {
        messages->message(nvrhi::MessageSeverity::Error, "A bindless table can't grow past its layout's maxCapacity");
        return;
    }
    for (uint32_t i = newSize; i < table->views.size(); i++)
        Retire(table->views[i]);
    table->capacity = newSize;
    table->views.resize(newSize);
}

bool Device::writeDescriptorTable(nvrhi::IDescriptorTable* t, const nvrhi::BindingSetItem& item)
{
    DescriptorTable* table = checked_cast<DescriptorTable*>(t);
    if (item.slot >= table->capacity)
        return false;
    nri::Descriptor*& view = table->views[item.slot];
    Retire(view);
    view = nullptr;
    if (item.type == nvrhi::ResourceType::None)
        return true; // the old entry stays in the table, which NRI allows as long as no shader reads it
    view = CreateView(*this, item);
    if (!view)
        return false;
    const std::vector<nri::DescriptorRangeDesc>& ranges = checked_cast<BindlessLayout*>(table->getLayout())->ranges;
    bool written = false;
    for (size_t i = 0; i < ranges.size(); i++)
    {
        if (ranges[i].descriptorType != DescriptorTypeOf(item.type))
            continue;
        const nri::UpdateDescriptorRangeDesc update = { table->sets[i], 0, item.slot, &view, 1 };
        core.UpdateDescriptorRanges(&update, 1);
        written = true;
    }
    return written;
}

// A buffer for this recording only. A full layer needs larger blocks shared by many uploads.
nri::Buffer* CommandList::Temporary(uint64_t size, nri::BufferUsageBits usage, nri::MemoryLocation memory)
{
    nri::BufferDesc desc = {};
    desc.size = std::max<uint64_t>(size, 16);
    desc.usage = usage;
    nri::Buffer* buffer = nullptr;
    if (!m_device.Ok(m_device.core.CreateCommittedBuffer(*m_device.device, memory, 0.0f, desc, buffer), "create a temporary buffer"))
        return nullptr;
    m_recording->temporary.push_back(buffer);
    return buffer;
}

nri::Buffer* CommandList::Upload(const void* data, uint64_t size, nri::BufferUsageBits usage)
{
    nri::Buffer* buffer = Temporary(size, usage, nri::MemoryLocation::HOST_UPLOAD);
    if (!buffer || m_device.pretend)
        return buffer;
    void* mapped = m_device.core.MapBuffer(*buffer, 0, size);
    if (!mapped)
    {
        m_device.messages->message(nvrhi::MessageSeverity::Error, "Couldn't write to an upload buffer");
        return nullptr;
    }
    std::memcpy(mapped, data, size);
    m_device.core.UnmapBuffer(*buffer);
    return buffer;
}

void CommandList::writeBuffer(nvrhi::IBuffer* b, const void* data, size_t size, uint64_t offset)
{
    if (!size)
        return;
    if (b->getDesc().isVolatile)
    {
        if (offset)
            Missing("writeBuffer into the middle of a volatile buffer");
        WriteVolatile(checked_cast<Buffer*>(b), data, size);
        return;
    }
    nri::Buffer* upload = Upload(data, size, nri::BufferUsageBits::NONE);
    if (!upload)
        return;
    EndRendering();
    Keep(b);
    if (m_automaticBarriers)
        setBufferState(b, nvrhi::ResourceStates::CopyDest);
    commitBarriers();
    m_device.core.CmdCopyBuffer(Work(), *checked_cast<Buffer*>(b)->buffer, offset, *upload, 0, size);
}

void CommandList::copyBuffer(nvrhi::IBuffer* dest, uint64_t destOffset, nvrhi::IBuffer* src, uint64_t srcOffset, uint64_t size)
{
    EndRendering();
    Keep(dest);
    Keep(src);
    if (dest->getDesc().cpuAccess == nvrhi::CpuAccessMode::Read)
        m_readBuffers.push_back(checked_cast<Buffer*>(dest));
    if (m_automaticBarriers)
    {
        setBufferState(dest, nvrhi::ResourceStates::CopyDest);
        setBufferState(src, nvrhi::ResourceStates::CopySource);
    }
    commitBarriers();
    m_device.core.CmdCopyBuffer(Work(), *checked_cast<Buffer*>(dest)->buffer, destOffset, *checked_cast<Buffer*>(src)->buffer, srcOffset, size);
}

void CommandList::clearBufferUInt(nvrhi::IBuffer* b, uint32_t value)
{
    const uint64_t size = b->getDesc().byteSize / 4 * 4;
    if (value)
    {
        const std::vector<uint32_t> filled(size / 4, value); // NRI only clears to 0
        writeBuffer(b, filled.data(), size, 0);
        return;
    }
    EndRendering();
    Keep(b);
    if (m_automaticBarriers)
        setBufferState(b, nvrhi::ResourceStates::CopyDest);
    commitBarriers();
    m_device.core.CmdZeroBuffer(Work(), *checked_cast<Buffer*>(b)->buffer, 0, size);
}

BindingLayout* Device::ClearLayout()
{
    if (!m_clearLayout)
        m_clearLayout = createBindingLayout(nvrhi::BindingLayoutDesc().setVisibility(nvrhi::ShaderType::Compute)
            .addItem(nvrhi::BindingLayoutItem::Texture_UAV(0)));
    return checked_cast<BindingLayout*>(m_clearLayout.Get());
}

// A shader of NRI's own writes the value; its checks want the texture in a bound set first.
void CommandList::ClearStorage(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nri::Color& value)
{
    if (m_automaticBarriers)
        setTextureState(t, subresources, nvrhi::ResourceStates::UnorderedAccess);
    commitBarriers();
    BindingLayout* layout = m_device.ClearLayout();
    m_boundSets.resize(0); // what was bound no longer is
    if (!layout)
        return;
    m_device.core.CmdSetPipelineLayout(*commands, nri::BindPoint::COMPUTE, *layout->setLayout);
    for (uint32_t mip = 0; mip < subresources.numMipLevels; mip++)
    {
        const nvrhi::TextureSubresourceSet part(subresources.baseMipLevel + mip, 1, subresources.baseArraySlice, subresources.numArraySlices);
        nvrhi::BindingSetHandle handle = m_device.createBindingSet(
            nvrhi::BindingSetDesc().addItem(nvrhi::BindingSetItem::Texture_UAV(0, t, nvrhi::Format::UNKNOWN, part)), layout);
        if (!handle)
            return;
        Keep(handle);
        BindingSet* set = checked_cast<BindingSet*>(handle.Get());
        m_device.core.CmdSetDescriptorSet(*commands, { 0, set->SetFor({}), nri::BindPoint::COMPUTE });
        nri::ClearStorageDesc clear = {};
        clear.descriptor = set->views[0];
        clear.value = value;
        m_device.core.CmdClearStorage(Work(), clear);
    }
}

void CommandList::WriteVolatile(Buffer* buffer, const void* data, size_t size)
{
    const uint64_t finished = m_device.Finished();
    const uint32_t count = uint32_t(buffer->versions.size());
    uint32_t index = buffer->nextVersion;
    uint32_t tried = 0;
    while (tried < count && (buffer->versions[index].recording || buffer->versions[index].lastInstance > finished))
    {
        index = (index + 1) % count;
        tried++;
    }
    if (tried == count || size > buffer->versionStride)
    {
        m_device.messages->message(nvrhi::MessageSeverity::Error,
            ("A volatile buffer is too small, or has too few versions: " + buffer->getDesc().debugName).c_str());
        return;
    }
    Keep(buffer);
    buffer->nextVersion = (index + 1) % count;
    buffer->versions[index].recording = true;
    m_usedVersions.push_back({ buffer, index });
    m_currentVersions[buffer] = index;
    m_volatileWritten = true;
    if (m_device.pretend)
        return;
    void* mapped = m_device.core.MapBuffer(*buffer->buffer, index * buffer->versionStride, buffer->versionStride);
    if (!mapped)
    {
        m_device.messages->message(nvrhi::MessageSeverity::Error, "Couldn't write to a volatile buffer");
        return;
    }
    std::memcpy(mapped, data, size);
    m_device.core.UnmapBuffer(*buffer->buffer);
}

void CommandList::Bind(nri::BindPoint point, const PipelineBindings& bindings, const nvrhi::BindingSetVector& sets)
{
    m_bindPoint = point;
    m_boundIndices = bindings.setIndices;
    m_boundSets = sets;
    for (nvrhi::IBindingSet* set : sets)
        Keep(set);
    m_device.core.CmdSetPipelineLayout(*commands, point, *bindings.layout);
    BindSets();
}

void CommandList::BindSets()
{
    m_volatileWritten = false;
    auto bind = [&](int index, nri::DescriptorSet* set) {
        if (set)
            m_device.core.CmdSetDescriptorSet(*commands, { uint32_t(index), set, m_bindPoint });
    };
    for (size_t i = 0; i < m_boundSets.size() && i < m_boundIndices.size(); i++)
    {
        const int index = m_boundIndices[i];
        if (index < 0)
            continue;
        if (!m_boundSets[i]->getDesc())
        {
            const DescriptorTable* table = checked_cast<DescriptorTable*>(m_boundSets[i]);
            for (size_t space = 0; space < table->sets.size(); space++)
                bind(index + int(space), table->sets[space]);
            continue;
        }
        BindingSet* set = checked_cast<BindingSet*>(m_boundSets[i]);
        std::vector<uint32_t> versions;
        for (const auto& [buffer, range] : set->volatiles)
        {
            const auto current = m_currentVersions.find(buffer);
            if (current == m_currentVersions.end())
            {
                m_device.messages->message(nvrhi::MessageSeverity::Error,
                    ("A volatile buffer is used before this command list writes it: " + buffer->getDesc().debugName).c_str());
                return;
            }
            versions.push_back(current->second);
        }
        bind(index, set->SetFor(versions));
    }
}

void CommandList::setPushConstants(const void* data, size_t size)
{
    nri::SetRootConstantsDesc desc = {};
    desc.data = data;
    desc.size = uint32_t(size);
    desc.bindPoint = m_bindPoint;
    m_device.core.CmdSetRootConstants(*commands, desc);
}

void CommandList::setResourceStatesForBindingSet(nvrhi::IBindingSet* bindingSet)
{
    using R = nvrhi::ResourceType;
    using S = nvrhi::ResourceStates;
    if (!bindingSet->getDesc())
        return; // a descriptor table: the caller keeps its resources' states
    const S readState = nvrhi::getShaderResourceStateForBindingLayout(bindingSet->getLayout());
    for (const nvrhi::BindingSetItem& item : bindingSet->getDesc()->bindings)
    {
        switch (item.type)
        {
        case R::Texture_SRV:
        case R::Texture_UAV:
            m_states.requireTextureState(checked_cast<Texture*>(item.resourceHandle), item.subresources,
                item.type == R::Texture_SRV ? readState : S::UnorderedAccess);
            break;
        case R::TypedBuffer_SRV:
        case R::StructuredBuffer_SRV:
        case R::RawBuffer_SRV:
            m_states.requireBufferState(checked_cast<Buffer*>(item.resourceHandle), readState);
            break;
        case R::TypedBuffer_UAV:
        case R::StructuredBuffer_UAV:
        case R::RawBuffer_UAV:
            m_states.requireBufferState(checked_cast<Buffer*>(item.resourceHandle), S::UnorderedAccess);
            break;
        case R::ConstantBuffer:
            m_states.requireBufferState(checked_cast<Buffer*>(item.resourceHandle), S::ConstantBuffer);
            break;
        case R::RayTracingAccelStruct:
            m_states.requireBufferState(checked_cast<AccelStruct*>(item.resourceHandle), S::AccelStructRead);
            break;
        default:
            break;
        }
    }
}

void CommandList::setEnableUavBarriersForBuffer(nvrhi::IBuffer* b, bool enable)
{
    m_states.setEnableUavBarriersForBuffer(checked_cast<Buffer*>(b), enable);
}

void CommandList::beginTrackingBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state)
{
    m_states.beginTrackingBufferState(checked_cast<Buffer*>(b), state);
}

void CommandList::setBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state)
{
    Keep(b);
    m_states.requireBufferState(checked_cast<Buffer*>(b), state);
}

void CommandList::setPermanentBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state)
{
    Keep(b);
    m_states.setPermanentBufferState(checked_cast<Buffer*>(b), state);
}

nvrhi::ResourceStates CommandList::getBufferState(nvrhi::IBuffer* b)
{
    return m_states.getBufferState(checked_cast<Buffer*>(b));
}
}
