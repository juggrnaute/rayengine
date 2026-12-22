// RayEngine - what the engine has on the graphics card, by what it's for.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/GpuMemoryTally.h"

#include <algorithm>

namespace ray
{
    uint64_t TextureBytes(const nvrhi::TextureDesc& desc)
    {
        const nvrhi::FormatInfo& info = nvrhi::getFormatInfo(desc.format);
        const uint32_t block = std::max<uint32_t>(info.blockSize, 1u);
        const uint32_t bytesPerBlock = std::max<uint32_t>(info.bytesPerBlock, 1u);
        const bool volume = desc.dimension == nvrhi::TextureDimension::Texture3D;
        const uint32_t slices = volume ? 1u : std::max<uint32_t>(desc.arraySize, 1u);
        uint64_t bytes = 0;
        for (uint32_t mip = 0; mip < std::max<uint32_t>(desc.mipLevels, 1u); ++mip)
        {
            const uint32_t w = std::max<uint32_t>(desc.width >> mip, 1u);
            const uint32_t h = std::max<uint32_t>(desc.height >> mip, 1u);
            const uint32_t d = volume ? std::max<uint32_t>(desc.depth >> mip, 1u) : 1u;
            const uint64_t blocks = uint64_t((w + block - 1) / block) * uint64_t((h + block - 1) / block) * d;
            bytes += blocks * bytesPerBlock;
        }
        return bytes * slices * std::max<uint32_t>(desc.sampleCount, 1u);
    }

    GpuMemoryTally::GpuMemoryTally(nvrhi::IDevice* device, std::vector<std::pair<uint32_t, uint32_t>> screens)
        : m_device(device), m_screens(std::move(screens))
    {
    }

    bool GpuMemoryTally::IsScreenSized(uint32_t width, uint32_t height) const
    {
        for (const auto& [w, h] : m_screens)
            if (w > 1 && h > 1 && ((width == w && height == h) || (width == (w + 1) / 2 && height == (h + 1) / 2)))
                return true;
        return false;
    }

    void GpuMemoryTally::Record(const char* group, const std::string& name, uint64_t bytes, bool screen)
    {
        if (bytes == 0)
            return;
        Group& g = m_groups[group];
        g.name = group;
        g.bytes += bytes;
        if (screen)
            g.screenBytes += bytes;
        g.items.push_back({ name.empty() ? std::string("(unnamed)") : name, bytes, screen });
        m_total += bytes;
        if (screen)
            m_screen += bytes;
    }

    void GpuMemoryTally::Add(const char* group, nvrhi::ITexture* texture, const std::string& name)
    {
        if (!texture || !m_seen.insert(texture).second)
            return;
        const nvrhi::TextureDesc& desc = texture->getDesc();
        if (desc.isVirtual)
            return;
        uint64_t bytes = 0;
        if (m_device)
            bytes = m_device->getTextureMemoryRequirements(texture).size;
        if (bytes == 0 || bytes == UINT64_MAX)   // (a texture the API made, a window's, may not say)
            bytes = TextureBytes(desc);
        Record(group, name.empty() ? desc.debugName : name, bytes, IsScreenSized(desc.width, desc.height));
    }

    void GpuMemoryTally::Add(const char* group, nvrhi::IBuffer* buffer, const std::string& name)
    {
        if (!buffer || !m_seen.insert(buffer).second)
            return;
        const nvrhi::BufferDesc& desc = buffer->getDesc();
        if (desc.cpuAccess != nvrhi::CpuAccessMode::None || desc.isVirtual || desc.isVolatile)   // (volatile: in the upload ring)
            return;
        uint64_t bytes = 0;
        if (m_device)
            bytes = m_device->getBufferMemoryRequirements(buffer).size;
        if (bytes == 0 || bytes == UINT64_MAX)
            bytes = desc.byteSize;
        Record(group, name.empty() ? desc.debugName : name, bytes, false);
    }

    void GpuMemoryTally::Add(const char* group, nvrhi::rt::IAccelStruct* accelStruct, const std::string& name)
    {
        if (!accelStruct || !m_device || !m_seen.insert(accelStruct).second)
            return;
        const uint64_t bytes = m_device->getAccelStructMemoryRequirements(accelStruct).size;
        if (bytes != UINT64_MAX)
            Record(group, name, bytes, false);
    }

    void GpuMemoryTally::AddBytes(const char* group, const std::string& name, uint64_t bytes)
    {
        if (bytes > 0)
            Record(group, name, bytes, false);
    }

    std::vector<GpuMemoryTally::Group> GpuMemoryTally::Sorted() const
    {
        static const char* const order[] = { memory::kTextures, memory::kMeshes, memory::kRayTracing, memory::kScene, memory::kRenderer,
            memory::kDenoiser, memory::kFog, memory::kSky, memory::kWater, memory::kTerrain, memory::kParticles, memory::kPost, memory::kCompute, memory::kUi,
            memory::kReference, memory::kEditor };
        std::vector<Group> groups;
        auto take = [&](const Group& group) {
            if (group.bytes == 0)
                return;
            Group sorted = group;
            // Items of one name (a mesh's many parts, a pass's images in turn) as one line, then biggest first.
            std::map<std::string, Item> merged;
            for (const Item& item : group.items)
            {
                Item& m = merged[item.name];
                m.name = item.name;
                m.bytes += item.bytes;
                m.screen = m.screen || item.screen;
            }
            sorted.items.clear();
            for (auto& [name, item] : merged)
                sorted.items.push_back(item);
            std::sort(sorted.items.begin(), sorted.items.end(), [](const Item& a, const Item& b) {
                return a.bytes != b.bytes ? a.bytes > b.bytes : a.name < b.name;
            });
            groups.push_back(std::move(sorted));
        };
        for (const char* name : order)
            if (auto it = m_groups.find(name); it != m_groups.end())
                take(it->second);
        for (const auto& [name, group] : m_groups)
            if (std::find_if(std::begin(order), std::end(order), [&](const char* o) { return name == o; }) == std::end(order))
                take(group);
        return groups;
    }
}
