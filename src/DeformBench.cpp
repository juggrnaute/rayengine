// RayEngine - Deform's measurement (D0).
// Copyright (c) 2026 RayEngine contributors.

#include "DeformBench.h"
#include "render/Zeroed.h"

#include "Viewer.h"
#include "render/DeformBenchMeshes.h"
#include "bench/DeformBenchParameters.h"
#include "stats/Stopwatch.h"

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <donut/engine/ShaderFactory.h>
#include <json/json.h>
#include <nvrhi/utils.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX   // (windows.h's min and max macros would break std::max)
#endif
#include <d3d12.h>
#endif

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace
    {
        constexpr uint32_t kPoses = 16;                 // phases of the sway each copy steps through
        constexpr int kWarmup = 3;
        constexpr int kMeasured = 20;
        constexpr uint64_t kMaxTriangles = 4u << 20;    // copies x triangles above this are skipped (memory)

        struct Bench
        {
            nvrhi::IDevice* device = nullptr;
            nvrhi::CommandListHandle commandList;
            nvrhi::TimerQueryHandle timer;

            // Records, runs and waits; the GPU time between the timer's marks, in milliseconds.
            template <typename Record>
            float Gpu(Record&& record)
            {
                commandList->open();
                record(commandList.Get(), timer.Get());
                commandList->close();
                device->executeCommandList(commandList);
                device->waitForIdle();
                device->runGarbageCollection();
                return device->getTimerQueryTime(timer) * 1000.f;
            }
        };

        nvrhi::BufferHandle MakeBuffer(nvrhi::IDevice* device, uint64_t bytes, const char* name, nvrhi::ResourceStates state, bool buildInput)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = std::max<uint64_t>(bytes, 4);
            desc.debugName = name;
            desc.isAccelStructBuildInput = buildInput;
            desc.initialState = state;
            desc.keepInitialState = true;
            return device->createBuffer(desc);
        }

        // One deforming copy: its own vertices and its own BLAS (built to allow refits).
        struct Copy
        {
            nvrhi::BufferHandle vertices;
            nvrhi::rt::AccelStructDesc desc;
            nvrhi::rt::AccelStructHandle blas;
        };

        nvrhi::rt::AccelStructDesc BlasDesc(const BenchMesh& mesh, nvrhi::IBuffer* vertices, nvrhi::IBuffer* indices)
        {
            nvrhi::rt::AccelStructDesc desc;
            desc.isTopLevel = false;
            desc.debugName = mesh.name;
            desc.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowUpdate;
            nvrhi::rt::GeometryDesc geometry;
            auto& triangles = geometry.geometryData.triangles;
            triangles.indexBuffer = indices;
            triangles.indexFormat = nvrhi::Format::R32_UINT;
            triangles.indexCount = uint32_t(mesh.indices.size());
            triangles.vertexBuffer = vertices;
            triangles.vertexFormat = nvrhi::Format::RGB32_FLOAT;
            triangles.vertexStride = sizeof(float3);
            triangles.vertexCount = uint32_t(mesh.positions.size());
            geometry.geometryType = nvrhi::rt::GeometryType::Triangles;
            geometry.flags = nvrhi::rt::GeometryFlags::Opaque;
            desc.bottomLevelGeometries.push_back(geometry);
            return desc;
        }

        // The BLAS's size on the GPU as the driver reports it (D3D12 only; -1 elsewhere).
        int64_t BlasBytes(nvrhi::IDevice* device, const BenchMesh& mesh)
        {
#if defined(_WIN32)
            if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D12)
            {
                ID3D12Device* native = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
                ID3D12Device5* device5 = nullptr;
                if (native && SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(&device5))))
                {
                    D3D12_RAYTRACING_GEOMETRY_DESC geometry = {};
                    geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                    geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
                    geometry.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
                    geometry.Triangles.IndexCount = UINT(mesh.indices.size());
                    geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
                    geometry.Triangles.VertexCount = UINT(mesh.positions.size());
                    geometry.Triangles.VertexBuffer.StrideInBytes = sizeof(float3);
                    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
                    inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
                    inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE
                        | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
                    inputs.NumDescs = 1;
                    inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
                    inputs.pGeometryDescs = &geometry;
                    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
                    device5->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
                    device5->Release();
                    return int64_t(info.ResultDataMaxSizeInBytes);
                }
            }
