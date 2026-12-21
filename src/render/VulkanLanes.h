// RayEngine - compute shaders that need 32 lanes a subgroup, on Vulkan. DirectX's say so themselves ([WaveSize(32)]); in
// SPIR-V a shader can't, so the program asks as it makes the pipeline (Vulkan 1.3's subgroupSizeControl). NVIDIA's cards always
// run 32; AMD's run 64 unless asked, and can do both. NVRHI has no way to ask, so it is added as NVRHI hands the pipeline to
// Vulkan, as the opacity micromaps' declarations are (render/VulkanMicromaps).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

namespace nvrhi { class IDevice; }

namespace ray
{
    // While one of these is alive, every compute pipeline this thread makes is asked for with 32 lanes, full subgroups.
    // Nothing on DirectX 12, or on a device whose subgroups are 32 lanes already: those pipelines are made as before.
    class Vulkan32Lanes
    {
    public:
        explicit Vulkan32Lanes(nvrhi::IDevice* device);
        ~Vulkan32Lanes();
        Vulkan32Lanes(const Vulkan32Lanes&) = delete;
        Vulkan32Lanes& operator=(const Vulkan32Lanes&) = delete;

        // False if they need asking for and can't be: the pipelines would run with the wrong number of lanes.
        [[nodiscard]] bool Ok() const { return m_ok; }

    private:
        bool m_asks = false;
        bool m_ok = true;
    };
}
