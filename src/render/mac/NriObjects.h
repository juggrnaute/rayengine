// RayEngine - NVRHI on NRI: the NVRHI objects, each holding its NRI counterpart. RAY_MAC_MISSING marks every NVRHI call
// not done yet: the list of them is the measure of what's left.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>
#include <map>
#include <memory>
#include <vector>

#include <nvrhi/common/misc.h>
#include <nvrhi/nvrhi.h>

#include "common/state-tracking.h"

#include "NriBackend.h"

#include "NRI.h"
#include "Extensions/NRIRayTracing.h"
#include "Extensions/NRIDeviceCreation.h"
#include "Extensions/NRIHelper.h"

namespace ray::mac
{
[[noreturn]] inline void Missing(const char* what)
{
    std::fprintf(stderr, "FAILED: the Mac's graphics layer doesn't do this yet: %s\n", what);
    std::exit(1);
}

#define RAY_MAC_MISSING(returns, name, ...) \
    returns name(__VA_ARGS__) override { Missing(#name); }

// While one of these exists, an error from NRI on this thread is only reported (NriDevice.cpp).
struct MakingPipeline
{
    MakingPipeline();
    ~MakingPipeline();
};

class Device;
class AccelStruct;

class Texture final : public nvrhi::RefCounter<nvrhi::ITexture>, public nvrhi::TextureStateExtension
{
public:
    Texture(Device& device, const nvrhi::TextureDesc& desc) : TextureStateExtension(m_desc), m_desc(desc), m_device(device) {}
    ~Texture() override;
    nvrhi::Object getNativeObject(nvrhi::ObjectType type) override;

    const nvrhi::TextureDesc& getDesc() const override { return m_desc; }
    RAY_MAC_MISSING(nvrhi::Object, getNativeView, nvrhi::ObjectType, nvrhi::Format, nvrhi::TextureSubresourceSet, nvrhi::TextureDimension, bool,
        std::optional<nvrhi::ComponentMapping>)

    nri::Texture* texture = nullptr;

private:
    nvrhi::TextureDesc m_desc;
    Device& m_device;
};

// NRI has no CPU-readable texture, so a staging texture is a buffer with a texture's row layout.
class StagingTexture final : public nvrhi::RefCounter<nvrhi::IStagingTexture>
{
public:
    StagingTexture(Device& device, const nvrhi::TextureDesc& desc) : m_desc(desc), m_device(device) {}
    ~StagingTexture() override;

    const nvrhi::TextureDesc& getDesc() const override { return m_desc; }

    nri::Buffer* buffer = nullptr;
    nri::TextureDataLayoutDesc layout = {};
    uint64_t lastInstance = 0; // the last submission that writes it

private:
    nvrhi::TextureDesc m_desc;
    Device& m_device;
};

// What the state tracker's buffer barriers need: a plain buffer, or an acceleration structure's memory.
struct TrackedBuffer : nvrhi::BufferStateExtension
{
    using BufferStateExtension::BufferStateExtension;
    // Null for an acceleration structure: its barriers cover all memory. NRI's Metal code gives its buffer no usage
    // flags, so NRI's own checks refuse a barrier on it (and Metal's barriers don't name a buffer anyway).
    nri::Buffer* buffer = nullptr;
};

class Buffer final : public nvrhi::RefCounter<nvrhi::IBuffer>, public TrackedBuffer
{
public:
    Buffer(Device& device, const nvrhi::BufferDesc& desc) : TrackedBuffer(m_desc), m_desc(desc), m_device(device) {}
    ~Buffer() override;

    const nvrhi::BufferDesc& getDesc() const override { return m_desc; }
    nvrhi::GpuVirtualAddress getGpuVirtualAddress() const override;

    // A volatile buffer (settings rewritten every frame) is a ring of copies: each write takes one the GPU is done with.
    struct Version
    {
        nri::Descriptor* view = nullptr;
        uint64_t lastInstance = 0;
        bool recording = false; // in a command list that isn't submitted yet
    };
    std::vector<Version> versions;
    uint64_t versionStride = 0;
    uint32_t nextVersion = 0;
    uint64_t lastInstance = 0; // for a buffer the CPU reads: the last submission that writes it

private:
    nvrhi::BufferDesc m_desc;
    Device& m_device;
};

class Sampler final : public nvrhi::RefCounter<nvrhi::ISampler>
{
public:
    Sampler(Device& device, const nvrhi::SamplerDesc& desc) : m_desc(desc), m_device(device) {}
    ~Sampler() override;
    const nvrhi::SamplerDesc& getDesc() const override { return m_desc; }

    nri::Descriptor* view = nullptr;

private:
    nvrhi::SamplerDesc m_desc;
    Device& m_device;
};

// Vertex data's layout: only kept here, and read when a pipeline is made.
class InputLayout final : public nvrhi::RefCounter<nvrhi::IInputLayout>
{
public:
    InputLayout(const nvrhi::VertexAttributeDesc* first, uint32_t count) : attributes(first, first + count) {}

    uint32_t getNumAttributes() const override { return uint32_t(attributes.size()); }
    const nvrhi::VertexAttributeDesc* getAttributeDesc(uint32_t index) const override
    {
        return index < attributes.size() ? &attributes[index] : nullptr;
    }

    std::vector<nvrhi::VertexAttributeDesc> attributes;
};

// The GPU's clock at two moments (NriTimers.cpp).
class TimerQuery final : public nvrhi::RefCounter<nvrhi::ITimerQuery>
{
public:
    TimerQuery(Device& device, uint32_t slot) : slot(slot), m_device(device) {}
    ~TimerQuery() override;

    const uint32_t slot;
    uint64_t lastInstance = 0; // the submission that finishes it; 0 until then
    uint32_t begin = 0, end = 0; // its timestamps, often another timer's (CommandList::Stamp): block * 2 * 256 + place
    uint64_t readBegin = 0, readInstance = 0; // what was read last, to tell one that was never written

private:
    Device& m_device;
};

// Asked "has the GPU got here yet?": the number of the last submission when it was set.
class EventQuery final : public nvrhi::RefCounter<nvrhi::IEventQuery>
{
public:
    uint64_t instance = 0;
};

class Shader final : public nvrhi::RefCounter<nvrhi::IShader>
{
public:
    Shader(const nvrhi::ShaderDesc& desc, const void* code, size_t size)
        : bytecode(static_cast<const char*>(code), static_cast<const char*>(code) + size), m_desc(desc)
    {
    }

    const nvrhi::ShaderDesc& getDesc() const override { return m_desc; }
    void getBytecode(const void** code, size_t* size) const override
    {
        if (code)
            *code = bytecode.data();
        if (size)
            *size = bytecode.size();
    }

    std::vector<char> bytecode;

private:
    nvrhi::ShaderDesc m_desc;
};

class ShaderLibrary final : public nvrhi::RefCounter<nvrhi::IShaderLibrary>
{
public:
    ShaderLibrary(const void* code, size_t size) : m_bytecode(static_cast<const char*>(code), static_cast<const char*>(code) + size) {}

    void getBytecode(const void** code, size_t* size) const override
    {
        if (code)
            *code = m_bytecode.data();
        if (size)
            *size = m_bytecode.size();
    }
    nvrhi::ShaderHandle getShader(const char* entry, nvrhi::ShaderType type) override
    {
        return nvrhi::ShaderHandle::Create(
            new Shader(nvrhi::ShaderDesc().setShaderType(type).setEntryName(entry), m_bytecode.data(), m_bytecode.size()));
    }

private:
    std::vector<char> m_bytecode;
};

// NRI makes descriptor sets from a pipeline layout, NVRHI from a binding layout before any pipeline exists. So each
// binding layout has a small NRI pipeline layout of its own, only to make its sets from.
class BindingLayout final : public nvrhi::RefCounter<nvrhi::IBindingLayout>
{
public:
    BindingLayout(Device& device, const nvrhi::BindingLayoutDesc& desc) : m_desc(desc), m_device(device) {}
    ~BindingLayout() override;

    const nvrhi::BindingLayoutDesc* getDesc() const override { return &m_desc; }
    const nvrhi::BindlessLayoutDesc* getBindlessDesc() const override { return nullptr; }

    std::vector<nri::DescriptorRangeDesc> ranges; // one for each binding but push constants, in the layout's order
    nri::PipelineLayout* setLayout = nullptr;

private:
    nvrhi::BindingLayoutDesc m_desc;
    Device& m_device;
};

// NRI can't free one descriptor set, only empty a whole pool, so every binding set has a small pool to itself.
class BindingSet final : public nvrhi::RefCounter<nvrhi::IBindingSet>
{
public:
    BindingSet(Device& device, const nvrhi::BindingSetDesc& desc, BindingLayout* layout) : m_desc(desc), m_layout(layout), m_device(device) {}
    ~BindingSet() override;

    const nvrhi::BindingSetDesc* getDesc() const override { return &m_desc; }
    nvrhi::IBindingLayout* getLayout() const override { return m_layout; }

    // The set to bind, given which version of each volatile buffer is current. A version's memory never moves, so each
    // combination's set is made once and kept: after the first few frames nothing is written or allocated.
    nri::DescriptorSet* SetFor(const std::vector<uint32_t>& versions);

    struct Write
    {
        uint32_t range, element;
        nri::Descriptor* view;
    };
    std::vector<Write> writes; // the same in every one of the sets
    std::vector<std::pair<Buffer*, uint32_t>> volatiles; // each with its range
    std::vector<nri::Descriptor*> views; // made for this set; an acceleration structure's is its own
    std::vector<nvrhi::RefCountPtr<nvrhi::IResource>> resources; // keeps what's bound alive

private:
    nvrhi::BindingSetDesc m_desc;
    nvrhi::RefCountPtr<BindingLayout> m_layout;
    Device& m_device;
    std::vector<nri::DescriptorPool*> m_pools;
    uint32_t m_poolSpace = 0; // sets left in the last pool
    std::map<std::vector<uint32_t>, nri::DescriptorSet*> m_sets;
};

// The engine's tables of every texture and buffer. NVRHI has one table seen through several register spaces; NRI wants
// a set for each space, so an entry goes into every set of its kind.
class BindlessLayout final : public nvrhi::RefCounter<nvrhi::IBindingLayout>
{
public:
    BindlessLayout(Device& device, const nvrhi::BindlessLayoutDesc& desc) : m_desc(desc), m_device(device) {}
    ~BindlessLayout() override;

    const nvrhi::BindingLayoutDesc* getDesc() const override { return nullptr; }
    const nvrhi::BindlessLayoutDesc* getBindlessDesc() const override { return &m_desc; }

    std::vector<nri::DescriptorRangeDesc> ranges; // one for each register space
    nri::PipelineLayout* setLayout = nullptr;

private:
    nvrhi::BindlessLayoutDesc m_desc;
    Device& m_device;
};

// Made at the layout's full size at once (24 bytes an entry on Metal), so growing it moves nothing.
class DescriptorTable final : public nvrhi::RefCounter<nvrhi::IDescriptorTable>
{
public:
    DescriptorTable(Device& device, BindlessLayout* layout) : m_layout(layout), m_device(device) {}
    ~DescriptorTable() override;

    const nvrhi::BindingSetDesc* getDesc() const override { return nullptr; }
    nvrhi::IBindingLayout* getLayout() const override { return m_layout; }
    uint32_t getCapacity() const override { return capacity; }
    uint32_t getFirstDescriptorIndexInHeap() const override { return 0; }

    uint32_t capacity = 0;
    nri::DescriptorPool* pool = nullptr;
    std::vector<nri::DescriptorSet*> sets; // one for each register space
    std::vector<nri::Descriptor*> views;   // one for each slot in use

private:
    nvrhi::RefCountPtr<BindlessLayout> m_layout;
    Device& m_device;
};

// Which NRI set each NVRHI binding layout became in a pipeline's layout.
struct PipelineBindings
{
    nri::PipelineLayout* layout = nullptr;
    std::vector<int> setIndices; // the first, for a bindless layout. -1: no set
    uint32_t pushConstantSize = 0;
};

class Framebuffer final : public nvrhi::RefCounter<nvrhi::IFramebuffer>
{
public:
    Framebuffer(Device& device, const nvrhi::FramebufferDesc& desc) : m_desc(desc), m_info(desc), m_device(device) {}
    ~Framebuffer() override;

    const nvrhi::FramebufferDesc& getDesc() const override { return m_desc; }
    const nvrhi::FramebufferInfoEx& getFramebufferInfo() const override { return m_info; }

    std::vector<nri::Descriptor*> colors;
    nri::Descriptor* depth = nullptr; // and stencil, where the format has it
    std::vector<nvrhi::TextureHandle> textures; // keeps the attachments alive

private:
    nvrhi::FramebufferDesc m_desc;
    nvrhi::FramebufferInfoEx m_info;
    Device& m_device;
};

class GraphicsPipeline final : public nvrhi::RefCounter<nvrhi::IGraphicsPipeline>
{
public:
    GraphicsPipeline(Device& device, const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info)
        : m_desc(desc), m_info(info), m_device(device)
    {
    }
    ~GraphicsPipeline() override;

    const nvrhi::GraphicsPipelineDesc& getDesc() const override { return m_desc; }
    const nvrhi::FramebufferInfo& getFramebufferInfo() const override { return m_info; }

    PipelineBindings bindings;
    nri::Pipeline* pipeline = nullptr;

private:
    nvrhi::GraphicsPipelineDesc m_desc;
    nvrhi::FramebufferInfo m_info;
    Device& m_device;
};

class ComputePipeline final : public nvrhi::RefCounter<nvrhi::IComputePipeline>
{
public:
    ComputePipeline(Device& device, const nvrhi::ComputePipelineDesc& desc) : m_desc(desc), m_device(device) {}
    ~ComputePipeline() override;

    const nvrhi::ComputePipelineDesc& getDesc() const override { return m_desc; }

    PipelineBindings bindings;
    nri::Pipeline* pipeline = nullptr;

private:
    nvrhi::ComputePipelineDesc m_desc;
    Device& m_device;
};

// Classic Metal work between two parts of a recording (NriClassic.mm).
struct ClassicWork
{
    size_t afterPart = 0;           // how many parts run before it
    std::shared_ptr<void> commands; // id<MTLCommandBuffer>
    uint64_t start = 0, done = 0;   // the shared event's values it waits for and gives
};
struct ClassicQueue;

// One recording of a command list, and what it needs until the GPU is done with it.
struct Recording
{
    nri::CommandAllocator* allocator = nullptr;
    std::vector<nri::CommandBuffer*> parts; // one, and another after each RecordClassic; run in order
    size_t partsUsed = 0;
    std::vector<ClassicWork> classic;
    std::vector<nvrhi::RefCountPtr<nvrhi::IResource>> used;
    std::vector<nri::Buffer*> temporary; // uploads and scratch
    uint64_t lastInstance = 0;           // the submission that ran it
};

// Opened again while the GPU still runs what it recorded before, it takes another recording: as many as frames overlap.
class CommandList final : public nvrhi::RefCounter<nvrhi::ICommandList>
{
public:
    CommandList(Device& device, const nvrhi::CommandListParameters& params);
    ~CommandList() override;
    bool Create();
    void Submitted(uint64_t instance);
    bool RecordClassic(const std::function<void(void*)>& record);
    const Recording& Recorded() const { return *m_recording; } // what to submit
    nvrhi::Object getNativeObject(nvrhi::ObjectType type) override { return type == kMacCommandList ? nvrhi::Object(this) : nullptr; }

    void open() override;
    void close() override;
    void clearState() override;
    void clearTextureFloat(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nvrhi::Color& color) override;
    void copyTexture(nvrhi::IStagingTexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src,
        const nvrhi::TextureSlice& srcSlice) override;
    void writeTexture(nvrhi::ITexture* dest, uint32_t arraySlice, uint32_t mipLevel, const void* data, size_t rowPitch, size_t depthPitch) override;
    void writeBuffer(nvrhi::IBuffer* b, const void* data, size_t size, uint64_t offset) override;
    void copyBuffer(nvrhi::IBuffer* dest, uint64_t destOffset, nvrhi::IBuffer* src, uint64_t srcOffset, uint64_t size) override;
    void setPushConstants(const void* data, size_t size) override;
    void setRayTracingState(const nvrhi::rt::State& state) override;
    void dispatchRays(const nvrhi::rt::DispatchRaysArguments& args) override;
    void buildBottomLevelAccelStruct(nvrhi::rt::IAccelStruct* as, const nvrhi::rt::GeometryDesc* geometries, size_t count,
        nvrhi::rt::AccelStructBuildFlags flags) override;
    void buildTopLevelAccelStruct(nvrhi::rt::IAccelStruct* as, const nvrhi::rt::InstanceDesc* instances, size_t count,
        nvrhi::rt::AccelStructBuildFlags flags) override;
    void setGraphicsState(const nvrhi::GraphicsState& state) override;
    void draw(const nvrhi::DrawArguments& args) override;
    void drawIndexed(const nvrhi::DrawArguments& args) override;
    void drawIndirect(uint32_t offset, uint32_t count) override;
    void drawIndexedIndirect(uint32_t offset, uint32_t count) override;
    void setComputeState(const nvrhi::ComputeState& state) override;
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override;
    void dispatchIndirect(uint32_t offset) override;
    void clearDepthStencilTexture(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, bool clearDepth, float depth, bool clearStencil,
        uint8_t stencil) override;
    void copyTexture(nvrhi::ITexture* dest, const nvrhi::TextureSlice& destSlice, nvrhi::ITexture* src, const nvrhi::TextureSlice& srcSlice) override;
    void beginMarker(const char* name) override;
    void endMarker() override;
    void setEnableAutomaticBarriers(bool enable) override { m_automaticBarriers = enable; }
    void beginTrackingTextureState(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, nvrhi::ResourceStates state) override;
    void setTextureState(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, nvrhi::ResourceStates state) override;
    void setPermanentTextureState(nvrhi::ITexture* t, nvrhi::ResourceStates state) override;
    void setEnableUavBarriersForTexture(nvrhi::ITexture* t, bool enable) override;
    nvrhi::ResourceStates getTextureSubresourceState(nvrhi::ITexture* t, nvrhi::ArraySlice slice, nvrhi::MipLevel mip) override;
    void setResourceStatesForBindingSet(nvrhi::IBindingSet* set) override;
    void setEnableUavBarriersForBuffer(nvrhi::IBuffer* b, bool enable) override;
    void beginTrackingBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state) override;
    void setBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state) override;
    void setAccelStructState(nvrhi::rt::IAccelStruct* as, nvrhi::ResourceStates state) override;
    void setPermanentBufferState(nvrhi::IBuffer* b, nvrhi::ResourceStates state) override;
    nvrhi::ResourceStates getBufferState(nvrhi::IBuffer* b) override;
    void commitBarriers() override;
    nvrhi::IDevice* getDevice() override;
    const nvrhi::CommandListParameters& getDesc() override { return m_params; }

    void clearTextureUInt(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, uint32_t value) override;
    void clearBufferUInt(nvrhi::IBuffer* b, uint32_t value) override;
    void buildTopLevelAccelStructFromBuffer(nvrhi::rt::IAccelStruct* as, nvrhi::IBuffer* instances, uint64_t offset, size_t count,
        nvrhi::rt::AccelStructBuildFlags flags) override;
    void beginTimerQuery(nvrhi::ITimerQuery* query) override;
    void endTimerQuery(nvrhi::ITimerQuery* query) override;

    RAY_MAC_MISSING(void, copyTexture, nvrhi::ITexture*, const nvrhi::TextureSlice&, nvrhi::IStagingTexture*, const nvrhi::TextureSlice&)
    RAY_MAC_MISSING(void, resolveTexture, nvrhi::ITexture*, const nvrhi::TextureSubresourceSet&, nvrhi::ITexture*, const nvrhi::TextureSubresourceSet&)
    RAY_MAC_MISSING(void, clearSamplerFeedbackTexture, nvrhi::ISamplerFeedbackTexture*)
    RAY_MAC_MISSING(void, decodeSamplerFeedbackTexture, nvrhi::IBuffer*, nvrhi::ISamplerFeedbackTexture*, nvrhi::Format)
    RAY_MAC_MISSING(void, setSamplerFeedbackTextureState, nvrhi::ISamplerFeedbackTexture*, nvrhi::ResourceStates)
    RAY_MAC_MISSING(void, drawIndexedIndirectCount, uint32_t, uint32_t, uint32_t)
    RAY_MAC_MISSING(void, setMeshletState, const nvrhi::MeshletState&)
    RAY_MAC_MISSING(void, dispatchMesh, uint32_t, uint32_t, uint32_t)
    RAY_MAC_MISSING(void, dispatchMeshIndirect, uint32_t, uint32_t)
    RAY_MAC_MISSING(void, dispatchMeshIndirectCount, uint32_t, uint32_t, uint32_t)
    RAY_MAC_MISSING(void, buildOpacityMicromap, nvrhi::rt::IOpacityMicromap*, const nvrhi::rt::OpacityMicromapDesc&)
    RAY_MAC_MISSING(void, compactBottomLevelAccelStructs)
    RAY_MAC_MISSING(void, copyRaytracingAccelerationStructure, nvrhi::rt::IAccelStruct*, nvrhi::rt::IAccelStruct*)
    RAY_MAC_MISSING(void, executeMultiIndirectClusterOperation, const nvrhi::rt::cluster::OperationDesc&)
    RAY_MAC_MISSING(void, convertCoopVecMatrices, nvrhi::coopvec::ConvertMatrixLayoutDesc const*, size_t)

    nri::CommandBuffer* commands = nullptr; // the current recording's current part

private:
    void Keep(nvrhi::IResource* resource) { m_recording->used.push_back(resource); }
    bool AddRecording();
    bool BeginPart();
    void Release(Recording& recording); // what it kept, once the GPU is done with it
    void EndRendering();
    void ClearByRendering(const nvrhi::FramebufferDesc& target, nri::AttachmentDesc attachment, const nri::AttachmentDesc* stencil);
    void ClearColor(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nri::Color& value);
    void ClearStorage(nvrhi::ITexture* t, nvrhi::TextureSubresourceSet subresources, const nri::Color& value);
    void BuildTopLevel(AccelStruct* scene, nri::Buffer* instances, uint64_t offset, size_t count, nvrhi::rt::AccelStructBuildFlags flags);
    void CopyTimers();
    uint32_t Stamp(const TimerQuery& timer, uint32_t which);
    nri::CommandBuffer& Work() { m_workSinceStamp = true; return *commands; } // to record anything that takes the GPU time
    void PrepareDraw();
    nri::Buffer* Temporary(uint64_t size, nri::BufferUsageBits usage, nri::MemoryLocation memory);
    nri::Buffer* Upload(const void* data, uint64_t size, nri::BufferUsageBits usage);
    void Bind(nri::BindPoint point, const PipelineBindings& bindings, const nvrhi::BindingSetVector& sets);
    void BindSets();
    void WriteVolatile(Buffer* buffer, const void* data, size_t size);

    Device& m_device;
    nvrhi::CommandListParameters m_params;
    nvrhi::CommandListResourceStateTracker m_states;
    std::vector<std::unique_ptr<Recording>> m_recordings;
    Recording* m_recording = nullptr;
    Buffer* m_indirect = nullptr; // the current state's
    nri::BindPoint m_bindPoint = nri::BindPoint::GRAPHICS;
    std::vector<int> m_boundIndices; // the pipeline's setIndices
    nvrhi::BindingSetVector m_boundSets;
    bool m_volatileWritten = false; // since the sets were bound: they have to be bound again, to the new versions
    std::map<Buffer*, uint32_t> m_currentVersions;
    std::vector<std::pair<Buffer*, uint32_t>> m_usedVersions;
    std::vector<StagingTexture*> m_readbacks;
    std::vector<Buffer*> m_readBuffers; // written by this recording, for the CPU
    std::vector<TimerQuery*> m_timers;  // ended in it
    std::vector<uint32_t> m_newStamps;  // written, not copied yet
    uint32_t m_lastStamp = UINT32_MAX;
    bool m_workSinceStamp = false;
    nri::DispatchRaysDesc m_rays = {};
    Framebuffer* m_rendering = nullptr;                       // NRI draws only between Begin and EndRendering
    bool m_automaticBarriers = true;
};

class Device final : public nvrhi::RefCounter<nvrhi::IDevice>
{
public:
    explicit Device(nvrhi::IMessageCallback* callback) : messages(callback) {}
    ~Device() override;
    bool Create(Gpu gpu);
    bool Ok(nri::Result result, const char* what); // reports a failure
    void WaitFor(uint64_t instance);
    uint64_t Finished(); // the last submission the GPU is done with
    ClassicQueue* Classic(); // made when first asked for; null on the stand-in device
    void Retire(nri::Descriptor* view); // destroys it once the GPU is done with everything sent so far

