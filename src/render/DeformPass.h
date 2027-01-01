// RayEngine - the deform pass (Deform D2, docs/plans/deform.md): every frame, each deforming
// mesh's vertices moved by its shader's `Deform` (shaders/deform/Deform.hlsl), then all their
// BLASes refitted in one batch (no barriers between independent refits: 20 to 34 times cheaper
// than one by one, docs/research/deform.md). Runs before the GPU scene builds its TLAS.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "stats/Profiler.h"
#include "deform/DeformParameters.h"
#include "deform/SkinParameters.h"
#include "SceneTypes.h"
#include "render/Zeroed.h"

#include <nvrhi/nvrhi.h>
#include <functional>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class DeformPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `bindlessLayout`: the scene's textures (a simulated water's waves are read from them: Ocean.hlsli).
        DeformPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout);

        // Loads the shader (again, after a project's shaders are compiled). False if it can't.
        bool CreatePipeline();
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr || m_skinPipeline != nullptr; }

        // One deforming mesh (a copy, from D3 on).
        struct Job
        {
            nvrhi::BufferHandle vertices;           // written (what rays see)
            nvrhi::BufferHandle rest;               // read
            nvrhi::rt::AccelStructHandle blas;      // refitted after
            nvrhi::rt::AccelStructDesc blasDesc;    // as it was built (AllowUpdate)
            shader::DeformConstants constants = Zeroed<shader::DeformConstants>();   // (Per Instance: the transform and phase filled in each frame)
            // Each deforming material's own parts, one dispatch each (its shader, block and mask in
            // `constants` for that dispatch).
            struct Pass
            {
                uint32_t shader = 0;
                uint32_t materialBlock = 0;
                uint32_t maskOffset = DEFORM_NO_OFFSET;
            };
            std::vector<Pass> passes;
            uint32_t mesh = UINT32_MAX;             // this copy's mesh (MeshTable index)
            bool perInstance = false;               // Deform D5: moved only when an instance uses it, where it stands
            // Animation A2: a skinned mesh's copy, moved by its instance's pose (no passes; always
            // per instance). The vertex layout's offsets are those in `constants`.
            bool skinned = false;
            uint32_t skinOffset = 0;                // in `rest`: bones and weights (SkinConstants::skinOffset)
            std::vector<donut::math::affine3> inverseBind;
            uint32_t shapeOffset = DEFORM_NO_OFFSET;    // in `rest`: its blend shapes (SkinConstants::shapeOffset)
            std::vector<float> shapeScales;             // each shape's size (BlendShape::scale)
            uint32_t shapePoints = 0;
        };
        // Per Instance copies' owners (Deform D5), from the GPU scene: `instanceOfMesh[m]` is the
        // instance (an index into `instances`) that alone uses mesh m, or UINT32_MAX; `phaseOfMesh[m]`
        // its phase.
        struct Owners
        {
            const std::vector<shader::GpuInstance>* instances = nullptr;
            const std::vector<uint32_t>* instanceOfMesh = nullptr;
            const std::vector<float>* phaseOfMesh = nullptr;
            const std::vector<uint8_t>* meshUsed = nullptr;   // by mesh: 1 if an instance draws it (null: all run)
            // Animation A2: an instance's pose (each bone's place in the mesh's space) and its
            // version (which changes whenever the pose does); null: none (the rest pose).
            std::function<const std::vector<donut::math::affine3>*(uint32_t instance, uint64_t& version)> poseOf;
            // An instance's blend shapes' weights and their version, the same way; null: all 0.
            std::function<const std::vector<float>*(uint32_t instance, uint64_t& version)> shapesOf;
        };
        // The meshes to deform (when the scene's meshes are uploaded again).
        void SetJobs(std::vector<Job> jobs);
        [[nodiscard]] size_t JobCount() const { return m_jobs.size(); }
        [[nodiscard]] size_t VertexCount() const;
        // The jobs that ran last frame (copies no instance draws are skipped; skinned ones whose pose
        // held still too).
        [[nodiscard]] size_t ActiveJobCount() const { return m_active + m_skinnedActive; }
        [[nodiscard]] size_t ActiveVertexCount() const { return m_activeVertices; }
        // Animation A2: skinned copies (in the jobs), those skinned last frame and their vertices.
        [[nodiscard]] size_t SkinnedJobCount() const;
        [[nodiscard]] size_t SkinnedActiveCount() const { return m_skinnedActive; }
        [[nodiscard]] size_t SkinnedActiveVertices() const { return m_skinnedVertices; }

        // Moves every job's vertices and refits their BLASes. `surfaceProperties`: the materials'
        // and engine's blocks (time, wind). Per Instance jobs are placed by `owners`; a copy no
        // instance draws (`owners.meshUsed`) isn't moved or refitted.
        void Run(nvrhi::ICommandList* commandList, nvrhi::IBuffer* surfaceProperties, const Owners& owners, Profiler* profiler);
        // The bindless table the shaders' textures are read from (set once the scene's exists).
        void SetTextures(nvrhi::IDescriptorTable* textures) { m_textures = textures; }
        // A measurement (View > Debug > Measurements > Freeze Wind): the Deform functions' time held at
        // `seconds` (swaying meshes still, in that pose); a negative value lets it run.
        void SetFrozenTime(float seconds) { m_frozenTime = seconds; }
        // Each shared copy bent and refitted every other frame, half of them each frame
        // (DeformHoldsThisFrame): on by default (2026-11-22: 0.8 ms back on a 500,000-triangle
        // forest, "I cant tell the difference"); off: View > Debug > Measurements > Bend Swaying Copies
        // Every Frame.
        void SetInTurn(bool on) { m_inTurn = on; }
        // The copies held (not bent) last frame.
        [[nodiscard]] size_t HeldJobCount() const { return m_held; }

    private:
        // Animation A2: the skinned jobs, posed by `owners.poseOf`: a pose that hasn't changed since
        // the last frame is skinned once more (so last frame's place catches up and motion stops),
        // then not again until it changes.
        void RunSkinning(nvrhi::ICommandList* commandList, const Owners& owners, Profiler* profiler);
        struct SkinState
        {
            uint64_t pose = 0;          // the pose version last skinned (0: the rest pose)
            uint64_t shapes = 0;        // the blend shapes' version last skinned (0: all 0)
            bool settled = true;        // skinned twice with it: the vertices and last frame's place agree
            uint32_t runs = 0;          // how often it was skinned (its BLAS built afresh now and then)
        };
        std::vector<SkinState> m_skinState;     // by job
        nvrhi::BindingLayoutHandle m_skinLayout;
        nvrhi::ComputePipelineHandle m_skinPipeline;
        std::vector<nvrhi::BindingSetHandle> m_skinSets;   // by job (null for the others)
        nvrhi::BufferHandle m_palette;
        std::vector<donut::math::float4> m_paletteRows;
        size_t m_skinnedActive = 0;
        size_t m_skinnedVertices = 0;
        // When each job last ran (`m_runs` counts Run's frames; 0: not since SetJobs): a job that ran
        // the frame before takes last frame's place from its own buffer (Deform.hlsl, previousValid).
        std::vector<uint64_t> m_ranAt;
        std::vector<uint64_t> m_bentAt;        // when each was last bent (not only held)
        std::vector<size_t> m_refit;           // this frame's bent jobs, refitted after
        bool m_inTurn = true;
        size_t m_held = 0;
        uint64_t m_runs = 0;
        float m_frozenTime = -1.f;
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_pipeline;
        std::vector<Job> m_jobs;
        std::vector<nvrhi::BindingSetHandle> m_sets;
        nvrhi::IBuffer* m_setsFor = nullptr;   // the property buffer the sets were made with
        std::vector<size_t> m_run;             // this frame's jobs
        size_t m_active = 0;
        size_t m_activeVertices = 0;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::DescriptorTableHandle m_textures;
        nvrhi::SamplerHandle m_sampler;   // (s0: the shaders' textures, repeating)
    };
}
