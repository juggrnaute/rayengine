// RayEngine - the viewer's side of the training-data capture (src/capture/Capture.cpp;
// docs/capture.md): reading a frame's images back from the GPU, adding up the picture for a target,
// and holding one moment still.
// Copyright (c) 2026 RayEngine contributors.

#include "Viewer.h"
#include "capture/CaptureFile.h"
#include "render/LightingPass.h"

#include <donut/core/log.h>
#include <cmath>
#include <cstring>

using namespace donut;
using namespace donut::math;

namespace ray
{
    bool Viewer::ReadTextureBytes(nvrhi::ITexture* texture, const std::string& name, CaptureImage& image)
    {
        if (!texture)
            return false;
        const nvrhi::TextureDesc& source = texture->getDesc();
        const nvrhi::FormatInfo& info = nvrhi::getFormatInfo(source.format);
        if (info.blockSize != 1 || info.bytesPerBlock == 0)
        {
            log::warning("Capture: %s is %s, which can't be read back as texels", name.c_str(), info.name);
            return false;
        }
        nvrhi::TextureDesc desc;
        desc.width = source.width;
        desc.height = source.height;
        desc.format = source.format;
        desc.debugName = "CaptureReadback";
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        nvrhi::StagingTextureHandle staging = GetDevice()->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        if (!staging)
            return false;
        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        const nvrhi::TextureSlice region = nvrhi::TextureSlice().setWidth(desc.width).setHeight(desc.height);
        commandList->copyTexture(staging, region, texture, region);
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        GetDevice()->waitForIdle();
        size_t pitch = 0;
        const auto* pixels = static_cast<const uint8_t*>(
            GetDevice()->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
        if (!pixels)
            return false;
        image.name = name;
        image.width = desc.width;
        image.height = desc.height;
        image.format = info.name;
        image.bytesPerTexel = info.bytesPerBlock;
        const size_t rowBytes = size_t(desc.width) * info.bytesPerBlock;
        image.data.resize(rowBytes * desc.height);
        for (uint32_t y = 0; y < desc.height; ++y)
            std::memcpy(image.data.data() + rowBytes * y, pixels + pitch * y, rowBytes);
        GetDevice()->unmapStagingTexture(staging);
        return true;
    }

    bool Viewer::CaptureFrameImages(CaptureFrame& frame)
    {
        if (!m_lighting)
            return false;
        GetDevice()->waitForIdle();
        const float3 eye = m_camera.Position();
        const float3 forward = m_camera.Forward();
        const float2 jitter = m_lighting->LastJitter();
        const uint2 render = m_lighting->RenderSize(), output = m_lighting->OutputSize();
        frame.time = m_surfaceTime;
        frame.eye[0] = eye.x; frame.eye[1] = eye.y; frame.eye[2] = eye.z;
        frame.forward[0] = forward.x; frame.forward[1] = forward.y; frame.forward[2] = forward.z;
        frame.jitter[0] = jitter.x; frame.jitter[1] = jitter.y;
        frame.renderSize[0] = render.x; frame.renderSize[1] = render.y;
        frame.outputSize[0] = output.x; frame.outputSize[1] = output.y;
        frame.scene = m_openScene;
        frame.images.clear();
        for (const auto& [name, texture] : m_lighting->CaptureImages())
        {
            CaptureImage image;
            if (!ReadTextureBytes(texture, name, image))
                return false;
            frame.images.push_back(std::move(image));
        }
        return true;
    }

    bool Viewer::AddOutputTo(std::vector<double>& sum, uint32_t& width, uint32_t& height)
    {
        CaptureImage image;
        if (!m_lighting || !ReadTextureBytes(m_lighting->GetOutput(), "output", image))
            return false;
        const bool half = image.format == std::string(nvrhi::getFormatInfo(nvrhi::Format::RGBA16_FLOAT).name);
        const bool single = image.format == std::string(nvrhi::getFormatInfo(nvrhi::Format::RGBA32_FLOAT).name);
        if (!half && !single)
        {
            log::warning("Capture: the picture is %s, not 16- or 32-bit float", image.format.c_str());
            return false;
        }
        // (Every half's float, worked out once: a target adds up a thousand frames of millions of them.)
        static const std::vector<float> halves = []
        {
            std::vector<float> table(65536);
            for (uint32_t h = 0; h < 65536; ++h)
                table[h] = CaptureHalfToFloat(uint16_t(h));
            return table;
        }();
        const size_t texels = size_t(image.width) * image.height;
        if (sum.empty())
        {
            sum.assign(texels * 4, 0.0);
            width = image.width;
            height = image.height;
        }
        else if (width != image.width || height != image.height)
            return false;
        for (size_t i = 0; i < texels * 4; ++i)
        {
            float v;
            if (half)
            {
                uint16_t h;
                std::memcpy(&h, image.data.data() + i * 2, 2);
                v = halves[h];
            }
            else
                std::memcpy(&v, image.data.data() + i * 4, 4);
            sum[i] += std::isfinite(v) ? double(v) : 0.0;   // (a broken pixel mustn't poison a thousand frames)
        }
        return true;
    }

    void Viewer::HoldMoment(const float eye[3], const float forward[3], double time)
    {
        m_holdingMoment = true;
        m_surfaceTime = time;
        const float3 at(eye[0] + forward[0], eye[1] + forward[1], eye[2] + forward[2]);
        m_camera.LookAt(float3(eye[0], eye[1], eye[2]), at);
    }
}