    nvrhi::TextureHandle createTexture(const nvrhi::TextureDesc& desc) override;
    nvrhi::StagingTextureHandle createStagingTexture(const nvrhi::TextureDesc& desc, nvrhi::CpuAccessMode access) override;
    void* mapStagingTexture(nvrhi::IStagingTexture* t, const nvrhi::TextureSlice& slice, nvrhi::CpuAccessMode access, size_t* rowPitch) override;
    void unmapStagingTexture(nvrhi::IStagingTexture* t) override;
    nvrhi::SamplerHandle createSampler(const nvrhi::SamplerDesc& desc) override;
    nvrhi::BindingLayoutHandle createBindlessLayout(const nvrhi::BindlessLayoutDesc& desc) override;
    nvrhi::DescriptorTableHandle createDescriptorTable(nvrhi::IBindingLayout* layout) override;
    void resizeDescriptorTable(nvrhi::IDescriptorTable* table, uint32_t newSize, bool keepContents) override;
    bool writeDescriptorTable(nvrhi::IDescriptorTable* table, const nvrhi::BindingSetItem& item) override;
    nvrhi::BufferHandle createBuffer(const nvrhi::BufferDesc& desc) override;
    nvrhi::ShaderLibraryHandle createShaderLibrary(const void* code, size_t size) override;
    nvrhi::BindingLayoutHandle createBindingLayout(const nvrhi::BindingLayoutDesc& desc) override;
    nvrhi::BindingSetHandle createBindingSet(const nvrhi::BindingSetDesc& desc, nvrhi::IBindingLayout* layout) override;
    nvrhi::rt::AccelStructHandle createAccelStruct(const nvrhi::rt::AccelStructDesc& desc) override;
    nvrhi::rt::PipelineHandle createRayTracingPipeline(const nvrhi::rt::PipelineDesc& desc) override;
    bool CreatePipelineLayout(const nvrhi::BindingLayoutVector& layouts, nri::StageBits stages, PipelineBindings& result);
    nvrhi::ShaderHandle createShader(const nvrhi::ShaderDesc& desc, const void* code, size_t size) override;
    nvrhi::FramebufferHandle createFramebuffer(const nvrhi::FramebufferDesc& desc) override;
    nvrhi::GraphicsPipelineHandle createGraphicsPipeline(const nvrhi::GraphicsPipelineDesc& desc, nvrhi::FramebufferInfo const& info) override;
    nvrhi::GraphicsPipelineHandle createGraphicsPipeline(const nvrhi::GraphicsPipelineDesc& desc, nvrhi::IFramebuffer* framebuffer) override
    {
        return createGraphicsPipeline(desc, framebuffer->getFramebufferInfo());
    }
    nvrhi::InputLayoutHandle createInputLayout(const nvrhi::VertexAttributeDesc* attributes, uint32_t count, nvrhi::IShader* vertexShader) override;
    nvrhi::ComputePipelineHandle createComputePipeline(const nvrhi::ComputePipelineDesc& desc) override;
    nvrhi::EventQueryHandle createEventQuery() override { return nvrhi::EventQueryHandle::Create(new EventQuery()); }
    void setEventQuery(nvrhi::IEventQuery* query, nvrhi::CommandQueue queue) override;
    bool pollEventQuery(nvrhi::IEventQuery* query) override;
    void waitEventQuery(nvrhi::IEventQuery* query) override;
    void resetEventQuery(nvrhi::IEventQuery* query) override;
    nvrhi::CommandListHandle createCommandList(const nvrhi::CommandListParameters& params) override;
    uint64_t executeCommandLists(nvrhi::ICommandList* const* lists, size_t count, nvrhi::CommandQueue queue) override;
    bool waitForIdle() override;
    void runGarbageCollection() override;
    // NVRHI has no name for Metal. The shaders are D3D12's (DXIL), so callers must pick what they'd pick there.
    nvrhi::Object getNativeObject(nvrhi::ObjectType type) override
    {
        return type == kMetalDevice && !pretend ? nvrhi::Object(core.GetDeviceNativeObject(device)) : nullptr;
    }
    nvrhi::GraphicsAPI getGraphicsAPI() override { return nvrhi::GraphicsAPI::D3D12; }
    bool queryFeatureSupport(nvrhi::Feature feature, void*, size_t) override
    {
        return hasRays && (feature == nvrhi::Feature::RayTracingAccelStruct || feature == nvrhi::Feature::RayTracingPipeline
            || feature == nvrhi::Feature::RayQuery);
    }
    nvrhi::IMessageCallback* getMessageCallback() override { return messages; }
    bool isAftermathEnabled() override { return false; }

