// RayEngine - a project's own compute passes (decision 0024; docs/shaders.md, "Compute shaders"): each
// Compute Pass component's shader (`model Compute`) run every frame at its point of the frame (before
// anything is drawn, before the post effects, or after them), its kernels in order over their grids,
// on textures and buffers made and kept here for that component.
// The kernels are compiled one by one with the project's shaders (render/ShaderBuild:
// compute/ComputeShaderC<i>K<k>.bin); nothing runs while a project has none.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "rayengine/detail/Api.h"

#include <donut/core/math/math.h>
#include <donut/engine/DescriptorTableManager.h>
#include <nvrhi/nvrhi.h>

#include <map>
#include <memory>
#include <string>
#include <array>
#include <map>
#include <string>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class Profiler;

    // Where in the frame a Compute Pass runs (its `when`; decision 0024).
    enum class ComputeStage : uint32_t
    {
        BeforeRendering,    // before anything is drawn: what it makes, every shader reads this frame
        BeforePost,         // the denoised light, before exposure, bloom and tone mapping: it can change it
        AfterPost,          // the finished picture, before the project's Post shader and the UI
    };

    // What a stage of the frame gives its passes. Null where there is none (stand-ins are bound).
    struct ComputeFrame
    {
        ComputeStage stage = ComputeStage::BeforeRendering;
        nvrhi::rt::IAccelStruct* tlas = nullptr;    // the scene (TraceScene); before rendering, last frame's
        nvrhi::IBuffer* instances = nullptr;
        nvrhi::IBuffer* geometry = nullptr;
        nvrhi::IBuffer* objects = nullptr;          // by instance: its object and what it hangs under (ComputePasses::SetObjects)
        nvrhi::ITexture* position = nullptr;        // the G-buffer: world position and view depth (RGBA32F)
        nvrhi::ITexture* normal = nullptr;          // and normal and roughness (RGBA16F)
        nvrhi::ITexture* picture = nullptr;         // Before post: the light (RGBA16F); After post: the colours (RGBA8)
        donut::math::float3 camera{ 0.f, 0.f, 0.f };
        uint32_t screenWidth = 0, screenHeight = 0; // what `screen` means here: the picture's size (render size before rendering)
    };

    // One Compute Pass component's run this frame.
    struct ComputeRun
    {
        uint64_t key = 0;               // which component (its entity): what it made is kept under it
        int shader = -1;                // its shader's number among the project's (`model Compute`)
        SurfaceBlock settings{};        // its settings, as a material's block
        donut::math::float3 position{ 0.f, 0.f, 0.f };   // its GameObject's place
        ComputeStage stage = ComputeStage::BeforeRendering;
        bool on = true;                 // false: switched off; what it made is kept, nothing runs
        // Its `once` kernels don't run again when its settings change (the game's code changes them while
        // playing: a simulation must not start over at each).
        bool keepOnSettings = false;
    };

    class ComputePasses
    {
    public:
        ComputePasses(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout, std::shared_ptr<donut::engine::DescriptorTableManager> descriptors);
        ~ComputePasses();

        // The project's shaders were compiled again (numbers may have moved): everything made is dropped.
        void ShadersChanged();
        // Makes what this frame's runs need (dropping what no run names any more), before anything reads
        // the compute block: the textures and buffers, and the kernels' pipelines. A `screen` texture is
        // made at the render size for a pass before rendering, at the picture's (output) size after.
        void Prepare(nvrhi::ICommandList* commandList, const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs,
            uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight);
        // The compute block (kComputeBlockOffset): each readable texture's bindless index, in
        // ComputeTextureSlots' order, -1 where no run has made it.
        SurfaceBlock ComputeBlock(const std::vector<SurfaceShader>& shaders) const;
        // Runs the passes of `frame.stage` (in `runs`' order): each kernel in its order, each finished
        // before the next starts; `once` ones only when a pass starts or its settings changed. `engine`
        // is the engine's block (word 0: time), `computeBlock` this frame's ComputeBlock. `textures`:
        // the bindless table.
        void Run(nvrhi::ICommandList* commandList, const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs,
            const ComputeFrame& frame, float time, float deltaTime, const SurfaceBlock& engine,
            const SurfaceBlock& computeBlock, nvrhi::IDescriptorTable* textures, Profiler* profiler);
        // Whether any of `runs` runs at `stage` (and so whether that point needs to give it anything).
        [[nodiscard]] static bool AnyAt(const std::vector<ComputeRun>& runs, ComputeStage stage);
        // `count` elements of `elementBytes` each put at the start of the pass's buffer `buffer` before its
        // kernels next run (ray::ComputePass::Write); the last call for a buffer is the one that counts. False,
        // with `error`, if its shader has no such buffer, or it doesn't fit.
        bool Write(uint64_t key, const ShaderHeader& header, const std::string& buffer, const void* data, uint32_t count,
            uint32_t elementBytes, std::string& error);
        // Whether any pass that is on traces the scene: then its objects by instance are wanted (SetObjects).
        [[nodiscard]] static bool AnyTraces(const std::vector<SurfaceShader>& shaders, const std::vector<ComputeRun>& runs);
        // Each instance's object, as the kernels name it (TraceScene), and where the one it hangs under is in
        // the list (UINT32_MAX: nothing): the instances' first, then the ones above them.
        nvrhi::IBuffer* SetObjects(nvrhi::ICommandList* commandList, const std::vector<std::array<uint32_t, 2>>& objects);
        // Reading back (Phase 3, ray::ComputePass::ReadBack), never waited for. Read: `resource` of the pass
        // `key` (its shader `header`) copied after it runs this frame, and the newest copy that has arrived
        // in `out`, good until Prepare; false when there is none yet, or, with `error`, never will be.
        // Submitted: after the frame's command list is; Poll: takes what has arrived, once a frame, before
        // the game's code runs.
        bool Read(uint64_t key, const ShaderHeader& header, const std::string& resource, detail::ComputeReadData& out, std::string& error);
        void Submitted();
        void Poll();
        // The pass's textures and buffers cleared, and its `once` kernels run again, at the next Prepare.
        void Restart(uint64_t key);
        void RestartAll();
        // The most ReadBack copies of one resource.
        static constexpr uint64_t kMostReadBytes = 16ull << 20;
        void TallyMemory(GpuMemoryTally& tally) const;
        [[nodiscard]] size_t PassCount() const { return m_passes.size(); }

    private:
        struct Pass;
        Pass* Find(uint64_t key);
        nvrhi::IBindingSet* FrameSet(Pass& pass, const ComputeFrame& frame);
        void Clear(nvrhi::ICommandList* commandList, Pass& pass);
        void ReadableByAll(nvrhi::ICommandList* commandList, const Pass& pass);
        void CopyForReading(nvrhi::ICommandList* commandList, Pass& pass);
        void MakeStandIns(nvrhi::ICommandList* commandList);
        bool Make(nvrhi::ICommandList* commandList, Pass& pass, const SurfaceShader& shader, int number, uint32_t screenWidth, uint32_t screenHeight);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::IBindingLayout* m_bindlessLayout = nullptr;
        std::shared_ptr<donut::engine::DescriptorTableManager> m_descriptors;
        nvrhi::BufferHandle m_constants;
        nvrhi::SamplerHandle m_materialSampler;
        // What's bound where a stage has nothing of its own (never read: the kernel is told so).
        nvrhi::rt::AccelStructHandle m_noScene;
        nvrhi::BufferHandle m_noInstances, m_noGeometry, m_noObjects;
        nvrhi::TextureHandle m_noPosition, m_noNormal, m_noLight, m_noFinal;
        nvrhi::BufferHandle m_objects;
        std::map<uint64_t, std::map<std::string, std::vector<uint8_t>>> m_writes;   // by pass, by buffer: waiting for its next run
        std::map<uint64_t, std::unique_ptr<Pass>> m_passes;
    };
}
