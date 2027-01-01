// RayEngine - the Stats panel's Memory: what the engine has on the graphics card, by what it's for
// (2026-11-04: VRAM around 2.5 GB, "can it show for example, texture and mesh memory usage
// too?"). Each part lists its own (TallyMemory); the textures and meshes are the scene's.
// Copyright (c) 2026 RayEngine contributors.

#include "Viewer.h"
#include "stats/GpuMemoryTally.h"
#include "render/VolumePass.h"
#include "render/ComputePasses.h"
#include "project/AssetMeta.h"

#include <donut/app/DeviceManager.h>
#include <donut/engine/Scene.h>
#include <donut/engine/SceneGraph.h>
#include <donut/engine/TextureCache.h>

using namespace donut;

namespace ray
{
    namespace
    {
        // "Rock.png  BC7 2048 x 2048": what a texture is, and what makes its size.
        std::string TextureLine(const std::string& name, const nvrhi::TextureDesc& desc)
        {
            std::string line = name + "  " + nvrhi::getFormatInfo(desc.format).name + " " + std::to_string(desc.width) + " x " +
                std::to_string(desc.height);
            if (desc.dimension == nvrhi::TextureDimension::Texture3D)
                line += " x " + std::to_string(desc.depth);
            return line;
        }
    }

    void Viewer::TallyMemory()
    {
        using namespace memory;
        std::vector<std::pair<uint32_t, uint32_t>> screens = { { m_stats.width, m_stats.height },
            { m_stats.renderWidth, m_stats.renderHeight } };
        if (nvrhi::ITexture* back = GetDeviceManager()->GetBackBuffer(0))
            screens.emplace_back(back->getDesc().width, back->getDesc().height);
        GpuMemoryTally tally(GetDevice(), screens);

        // The scene's textures, by their file in the project (a compressed copy's own name is a number).
        if (m_TextureCache)
        {
            engine::TextureCache& cache = *m_TextureCache;
            const auto end = cache.end();
            for (auto it = cache.begin(); it != end; ++it)
            {
                const std::shared_ptr<engine::TextureData>& data = it->second;
                if (!data || !data->texture)
                    continue;
                const auto named = m_textureNames.find(it->first.path);
                const std::string name = named != m_textureNames.end() ? named->second : ToUtf8(FromUtf8(it->first.path).filename());
                tally.Add(kTextures, data->texture.Get(), TextureLine(name, data->texture->getDesc()));
            }
        }
        if (m_postDirt && m_postDirt->texture)
            tally.Add(kTextures, m_postDirt->texture.Get(), TextureLine("Lens dirt", m_postDirt->texture->getDesc()));

        // Terrain's own: its layers' weight maps (one per layer after the first), and its tiles' vertices
        // (written again as it is sculpted).
        for (const auto& [owner, gpu] : m_terrainsOnGpu)
            for (const nvrhi::TextureHandle& weights : gpu.weightTextures)
                if (weights)
                    tally.Add(kTerrain, weights.Get(), TextureLine("Layer weight maps", weights->getDesc()));
        tally.Add(kTerrain, m_weightStaging.Get(), "Painting's staging image");
        for (const EditableUpload& editable : m_surfaces.editables)
            tally.Add(kTerrain, editable.vertices.Get(), "Sculptable tiles' vertices");

        // Meshes: each one's vertices and indices (shared by its parts), and its BLAS. A deforming
        // mesh's moving copies are the deform pass's.
        if (m_deform)
            m_deform->TallyMemory(tally);
        if (m_scene && m_scene->GetSceneGraph())
            for (const std::shared_ptr<engine::MeshInfo>& mesh : m_scene->GetSceneGraph()->GetMeshes())
            {
                if (!mesh)
                    continue;
                const std::string name = mesh->name.empty() ? std::string("(unnamed mesh)") : mesh->name;
                if (mesh->buffers)
                {
                    tally.Add(kMeshes, mesh->buffers->indexBuffer.Get(), name);
                    tally.Add(kMeshes, mesh->buffers->vertexBuffer.Get(), name);
                    tally.Add(kMeshes, mesh->buffers->instanceBuffer.Get(), name);
                }
                tally.Add(kRayTracing, mesh->accelStruct.Get(), name);
            }
        m_meshes.TallyMemory(tally);
        if (m_gpuScene)
            m_gpuScene->TallyMemory(tally);
        tally.Add(kScene, m_surfaces.buffer.Get(), "Materials' properties");

        // The renderers and effects. (Water before the fog, which reads the spray's grid.)
        if (m_ocean)
            m_ocean->TallyMemory(tally);
        if (m_foam)
            m_foam->TallyMemory(tally);
        if (m_ripples)
            m_ripples->TallyMemory(tally);
        if (m_shore)
            m_shore->TallyMemory(tally);
        if (m_swash)
            m_swash->TallyMemory(tally);
        if (m_spray)
            m_spray->TallyMemory(tally);
        if (m_caustics)
            m_caustics->TallyMemory(tally);
        if (m_lighting)
            m_lighting->TallyMemory(tally);
        if (m_sky)
            m_sky->TallyMemory(tally);
        if (m_particles)
            m_particles->TallyMemory(tally);
        if (m_post)
            m_post->TallyMemory(tally);
        if (m_computePasses)
            m_computePasses->TallyMemory(tally);
        if (m_volumes)
            m_volumes->TallyMemory(tally);
        if (m_ui)
            m_ui->TallyMemory(tally);
        if (m_pathTrace)
            m_pathTrace->TallyMemory(tally);

        // The window's images, and the editor's.
        for (uint32_t i = 0; i < GetDeviceManager()->GetBackBufferCount(); ++i)
            tally.Add(kRenderer, GetDeviceManager()->GetBackBuffer(i), "The window's images (shown in turn)");
        tally.Add(kRenderer, m_heldFrame.Get(), "The held frame (while the window is busy)");
        tally.Add(kEditor, m_viewportTexture.Get(), "The Scene view's picture");
        tally.Add(kEditor, m_preview.texture.Get(), "The Inspector's texture preview");
        if (m_outline)
            m_outline->TallyMemory(tally);
        if (m_pick)
            m_pick->TallyMemory(tally);
        if (m_surfacePick)
            m_surfacePick->TallyMemory(tally);
        if (m_badValues)
            m_badValues->TallyMemory(tally);
        for (const NoiseMeter* meter : { m_noiseLight.get(), m_noiseIn.get(), m_noiseOut.get() })
            if (meter)
                meter->TallyMemory(tally);

        m_stats.memoryGroups = tally.Sorted();
        m_stats.memoryCounted = tally.Total();
        m_stats.memoryScreen = tally.ScreenTotal();
    }
}
