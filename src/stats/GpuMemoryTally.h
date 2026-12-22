// RayEngine - what the engine has on the graphics card, by what it's for (2026-11-04: "can it
// show for example, texture and mesh memory usage too?"). Each part of the renderer adds its own
// images and buffers (its TallyMemory); the sizes are the graphics API's own for each (what the driver
// sets aside: alignment included), or, without a device (the tests), worked out from the format and
// size. Counted once each however many parts add it. Buffers the CPU reads or writes (uploads,
// readbacks) are in the computer's memory, not the card's, and left out. Not counted: what the driver and NVIDIA's own
// libraries (DLSS) allocate inside themselves: the Stats panel shows the gap against the driver's total.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "stats/MemoryGroups.h"

#include <nvrhi/nvrhi.h>

#include <cstdint>
#include <iterator>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace ray
{
    // A texture's size from its description: every mip of every slice, blocks for compressed formats.
    [[nodiscard]] uint64_t TextureBytes(const nvrhi::TextureDesc& desc);

    // The groups, in the order the panel lists them.
    namespace memory
    {
        inline constexpr const char* kTextures = "Textures";
        inline constexpr const char* kMeshes = "Meshes";
        inline constexpr const char* kRayTracing = "Ray tracing structures";
        inline constexpr const char* kScene = "Scene (instances, materials)";
        inline constexpr const char* kRenderer = "Real-time renderer";
        inline constexpr const char* kDenoiser = "Denoiser";   // DLSS-RR's inputs and output (RayDenoiser's buffers are in its own rows)
        inline constexpr const char* kFog = "Fog and smoke";
        inline constexpr const char* kSky = "Sky and clouds";
        inline constexpr const char* kWater = "Water";
        inline constexpr const char* kTerrain = "Terrain";
        inline constexpr const char* kParticles = "Particles";
        inline constexpr const char* kPost = "Post effects";
        inline constexpr const char* kCompute = "Compute passes";   // the project's own (render/ComputePasses)
        inline constexpr const char* kUi = "UI";   // game UI's quads and pictures (render/UiPass)
        inline constexpr const char* kReference = "Reference path tracer";
        inline constexpr const char* kEditor = "Editor";
    }

    class GpuMemoryTally
    {
    public:
        // `device`: the sizes asked of it (null: worked out from descriptions). `screens`: the sizes an
        // image takes to count as screen-sized (the rendered size and the window's).
        GpuMemoryTally(nvrhi::IDevice* device, std::vector<std::pair<uint32_t, uint32_t>> screens);

        void Add(const char* group, nvrhi::ITexture* texture, const std::string& name = "");
        void Add(const char* group, nvrhi::IBuffer* buffer, const std::string& name = "");
        void Add(const char* group, nvrhi::rt::IAccelStruct* accelStruct, const std::string& name);
        void AddBytes(const char* group, const std::string& name, uint64_t bytes);
        // Handles, and arrays, std::arrays and vectors of them, by their own names (TallyMemory's lists).
        void Add(const char* group, const nvrhi::TextureHandle& texture) { Add(group, texture.Get()); }
        void Add(const char* group, const nvrhi::BufferHandle& buffer) { Add(group, buffer.Get()); }
        void Add(const char* group, const nvrhi::rt::AccelStructHandle& accelStruct)
        {
            Add(group, accelStruct.Get(), accelStruct ? accelStruct->getDesc().debugName : std::string());
        }
        template <class Handles>
        auto Add(const char* group, const Handles& handles) -> decltype(std::begin(handles), void())
        {
            for (const auto& handle : handles)
                Add(group, handle);
        }
        template <class... Handles>
        void AddAll(const char* group, const Handles&... handles)
        {
            (Add(group, handles), ...);
        }

        using Item = MemoryItem;
        using Group = MemoryGroup;
        // The groups with something in them, in memory::'s order, then any other; items biggest first.
        [[nodiscard]] std::vector<Group> Sorted() const;
        [[nodiscard]] uint64_t Total() const { return m_total; }
        [[nodiscard]] uint64_t ScreenTotal() const { return m_screen; }

        // Whether a `width` x `height` image counts as screen-sized: the rendered or the window's size,
        // or half of either (rounded up).
        [[nodiscard]] bool IsScreenSized(uint32_t width, uint32_t height) const;

    private:
        void Record(const char* group, const std::string& name, uint64_t bytes, bool screen);
        nvrhi::IDevice* m_device;
        std::vector<std::pair<uint32_t, uint32_t>> m_screens;
        std::unordered_set<const void*> m_seen;
        std::map<std::string, Group> m_groups;
        uint64_t m_total = 0;
        uint64_t m_screen = 0;
    };
}
