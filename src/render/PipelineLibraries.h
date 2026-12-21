// RayEngine - a ray tracing pipeline's compiled shaders, whole or apart (per-shader compiling,
// render/ShaderBuild.h): the engine's own build compiles a pipeline into one library; a project's
// compile into a base library (`<Pass>Base.bin`: ray generation, miss and the like) and one library
// per surface shader (`<Pass>Hit<i>.bin`: its closest-hit and any-hit shaders), so a save compiles
// only the saved shader's. The entry points have the same names either way.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/engine/ShaderFactory.h>
#include <nvrhi/nvrhi.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct PipelineLibraries
    {
        nvrhi::ShaderLibraryHandle base;              // the whole library, or the base
        std::vector<nvrhi::ShaderLibraryHandle> hits; // apart: shader i's
        nvrhi::ShaderLibraryHandle reordered;         // Vulkan, where rays can be regrouped: the ray generation shader that does (else null)

        // `path`: the pass's file without ".hlsl" ("rayengine/lighting/GBufferDxr"). False if a file
        // is missing (the factory says which).
        bool Load(donut::engine::ShaderFactory& factory, const std::string& path, uint32_t surfaceShaders, bool apart)
        {
            hits.clear();
            reordered = nullptr;
            base = factory.CreateShaderLibrary((path + (apart ? "Base.hlsl" : ".hlsl")).c_str(), nullptr);
            if (!base)
                return false;
            if (apart)
                for (uint32_t i = 0; i < surfaceShaders; ++i)
                {
                    hits.push_back(factory.CreateShaderLibrary((path + "Hit" + std::to_string(i) + ".hlsl").c_str(), nullptr));
                    if (!hits.back())
                        return false;
                }
            return true;
        }

        // An entry point of the pipeline's own (ray generation, miss, a shared any-hit).
        [[nodiscard]] nvrhi::ShaderHandle Shader(const char* name, nvrhi::ShaderType type) const
        {
            return base ? base->getShader(name, type) : nullptr;
        }

        // Surface shader `i`'s entry point `prefix<i>` ("ClosestHit3").
        [[nodiscard]] nvrhi::ShaderHandle Hit(uint32_t i, const char* prefix, nvrhi::ShaderType type) const
        {
            const std::string name = prefix + std::to_string(i);
            const nvrhi::ShaderLibraryHandle& library = hits.empty() ? base : (i < hits.size() ? hits[i] : nvrhi::ShaderLibraryHandle());
            return library ? library->getShader(name.c_str(), type) : nullptr;
        }
    };

    // A ray tracing pipeline made ahead (Viewer: on a background thread after a compile, so the
    // editor keeps drawing while the driver builds it), with what it was made for; a pass takes it
    // instead of making one when those match.
    struct PreparedPipeline
    {
        nvrhi::rt::PipelineHandle pipeline;
        PipelineLibraries libraries;
        uint32_t surfaceShaders = 0;
        bool apart = false;
        uint32_t extras = 0;    // the camera's pass: the measurements' entry points it holds (LightingPass::kCamera...)
        double seconds = 0.0;   // how long the driver took
        [[nodiscard]] bool Matches(uint32_t shaders, bool apartToo, uint32_t extrasToo = 0) const
        {
            return pipeline && surfaceShaders == shaders && apart == apartToo && extras == extrasToo;
        }
    };
}