#else
            (void)device;
            (void)mesh;
#endif
            return -1;
        }

        // The copies of one mesh, their vertices stepping through the sway's poses.
        struct CopySet
        {
            const BenchMesh* mesh = nullptr;
            nvrhi::BufferHandle indices;
            nvrhi::BufferHandle poses;   // kPoses poses, one after another
            std::vector<Copy> copies;
            uint64_t vertexBytes = 0;

            void Create(nvrhi::IDevice* device, nvrhi::ICommandList* commandList, const BenchMesh& source, uint32_t count, float amount)
            {
                mesh = &source;
                vertexBytes = source.positions.size() * sizeof(float3);
                indices = MakeBuffer(device, source.indices.size() * sizeof(uint32_t), "BenchIndices", nvrhi::ResourceStates::AccelStructBuildInput, true);
                commandList->writeBuffer(indices, source.indices.data(), source.indices.size() * sizeof(uint32_t));
                std::vector<float3> all;
                all.reserve(source.positions.size() * kPoses);
                for (uint32_t p = 0; p < kPoses; ++p)
                {
                    const std::vector<float3> pose = BendBenchMesh(source, amount, 6.2831853f * float(p) / kPoses);
                    all.insert(all.end(), pose.begin(), pose.end());
                }
                poses = MakeBuffer(device, all.size() * sizeof(float3), "BenchPoses", nvrhi::ResourceStates::CopySource, false);
                commandList->writeBuffer(poses, all.data(), all.size() * sizeof(float3));
                copies.resize(count);
                for (Copy& copy : copies)
                {
                    copy.vertices = MakeBuffer(device, vertexBytes, "BenchVertices", nvrhi::ResourceStates::AccelStructBuildInput, true);
                    commandList->writeBuffer(copy.vertices, source.positions.data(), vertexBytes);
                    copy.desc = BlasDesc(source, copy.vertices, indices);
                    copy.blas = device->createAccelStruct(copy.desc);
                }
            }

            // Each copy to its pose for this frame (copies a phase apart, as neighbours would be).
            void Pose(nvrhi::ICommandList* commandList, uint32_t frame) const
            {
                for (uint32_t k = 0; k < copies.size(); ++k)
                    commandList->copyBuffer(copies[k].vertices, 0, poses, uint64_t((frame + k) % kPoses) * vertexBytes, vertexBytes);
                // The copies' barriers here, before the timer starts, so only the builds are timed.
                for (const Copy& copy : copies)
                    commandList->setBufferState(copy.vertices, nvrhi::ResourceStates::AccelStructBuildInput);
                commandList->commitBarriers();
            }

            void Build(nvrhi::ICommandList* commandList, bool update) const
            {
                for (const Copy& copy : copies)
                {
                    nvrhi::rt::AccelStructDesc desc = copy.desc;
                    if (update)
                        desc.buildFlags = desc.buildFlags | nvrhi::rt::AccelStructBuildFlags::PerformUpdate;
                    nvrhi::utils::BuildBottomLevelAccelStruct(commandList, copy.blas, desc);
                }
            }

            // Every copy's BLAS made writable in one step, before the timer, then all built with no
            // barriers in between (they are independent), so the GPU can run them side by side.
            // NVRHI otherwise commits its barriers before each build separately.
            void PrepareBatch(nvrhi::ICommandList* commandList) const
            {
                for (const Copy& copy : copies)
                    commandList->setAccelStructState(copy.blas, nvrhi::ResourceStates::AccelStructWrite);
                commandList->commitBarriers();
            }

            void BuildBatched(nvrhi::ICommandList* commandList, bool update) const
            {
                commandList->setEnableAutomaticBarriers(false);
                Build(commandList, update);
                commandList->setEnableAutomaticBarriers(true);
            }
        };

        // The middle value: steadier than the mean when the GPU's clocks ramp up between frames.
        float Median(std::vector<float> values)
        {
            if (values.empty())
                return 0.f;
            std::sort(values.begin(), values.end());
            return values[values.size() / 2];
        }

        // Part 1: refit and rebuild every frame, for each mesh and copy count.
        Json::Value MeasureUpdates(Bench& bench, const std::vector<BenchMesh>& meshes)
        {
            Json::Value rows(Json::arrayValue);
            log::info("Deform bench: BLAS update every frame (GPU ms for all copies, median of %d frames; refit / rebuild; memory)", kMeasured);
            for (const BenchMesh& mesh : meshes)
                for (uint32_t count : { 1u, 8u, 64u, 512u })
                {
                    if (uint64_t(count) * mesh.TriangleCount() > kMaxTriangles)
                        continue;
                    CopySet set;
                    bench.commandList->open();
                    set.Create(bench.device, bench.commandList, mesh, count, mesh.water ? 0.5f : 0.3f * mesh.height);
                    bench.commandList->close();
                    bench.device->executeCommandList(bench.commandList);
                    bench.device->waitForIdle();

                    const float buildMs = bench.Gpu([&](nvrhi::ICommandList* cl, nvrhi::ITimerQuery* timer) {
                        cl->beginTimerQuery(timer);
                        set.Build(cl, false);
                        cl->endTimerQuery(timer);
                    });
                    auto frames = [&](bool update, bool batched = false) {
                        std::vector<float> times;
                        for (int f = 0; f < kWarmup + kMeasured; ++f)
                        {
                            const float ms = bench.Gpu([&](nvrhi::ICommandList* cl, nvrhi::ITimerQuery* timer) {
                                set.Pose(cl, uint32_t(f));
                                if (batched)
                                    set.PrepareBatch(cl);
                                cl->beginTimerQuery(timer);
                                if (batched)
                                    set.BuildBatched(cl, update);
                                else
                                    set.Build(cl, update);
                                cl->endTimerQuery(timer);
                            });
                            if (f >= kWarmup)
                                times.push_back(ms);
                        }
                        return Median(times);
                    };
                    const float refitMs = frames(true);
                    const float refitBatchedMs = frames(true, true);
                    const float rebuildMs = frames(false);
                    // A rebuild as a rebuild-every-frame path would do it: built for speed, no refits.
                    for (Copy& copy : set.copies)
                    {
                        copy.desc.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastBuild;
                        copy.blas = bench.device->createAccelStruct(copy.desc);
                    }
                    const float fastRebuildMs = frames(false);
                    const int64_t blasBytes = BlasBytes(bench.device, mesh);

                    Json::Value row;
                    row["mesh"] = mesh.name;
                    row["triangles"] = mesh.TriangleCount();
                    row["copies"] = count;
                    row["firstBuildMs"] = buildMs;
                    row["refitMs"] = refitMs;
                    row["refitBatchedMs"] = refitBatchedMs;     // (no barriers between the copies' refits)
                    row["rebuildMs"] = rebuildMs;               // (fast to trace, refittable: as the refit's own BLAS)
                    row["fastBuildRebuildMs"] = fastRebuildMs;  // (fast to build, not refittable)
                    row["vertexBytesPerCopy"] = Json::UInt64(set.vertexBytes);
                    row["blasBytesPerCopy"] = Json::Int64(blasBytes);
                    const double totalMb = (double(set.vertexBytes) + double(std::max<int64_t>(blasBytes, 0))) * count / (1024.0 * 1024.0);
                    row["memoryMb"] = totalMb;
                    rows.append(row);
                    log::info("Deform bench: %-12s %6u tris x %3u copies: refit %7.3f ms (batched %7.3f), rebuild %7.3f ms (fast build %7.3f), %8.1f MB%s",
                        mesh.name.c_str(), mesh.TriangleCount(), count, refitMs, refitBatchedMs, rebuildMs, fastRebuildMs, totalMb, blasBytes < 0 ? " (vertices only)" : "");
                }
            return rows;
        }

        // Part 2: rays through refitted BLASes bent far from their built shape, against rebuilt ones.
        Json::Value MeasureTracing(Bench& bench, const BenchMesh& mesh, nvrhi::IComputePipeline* pipeline,
            nvrhi::IBindingLayout* layout, uint32_t width, uint32_t height)
        {
            Json::Value rows(Json::arrayValue);
            constexpr uint32_t kCopies = 64;
            constexpr uint32_t kSide = 128;   // 16,384 instances
            const float spacing = 0.6f;
            log::info("Deform bench: tracing %u x %u rays into %u instances of %s (%u copies)", width, height, kSide * kSide, mesh.name.c_str(), kCopies);

            nvrhi::BufferDesc sumDesc;
            sumDesc.byteSize = 4;
            sumDesc.structStride = 4;
            sumDesc.canHaveUAVs = true;
            sumDesc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            sumDesc.keepInitialState = true;
            sumDesc.debugName = "BenchSum";
            nvrhi::BufferHandle sum = bench.device->createBuffer(sumDesc);

            for (float bend : { 0.15f, 0.4f })
                for (int scenario = 0; scenario < 3; ++scenario)   // 0: built at rest; 1: built at rest, refitted bent; 2: rebuilt bent
                {
                    if (scenario == 0 && bend != 0.15f)
                        continue;   // (the rest pose doesn't depend on the bend)
                    CopySet set;
                    bench.commandList->open();
                    set.Create(bench.device, bench.commandList, mesh, kCopies, bend);
                    set.Build(bench.commandList, false);
                    bench.commandList->close();
                    bench.device->executeCommandList(bench.commandList);
                    bench.device->waitForIdle();   // (the first build finished before the second touches the BLAS)
                    bench.commandList->open();
                    if (scenario > 0)
                    {
                        const std::vector<float3> bent = BendBenchMesh(mesh, bend, 1.5707963f);   // the furthest the sway goes
                        for (const Copy& copy : set.copies)
                            bench.commandList->writeBuffer(copy.vertices, bent.data(), set.vertexBytes);
                        set.Build(bench.commandList, scenario == 1);
                    }
                    std::vector<nvrhi::rt::InstanceDesc> instances(kSide * kSide);
                    for (uint32_t i = 0; i < instances.size(); ++i)
                    {
                        nvrhi::rt::InstanceDesc& d = instances[i];
                        d = {};
                        d.bottomLevelAS = set.copies[(i * 2654435761u >> 7) % kCopies].blas.Get();
                        d.instanceMask = 0xFF;
                        d.flags = nvrhi::rt::InstanceFlags::TriangleCullDisable;
                        std::memcpy(d.transform, nvrhi::rt::c_IdentityTransform, sizeof(d.transform));
                        d.transform[3] = (float(i % kSide) - kSide * 0.5f) * spacing;
                        d.transform[11] = (float(i / kSide) - kSide * 0.5f) * spacing;
                    }
                    nvrhi::rt::AccelStructDesc tlasDesc;
                    tlasDesc.isTopLevel = true;
                    tlasDesc.topLevelMaxInstances = instances.size();
                    tlasDesc.debugName = "BenchTLAS";
                    nvrhi::rt::AccelStructHandle tlas = bench.device->createAccelStruct(tlasDesc);
                    bench.commandList->buildTopLevelAccelStruct(tlas, instances.data(), instances.size());
                    bench.commandList->close();
                    bench.device->executeCommandList(bench.commandList);
                    bench.device->waitForIdle();

                    nvrhi::BindingSetDesc setDesc;
                    setDesc.bindings = {
                        nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::DeformBenchConstants)),
                        nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
                        nvrhi::BindingSetItem::StructuredBuffer_UAV(0, sum),
                    };
                    nvrhi::BindingSetHandle bindings = bench.device->createBindingSet(setDesc, layout);

                    // A camera over the field's middle, looking down across it (the grass seen from
                    // standing height, its far side near the horizon: rays graze many clumps).
                    shader::DeformBenchConstants c = Zeroed<shader::DeformBenchConstants>();
                    c.size = uint2(width, height);
                    c.origin = float3(0.f, 1.7f, -float(kSide) * spacing * 0.3f);
                    const float3 forward = normalize(float3(0.f, -0.35f, 1.f));
                    const float3 right = normalize(cross(float3(0.f, 1.f, 0.f), forward));
                    const float3 up = cross(forward, right);
                    const float tanHalf = std::tan(0.5f * 60.f * 3.14159265f / 180.f);
                    c.forward = forward;
                    c.right = right * tanHalf * float(width) / float(height);
                    c.up = up * tanHalf;

                    auto trace = [&](nvrhi::ICommandList* cl) {
                        nvrhi::ComputeState state;
                        state.pipeline = pipeline;
                        state.bindings = { bindings };
                        cl->setComputeState(state);
                        cl->setPushConstants(&c, sizeof(c));
                        cl->dispatch((width + DEFORM_BENCH_GROUP_SIZE - 1) / DEFORM_BENCH_GROUP_SIZE, (height + DEFORM_BENCH_GROUP_SIZE - 1) / DEFORM_BENCH_GROUP_SIZE);
                    };
                    bench.Gpu([&](nvrhi::ICommandList* cl, nvrhi::ITimerQuery* timer) {
                        cl->beginTimerQuery(timer);
                        trace(cl);
                        cl->endTimerQuery(timer);
                    });
                    const float ms = bench.Gpu([&](nvrhi::ICommandList* cl, nvrhi::ITimerQuery* timer) {
                        cl->beginTimerQuery(timer);
                        for (int i = 0; i < kMeasured; ++i)
                        {
                            trace(cl);
                            nvrhi::utils::BufferUavBarrier(cl, sum);   // (one frame after another, not overlapping)
                        }
                        cl->endTimerQuery(timer);
                    }) / float(kMeasured);

                    static const char* names[] = { "built at rest", "refitted bent", "rebuilt bent" };
                    Json::Value row;
                    row["bendMetres"] = scenario == 0 ? 0.f : bend;
                    row["blas"] = names[scenario];
                    row["traceMs"] = ms;
                    rows.append(row);
                    log::info("Deform bench: bend %.2f m, %-14s: %.3f ms per frame of rays", scenario == 0 ? 0.f : bend, names[scenario], ms);
                }
            return rows;
        }

        // Part 3: the TLAS built again every frame with every instance leaning (as D1's lean does).
        Json::Value MeasureTlas(Bench& bench, const BenchMesh& mesh)
        {
            Json::Value rows(Json::arrayValue);
            CopySet set;
            bench.commandList->open();
            set.Create(bench.device, bench.commandList, mesh, 1, 0.f);
            set.Build(bench.commandList, false);
            bench.commandList->close();
            bench.device->executeCommandList(bench.commandList);
            bench.device->waitForIdle();

            for (uint32_t count : { 10000u, 100000u })
            {
                std::vector<nvrhi::rt::InstanceDesc> instances(count);
                nvrhi::rt::AccelStructDesc tlasDesc;
                tlasDesc.isTopLevel = true;
                tlasDesc.topLevelMaxInstances = count;
                tlasDesc.debugName = "BenchLeanTLAS";
                nvrhi::rt::AccelStructHandle tlas = bench.device->createAccelStruct(tlasDesc);
                const uint32_t side = uint32_t(std::ceil(std::sqrt(double(count))));
                std::vector<float> gpu, cpu;
                for (int f = 0; f < kWarmup + kMeasured; ++f)
                {
                    Stopwatch watch;
                    for (uint32_t i = 0; i < count; ++i)
                    {
                        // A lean: x and z shear with height, from a wind that varies across the field.
                        const float x = float(i % side) * 0.5f, z = float(i / side) * 0.5f;
                        const float lean = 0.2f * std::sin(0.3f * x + 0.2f * z + 0.4f * float(f));
                        nvrhi::rt::InstanceDesc& d = instances[i];
                        d = {};
                        d.bottomLevelAS = set.copies[0].blas.Get();
                        d.instanceMask = 0xFF;
                        std::memcpy(d.transform, nvrhi::rt::c_IdentityTransform, sizeof(d.transform));
                        d.transform[1] = lean;          // x += lean * y
                        d.transform[9] = 0.5f * lean;   // z += lean/2 * y
                        d.transform[3] = x;
                        d.transform[11] = z;
                    }
                    const double fillMs = watch.Milliseconds();
                    Stopwatch record;
                    double recordMs = 0.0;
                    const float gpuMs = bench.Gpu([&](nvrhi::ICommandList* cl, nvrhi::ITimerQuery* timer) {
                        record.Restart();
                        cl->beginTimerQuery(timer);
                        cl->buildTopLevelAccelStruct(tlas, instances.data(), instances.size());
                        cl->endTimerQuery(timer);
                        recordMs = record.Milliseconds();
                    });
                    if (f >= kWarmup)
                    {
                        gpu.push_back(gpuMs);
                        cpu.push_back(float(fillMs + recordMs));
                    }
                }
                Json::Value row;
                row["instances"] = count;
                row["gpuMs"] = Median(gpu);   // (built from instances in CPU memory, read over PCIe)
                row["cpuMs"] = Median(cpu);   // (filling the instances and recording the build)
                rows.append(row);
                log::info("Deform bench: TLAS of %6u leaning instances every frame: GPU %.3f ms, CPU %.3f ms (on the GPU, D1 would skip the CPU part)",
                    count, Median(gpu), Median(cpu));
            }
            return rows;
        }
    }

    bool RunDeformBench(Viewer& viewer, app::DeviceManager& deviceManager, const std::string& path)
    {
        Bench bench;
        bench.device = viewer.GetDevice();
        if (!bench.device->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct) || !bench.device->queryFeatureSupport(nvrhi::Feature::RayQuery))
        {
            log::error("Deform bench: this GPU or graphics API has no ray tracing.");
            return false;
        }
        nvrhi::CommandListParameters params;
        params.scratchMaxMemory = 256u << 20;   // (enough for the largest set; the laptop has 8 GB)
        params.scratchChunkSize = params.scratchMaxMemory;
        bench.commandList = bench.device->createCommandList(params);
        bench.timer = bench.device->createTimerQuery();

        nvrhi::ShaderHandle shader = viewer.GetShaderFactory()->CreateShader("rayengine/bench/DeformBench.hlsl", "Trace", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
        {
            log::error("Deform bench: couldn't load its shader (bench/DeformBench.hlsl).");
            return false;
        }
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::DeformBenchConstants)),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        nvrhi::BindingLayoutHandle layout = bench.device->createBindingLayout(layoutDesc);
        nvrhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.CS = shader;
        pipelineDesc.bindingLayouts = { layout };
        nvrhi::ComputePipelineHandle pipeline = bench.device->createComputePipeline(pipelineDesc);
        if (!pipeline)
        {
            log::error("Deform bench: couldn't create its pipeline.");
            return false;
        }

        const std::vector<BenchMesh> meshes = DeformBenchMeshes();
        log::info("Deform bench on %s (%s). Takes a minute.", deviceManager.GetRendererString(), nvrhi::utils::GraphicsAPIToString(bench.device->getGraphicsAPI()));

        Json::Value out;
        out["gpu"] = deviceManager.GetRendererString();
        out["api"] = nvrhi::utils::GraphicsAPIToString(bench.device->getGraphicsAPI());
        // Warm up first: the desktop's first rows came out slow while the GPU's clocks rose (2026-10-16).
        MeasureUpdates(bench, { meshes[0] });
        out["updates"] = MeasureUpdates(bench, meshes);
        out["tracing"] = MeasureTracing(bench, meshes[1], pipeline, layout, 1920, 1080);
        out["tlas"] = MeasureTlas(bench, meshes[0]);

        std::ofstream file(path);
        if (!file)
        {
            log::error("Deform bench: couldn't write %s", path.c_str());
            return false;
        }
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "  ";
        file << Json::writeString(writer, out) << "\n";
        log::info("Deform bench: wrote %s", path.c_str());
        return true;
    }
}
