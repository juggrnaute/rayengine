// RayEngine - NVRHI on NRI: ray tracing.
// Copyright (c) 2026 RayEngine contributors.

#include "NriRays.h"
#include "NriTranslate.h"

#include <algorithm>
#include <cstring>

using nvrhi::checked_cast;

namespace ray::mac
{
AccelStruct::AccelStruct(Device& device, const nvrhi::rt::AccelStructDesc& desc) : TrackedBuffer(m_memory), m_desc(desc), m_device(device)
{
    m_memory.debugName = desc.debugName;
    m_memory.isAccelStructStorage = true;
    m_memory.enableAutomaticStateTracking(desc.isTopLevel ? nvrhi::ResourceStates::AccelStructRead : nvrhi::ResourceStates::AccelStructBuildBlas);
}

AccelStruct::~AccelStruct()
{
    if (view)
        m_device.core.DestroyDescriptor(view);
    if (structure)
        m_device.rays.DestroyAccelerationStructure(structure);
}

uint64_t AccelStruct::getDeviceAddress() const
{
    return m_device.rays.GetAccelerationStructureHandle(*structure);
}

static nri::AccelerationStructureBits ToNri(nvrhi::rt::AccelStructBuildFlags flags)
{
    using F = nvrhi::rt::AccelStructBuildFlags;
    using N = nri::AccelerationStructureBits;
    N result = N::NONE;
    auto add = [&](F from, N to) {
        if ((flags & from) != 0)
            result = result | to;
    };
    add(F::AllowUpdate, N::ALLOW_UPDATE);
    add(F::AllowCompaction, N::ALLOW_COMPACTION);
    add(F::PreferFastTrace, N::PREFER_FAST_TRACE);
    add(F::PreferFastBuild, N::PREFER_FAST_BUILD);
    add(F::MinimizeMemory, N::MINIMIZE_MEMORY);
    return result;
}

static nri::BottomLevelGeometryDesc ToNri(const nvrhi::rt::GeometryDesc& geometry)
{
    if (geometry.geometryType != nvrhi::rt::GeometryType::Triangles || geometry.useTransform || geometry.geometryData.triangles.opacityMicromap)
        Missing("a mesh of anything but plain triangles");
    const nvrhi::rt::GeometryTriangles& from = geometry.geometryData.triangles;
    nri::BottomLevelGeometryDesc result = {};
    result.type = nri::BottomLevelGeometryType::TRIANGLES;
    if ((geometry.flags & nvrhi::rt::GeometryFlags::Opaque) != 0)
        result.flags = result.flags | nri::BottomLevelGeometryBits::OPAQUE_GEOMETRY;
    if ((geometry.flags & nvrhi::rt::GeometryFlags::NoDuplicateAnyHitInvocation) != 0)
        result.flags = result.flags | nri::BottomLevelGeometryBits::NO_DUPLICATE_ANY_HIT_INVOCATION;
    result.triangles.vertexBuffer = from.vertexBuffer ? checked_cast<Buffer*>(from.vertexBuffer)->buffer : nullptr;
    result.triangles.vertexOffset = from.vertexOffset;
    result.triangles.vertexNum = from.vertexCount;
    result.triangles.vertexStride = uint16_t(from.vertexStride);
    result.triangles.vertexFormat = ToNri(from.vertexFormat);
    if (from.indexFormat != nvrhi::Format::UNKNOWN)
    {
        result.triangles.indexBuffer = from.indexBuffer ? checked_cast<Buffer*>(from.indexBuffer)->buffer : nullptr;
        result.triangles.indexOffset = from.indexOffset;
        result.triangles.indexNum = from.indexCount;
        result.triangles.indexType = from.indexFormat == nvrhi::Format::R16_UINT ? nri::IndexType::UINT16 : nri::IndexType::UINT32;
    }
    return result;
}

nvrhi::rt::AccelStructHandle Device::createAccelStruct(const nvrhi::rt::AccelStructDesc& desc)
{
    if (desc.isVirtual)
        Missing("createAccelStruct without memory");
    std::vector<nri::BottomLevelGeometryDesc> geometries;
    for (const nvrhi::rt::GeometryDesc& geometry : desc.bottomLevelGeometries)
        geometries.push_back(ToNri(geometry));
    nri::AccelerationStructureDesc nriDesc = {};
    nriDesc.type = desc.isTopLevel ? nri::AccelerationStructureType::TOP_LEVEL : nri::AccelerationStructureType::BOTTOM_LEVEL;
    nriDesc.flags = ToNri(desc.buildFlags);
    nriDesc.geometries = desc.isTopLevel ? nullptr : geometries.data();
    nriDesc.geometryOrInstanceNum = uint32_t(desc.isTopLevel ? desc.topLevelMaxInstances : geometries.size());

    AccelStruct* result = new AccelStruct(*this, desc);
    nvrhi::rt::AccelStructHandle handle = nvrhi::rt::AccelStructHandle::Create(result);
    if (!Ok(rays.CreateCommittedAccelerationStructure(*device, nri::MemoryLocation::DEVICE, 0.0f, nriDesc, result->structure), "create an acceleration structure"))
        return nullptr;
    rays.GetAccelerationStructureMemoryDesc2(*device, nriDesc, nri::MemoryLocation::DEVICE, result->memory);
    if (desc.isTopLevel && !Ok(rays.CreateAccelerationStructureDescriptor(*result->structure, result->view), "create an acceleration structure's view"))
        return nullptr;
    return handle;
}

nvrhi::MemoryRequirements Device::getAccelStructMemoryRequirements(nvrhi::rt::IAccelStruct* as)
{
    const nri::MemoryDesc& memory = checked_cast<AccelStruct*>(as)->memory;
    return { memory.size, memory.alignment };
}

void CommandList::setAccelStructState(nvrhi::rt::IAccelStruct* as, nvrhi::ResourceStates state)
{
    Keep(as);
    m_states.requireBufferState(checked_cast<AccelStruct*>(as), state);
}

void CommandList::buildBottomLevelAccelStruct(nvrhi::rt::IAccelStruct* as, const nvrhi::rt::GeometryDesc* geometries, size_t count,
    nvrhi::rt::AccelStructBuildFlags flags)
{
    AccelStruct* mesh = checked_cast<AccelStruct*>(as);
    const bool update = (flags & nvrhi::rt::AccelStructBuildFlags::PerformUpdate) != 0;
    std::vector<nri::BottomLevelGeometryDesc> nriGeometries;
    for (size_t i = 0; i < count; i++)
    {
        nriGeometries.push_back(ToNri(geometries[i]));
        const nvrhi::rt::GeometryTriangles& triangles = geometries[i].geometryData.triangles;
        for (nvrhi::IBuffer* input : { triangles.vertexBuffer, triangles.indexBuffer })
        {
            if (!input)
                continue;
            Keep(input);
            if (m_automaticBarriers)
                setBufferState(input, nvrhi::ResourceStates::AccelStructBuildInput);
        }
    }
    EndRendering();
    Keep(as);
    if (m_automaticBarriers)
        setAccelStructState(as, nvrhi::ResourceStates::AccelStructWrite);
    commitBarriers();

    nri::BuildBottomLevelAccelerationStructureDesc desc = {};
    desc.dst = mesh->structure;
    desc.src = update ? mesh->structure : nullptr;
    desc.geometries = nriGeometries.data();
    desc.geometryNum = uint32_t(count);
    desc.scratchBuffer = Temporary(update ? m_device.rays.GetAccelerationStructureUpdateScratchBufferSize(*mesh->structure)
        : m_device.rays.GetAccelerationStructureBuildScratchBufferSize(*mesh->structure), nri::BufferUsageBits::SCRATCH, nri::MemoryLocation::DEVICE);
    if (desc.scratchBuffer)
        m_device.rays.CmdBuildBottomLevelAccelerationStructures(Work(), &desc, 1);
}

void CommandList::buildTopLevelAccelStruct(nvrhi::rt::IAccelStruct* as, const nvrhi::rt::InstanceDesc* instances, size_t count,
    nvrhi::rt::AccelStructBuildFlags flags)
{
    static_assert(sizeof(nri::TopLevelInstance) == sizeof(nvrhi::rt::InstanceDesc));
    AccelStruct* scene = checked_cast<AccelStruct*>(as);
    std::vector<nri::TopLevelInstance> nriInstances(count);
    scene->meshes.clear();
    for (size_t i = 0; i < count; i++)
    {
        // The two are the same bits (D3D12's), but for the last field: NVRHI has our object there, NRI an address.
        std::memcpy(static_cast<void*>(&nriInstances[i]), &instances[i], sizeof(nri::TopLevelInstance));
        nriInstances[i].accelerationStructureHandle = 0;
        if (!instances[i].bottomLevelAS)
        {
            nriInstances[i].mask = 0; // no ray looks at it: Apple doesn't say what an instance with no mesh does
            continue;
        }
        nriInstances[i].accelerationStructureHandle = instances[i].bottomLevelAS->getDeviceAddress();
        scene->meshes.push_back(instances[i].bottomLevelAS);
        if (m_automaticBarriers)
            setAccelStructState(instances[i].bottomLevelAS, nvrhi::ResourceStates::AccelStructBuildBlas);
    }
    BuildTopLevel(scene, Upload(nriInstances.data(), count * sizeof(nri::TopLevelInstance), nri::BufferUsageBits::ACCELERATION_STRUCTURE_BUILD_INPUT),
        0, count, flags);
}

// The instances were written by a shader, or by the engine: the same bits, each with its mesh's address in place of our
// object. So nothing here knows which meshes they are, and the caller keeps those alive and built.
void CommandList::buildTopLevelAccelStructFromBuffer(nvrhi::rt::IAccelStruct* as, nvrhi::IBuffer* instances, uint64_t offset, size_t count,
    nvrhi::rt::AccelStructBuildFlags flags)
{
    AccelStruct* scene = checked_cast<AccelStruct*>(as);
    scene->meshes.clear();
    Keep(instances);
    if (m_automaticBarriers)
        setBufferState(instances, nvrhi::ResourceStates::AccelStructBuildInput);
    BuildTopLevel(scene, checked_cast<Buffer*>(instances)->buffer, offset, count, flags);
}

void CommandList::BuildTopLevel(AccelStruct* scene, nri::Buffer* instances, uint64_t offset, size_t count, nvrhi::rt::AccelStructBuildFlags flags)
{
    const bool update = (flags & nvrhi::rt::AccelStructBuildFlags::PerformUpdate) != 0;
    EndRendering();
    Keep(scene);
    if (m_automaticBarriers)
        setAccelStructState(scene, nvrhi::ResourceStates::AccelStructWrite);
    commitBarriers();

    nri::BuildTopLevelAccelerationStructureDesc desc = {};
    desc.dst = scene->structure;
    desc.src = update ? scene->structure : nullptr;
    desc.instanceNum = uint32_t(count);
    desc.instanceBuffer = instances;
    desc.instanceOffset = offset;
    desc.scratchBuffer = Temporary(update ? m_device.rays.GetAccelerationStructureUpdateScratchBufferSize(*scene->structure)
        : m_device.rays.GetAccelerationStructureBuildScratchBufferSize(*scene->structure), nri::BufferUsageBits::SCRATCH, nri::MemoryLocation::DEVICE);
    if (desc.instanceBuffer && desc.scratchBuffer)
        m_device.rays.CmdBuildTopLevelAccelerationStructures(Work(), &desc, 1);
}

RayPipeline::~RayPipeline()
{
    if (pipeline)
        m_device.core.DestroyPipeline(pipeline);
    if (bindings.layout)
        m_device.core.DestroyPipelineLayout(bindings.layout);
}

int RayPipeline::GroupOf(const std::string& name) const
{
    const auto found = std::find(groups.begin(), groups.end(), name);
    return found == groups.end() ? -1 : int(found - groups.begin());
}

nvrhi::rt::ShaderTableHandle RayPipeline::createShaderTable(nvrhi::rt::ShaderTableDesc const& desc)
{
    return nvrhi::rt::ShaderTableHandle::Create(new ShaderTable(m_device, desc, this));
}

uint32_t ShaderTable::Find(const char* name, nvrhi::IBindingSet* bindings)
{
    if (bindings)
        Missing("a shader table entry with bindings of its own");
    const int group = m_pipeline->GroupOf(name);
    if (group < 0)
        m_device.messages->message(nvrhi::MessageSeverity::Error, (std::string("The ray tracing pipeline has no shader called ") + name).c_str());
    return uint32_t(std::max(group, 0));
}

int ShaderTable::Add(std::vector<nri::ShaderRecord>& records, const char* name, nvrhi::IBindingSet* bindings)
{
    records.push_back({ Find(name, bindings), nullptr });
    return int(records.size()) - 1;
}

nvrhi::rt::PipelineHandle Device::createRayTracingPipeline(const nvrhi::rt::PipelineDesc& desc)
{
    RayPipeline* result = new RayPipeline(*this, desc);
    nvrhi::rt::PipelineHandle handle = nvrhi::rt::PipelineHandle::Create(result);
    std::vector<nri::ShaderDesc> shaders;
    std::vector<nri::ShaderGroupDesc> groups;
    auto add = [&](nvrhi::IShader* handleToAdd) -> uint32_t { // its number in the library, from 1; 0 for none
        if (!handleToAdd)
            return 0;
        const Shader* shader = checked_cast<Shader*>(handleToAdd);
        nri::ShaderDesc shaderDesc = {};
        shaderDesc.stage = ToNri(shader->getDesc().shaderType);
        shaderDesc.bytecode = shader->bytecode.data();
        shaderDesc.size = shader->bytecode.size();
        shaderDesc.entryPointName = shader->getDesc().entryName.c_str();
        shaders.push_back(shaderDesc);
        return uint32_t(shaders.size());
    };
    for (const nvrhi::rt::PipelineShaderDesc& shader : desc.shaders)
    {
        if (shader.bindingLayout)
            Missing("a ray tracing shader with bindings of its own");
        groups.push_back({ { add(shader.shader) } });
        result->groups.push_back(shader.exportName.empty() ? shader.shader->getDesc().entryName : shader.exportName);
    }
    for (const nvrhi::rt::PipelineHitGroupDesc& hit : desc.hitGroups)
    {
        if (hit.bindingLayout || hit.isProceduralPrimitive)
            Missing("a hit group with bindings of its own or for procedural shapes");
        const uint32_t closest = add(hit.closestHitShader), any = add(hit.anyHitShader);
        groups.push_back({ { closest, any } });
        result->groups.push_back(hit.exportName);
    }
    if (!CreatePipelineLayout(desc.globalBindingLayouts, nri::StageBits::RAY_TRACING_SHADERS, result->bindings))
        return nullptr;

    const nri::ShaderLibraryDesc library = { shaders.data(), uint32_t(shaders.size()) };
    nri::RayTracingPipelineDesc nriDesc = {};
    nriDesc.pipelineLayout = result->bindings.layout;
    nriDesc.shaderLibrary = &library;
    nriDesc.shaderGroups = groups.data();
    nriDesc.shaderGroupNum = uint32_t(groups.size());
    nriDesc.recursionMaxDepth = desc.maxRecursionDepth;
    nriDesc.rayPayloadMaxSize = desc.maxPayloadSize;
    nriDesc.rayHitAttributeMaxSize = desc.maxAttributeSize;
    const MakingPipeline making;
    if (!Ok(rays.CreateRayTracingPipeline(*device, nriDesc, result->pipeline), "create a ray tracing pipeline (converts the shaders)"))
        return nullptr;
    return handle;
}

void CommandList::setRayTracingState(const nvrhi::rt::State& state)
{
    ShaderTable* table = checked_cast<ShaderTable*>(state.shaderTable);
    RayPipeline* pipeline = checked_cast<RayPipeline*>(table->getPipeline());
    Keep(table);
    EndRendering();
    if (m_automaticBarriers)
        for (nvrhi::IBindingSet* set : state.bindings)
            setResourceStatesForBindingSet(set);
    commitBarriers();
    Bind(nri::BindPoint::RAY_TRACING, pipeline->bindings, state.bindings);
    m_device.core.CmdSetPipeline(*commands, *pipeline->pipeline);

    nri::ShaderBindingTableDesc desc = {};
    desc.raygen = table->rayGen;
    desc.miss = { table->miss.data(), uint32_t(table->miss.size()) };
    desc.hit = { table->hit.data(), uint32_t(table->hit.size()) };
    nri::ShaderBindingTableLayout layout = {};
    m_rays = {};
    if (!m_device.Ok(m_device.rays.GetShaderBindingTableLayout(*m_device.device, desc, layout), "lay out a shader table"))
        return;
    if (m_device.pretend)
        layout = { 256, { 0, 64, 64 }, { 64, 64, 64 }, { 128, 64, 64 }, {} }; // the do-nothing device gives no sizes
    std::vector<uint8_t> data(layout.size);
    if (!m_device.Ok(m_device.rays.WriteShaderBindingTable(*pipeline->pipeline, desc, data.size(), data.data()), "write a shader table"))
        return;
    nri::Buffer* buffer = Upload(data.data(), data.size(), nri::BufferUsageBits::SHADER_BINDING_TABLE);
    auto region = [&](const nri::ShaderTableLayout& part) {
        return part.size ? nri::StridedBufferRegion{ buffer, part.offset, part.size, part.stride } : nri::StridedBufferRegion{};
    };
    m_rays.raygenShaderRecord = region(layout.raygen);
    m_rays.missShaderBindingTable = region(layout.miss);
    m_rays.hitShaderBindingTable = region(layout.hit);
}

void CommandList::dispatchRays(const nvrhi::rt::DispatchRaysArguments& args)
{
    if (!m_rays.raygenShaderRecord.buffer)
        return; // already reported by setRayTracingState
    if (m_volatileWritten)
        BindSets();
    m_rays.width = args.width;
    m_rays.height = args.height;
    m_rays.depth = args.depth;
    m_device.rays.CmdDispatchRays(Work(), m_rays);
}
}