    void* mapBuffer(nvrhi::IBuffer* b, nvrhi::CpuAccessMode access) override;
    void unmapBuffer(nvrhi::IBuffer* b) override;
    nvrhi::MemoryRequirements getTextureMemoryRequirements(nvrhi::ITexture* t) override;
    nvrhi::MemoryRequirements getBufferMemoryRequirements(nvrhi::IBuffer* b) override;
    nvrhi::MemoryRequirements getAccelStructMemoryRequirements(nvrhi::rt::IAccelStruct* as) override;
    nvrhi::TimerQueryHandle createTimerQuery() override;
    bool pollTimerQuery(nvrhi::ITimerQuery* query) override;
    float getTimerQueryTime(nvrhi::ITimerQuery* query) override;
    void resetTimerQuery(nvrhi::ITimerQuery* query) override;

    RAY_MAC_MISSING(nvrhi::HeapHandle, createHeap, const nvrhi::HeapDesc&)
    RAY_MAC_MISSING(bool, queryTopLevelAccelStructPrebuildInfo, const nvrhi::rt::AccelStructDesc&, uint32_t, nvrhi::rt::AccelStructPrebuildInfo&)
    RAY_MAC_MISSING(bool, bindTextureMemory, nvrhi::ITexture*, nvrhi::IHeap*, uint64_t)
    RAY_MAC_MISSING(nvrhi::TextureHandle, createHandleForNativeTexture, nvrhi::ObjectType, nvrhi::Object, const nvrhi::TextureDesc&)
    RAY_MAC_MISSING(void, getTextureTiling, nvrhi::ITexture*, uint32_t*, nvrhi::PackedMipDesc*, nvrhi::TileShape*, uint32_t*, nvrhi::SubresourceTiling*)
    RAY_MAC_MISSING(void, updateTextureTileMappings, nvrhi::ITexture*, const nvrhi::TextureTilesMapping*, uint32_t, nvrhi::CommandQueue)
    RAY_MAC_MISSING(nvrhi::SamplerFeedbackTextureHandle, createSamplerFeedbackTexture, nvrhi::ITexture*, const nvrhi::SamplerFeedbackTextureDesc&)
    RAY_MAC_MISSING(nvrhi::SamplerFeedbackTextureHandle, createSamplerFeedbackForNativeTexture, nvrhi::ObjectType, nvrhi::Object, nvrhi::ITexture*)
    RAY_MAC_MISSING(bool, bindBufferMemory, nvrhi::IBuffer*, nvrhi::IHeap*, uint64_t)
    RAY_MAC_MISSING(nvrhi::BufferHandle, createHandleForNativeBuffer, nvrhi::ObjectType, nvrhi::Object, const nvrhi::BufferDesc&)
    RAY_MAC_MISSING(nvrhi::ShaderHandle, createShaderSpecialization, nvrhi::IShader*, const nvrhi::ShaderSpecialization*, uint32_t)
    RAY_MAC_MISSING(nvrhi::MeshletPipelineHandle, createMeshletPipeline, const nvrhi::MeshletPipelineDesc&, nvrhi::FramebufferInfo const&)
    RAY_MAC_MISSING(nvrhi::MeshletPipelineHandle, createMeshletPipeline, const nvrhi::MeshletPipelineDesc&, nvrhi::IFramebuffer*)
    RAY_MAC_MISSING(nvrhi::rt::OpacityMicromapHandle, createOpacityMicromap, const nvrhi::rt::OpacityMicromapDesc&)
    RAY_MAC_MISSING(nvrhi::rt::cluster::OperationSizeInfo, getClusterOperationSizeInfo, const nvrhi::rt::cluster::OperationParams&)
    RAY_MAC_MISSING(bool, bindAccelStructMemory, nvrhi::rt::IAccelStruct*, nvrhi::IHeap*, uint64_t)
    RAY_MAC_MISSING(void, queueWaitForCommandList, nvrhi::CommandQueue, nvrhi::CommandQueue, uint64_t)
    RAY_MAC_MISSING(nvrhi::CommandListLifetimeTrackerHandle, createCommandListLifetimeTracker, nvrhi::CommandQueue)
    RAY_MAC_MISSING(nvrhi::FormatSupport, queryFormatSupport, nvrhi::Format)
    RAY_MAC_MISSING(nvrhi::coopvec::DeviceFeatures, queryCoopVecFeatures)
    RAY_MAC_MISSING(nvrhi::coopvec::MatMulFormatSupport, queryCoopVecMatMulFormatSupport, const nvrhi::coopvec::MatMulFormatCombo&)
    RAY_MAC_MISSING(nvrhi::coopvec::TrainingFormatSupport, queryCoopVecTrainingFormatSupport, nvrhi::coopvec::DataType)
    RAY_MAC_MISSING(size_t, getCoopVecMatrixSize, nvrhi::coopvec::DataType, nvrhi::coopvec::MatrixLayout, int, int)
    RAY_MAC_MISSING(nvrhi::Object, getNativeQueue, nvrhi::ObjectType, nvrhi::CommandQueue)
    RAY_MAC_MISSING(nvrhi::AftermathCrashDumpHelper&, getAftermathCrashDumpHelper)

