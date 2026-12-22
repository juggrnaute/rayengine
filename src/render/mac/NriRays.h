// RayEngine - NVRHI on NRI: the ray tracing objects: acceleration structures, pipelines and shader tables.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "NriObjects.h"

namespace ray::mac
{
class AccelStruct final : public nvrhi::RefCounter<nvrhi::rt::IAccelStruct>, public TrackedBuffer
{
public:
    AccelStruct(Device& device, const nvrhi::rt::AccelStructDesc& desc);
    ~AccelStruct() override;

    const nvrhi::rt::AccelStructDesc& getDesc() const override { return m_desc; }
    bool isCompacted() const override { return false; }
    uint64_t getDeviceAddress() const override;

    nri::AccelerationStructure* structure = nullptr;
    nri::Descriptor* view = nullptr; // top level only
    nri::MemoryDesc memory = {};
    std::vector<nvrhi::rt::AccelStructHandle> meshes; // top level only: keeps its instances' meshes alive

private:
    nvrhi::rt::AccelStructDesc m_desc;
    nvrhi::BufferDesc m_memory; // what the state tracker sees
    Device& m_device;
};

class RayPipeline final : public nvrhi::RefCounter<nvrhi::rt::IPipeline>
{
public:
    RayPipeline(Device& device, const nvrhi::rt::PipelineDesc& desc) : m_desc(desc), m_device(device) {}
    ~RayPipeline() override;

    const nvrhi::rt::PipelineDesc& getDesc() const override { return m_desc; }
    nvrhi::rt::ShaderTableHandle createShaderTable(nvrhi::rt::ShaderTableDesc const& desc) override;
    int GroupOf(const std::string& name) const; // -1 if there's none

    PipelineBindings bindings;
    nri::Pipeline* pipeline = nullptr;
    std::vector<std::string> groups; // NRI numbers a pipeline's shader groups; NVRHI names them

private:
    nvrhi::rt::PipelineDesc m_desc;
    Device& m_device;
};

// Only the list of groups. The table itself is written into each command list that uses it.
class ShaderTable final : public nvrhi::RefCounter<nvrhi::rt::IShaderTable>
{
public:
    ShaderTable(Device& device, const nvrhi::rt::ShaderTableDesc& desc, RayPipeline* pipeline) : m_desc(desc), m_pipeline(pipeline), m_device(device) {}

    nvrhi::rt::ShaderTableDesc const& getDesc() const override { return m_desc; }
    uint32_t getNumEntries() const override { return uint32_t(1 + miss.size() + hit.size()); }
    nvrhi::rt::IPipeline* getPipeline() const override { return m_pipeline; }
    void setRayGenerationShader(const char* name, nvrhi::IBindingSet* bindings) override { rayGen = { Find(name, bindings), nullptr }; }
    int addMissShader(const char* name, nvrhi::IBindingSet* bindings) override { return Add(miss, name, bindings); }
    int addHitGroup(const char* name, nvrhi::IBindingSet* bindings) override { return Add(hit, name, bindings); }
    int addCallableShader(const char*, nvrhi::IBindingSet*) override { Missing("addCallableShader"); }
    void clearMissShaders() override { miss.clear(); }
    void clearHitShaders() override { hit.clear(); }
    void clearCallableShaders() override {}

    nri::ShaderRecord rayGen = {};
    std::vector<nri::ShaderRecord> miss;
    std::vector<nri::ShaderRecord> hit;

private:
    uint32_t Find(const char* name, nvrhi::IBindingSet* bindings);
    int Add(std::vector<nri::ShaderRecord>& records, const char* name, nvrhi::IBindingSet* bindings);

    nvrhi::rt::ShaderTableDesc m_desc;
    nvrhi::RefCountPtr<RayPipeline> m_pipeline;
    Device& m_device;
};
}