    nvrhi::IMessageCallback* messages;
    nri::CoreInterface core = {};
    nri::RayTracingInterface rays = {};
    nri::HelperInterface helper = {};
    bool hasRays = false;
    bool pretend = false; // NRI's do-nothing device: no memory to write to, no sizes
    bool unsent = false;  // everything is made and recorded for real, but the GPU never gets it (Gpu::MetalUnsent)

    struct TimerBlock
    {
        nri::QueryPool* pool = nullptr;
        nri::Buffer* results = nullptr;
        nri::Buffer* scratch = nullptr; // 16 bytes nobody reads (CommandList::Stamp)
        uint32_t stampSize = 0;
    };
    std::vector<TimerBlock> m_timerBlocks;
    void FreeTimer(uint32_t slot) { m_freeTimers.push_back(slot); }
    BindingLayout* ClearLayout(); // one writable texture: what clearing one takes
    nri::Device* device = nullptr;
    nri::Queue* queue = nullptr;

private:
    void DestroyTimers();
    void DestroyClassic();
    bool SubmitWithClassic(const Recording& recording, const nri::FenceSubmitDesc& finished);
    ClassicQueue* m_classic = nullptr;
    bool m_saidEmptyTimer = false;

    std::vector<uint32_t> m_freeTimers;
    nvrhi::BindingLayoutHandle m_clearLayout;
    nri::Fence* m_fence = nullptr; // counts submissions
    uint64_t m_submitted = 0;
    std::vector<std::pair<uint64_t, nri::Descriptor*>> m_retired;
};
}
