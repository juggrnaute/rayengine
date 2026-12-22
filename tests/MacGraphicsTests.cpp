// RayEngine - the Mac's graphics layer (src/render/mac), on NRI's stand-in device: no GPU is used.
// Whether pictures come out right takes a GPU: tools/nritrial.
// Copyright (c) 2026 RayEngine contributors.

#include "render/mac/MetalFx.h"
#include "render/mac/NriBackend.h"
#include "render/mac/NriTranslate.h"
#include "render/mac/WindowSize.h"

#include <doctest/doctest.h>
#include <nvrhi/validation.h>

#include <string>
#include <vector>

using namespace ray::mac;

namespace
{
struct Messages final : nvrhi::IMessageCallback
{
    std::vector<std::string> problems;
    void message(nvrhi::MessageSeverity severity, const char* text) override
    {
        if (severity != nvrhi::MessageSeverity::Info)
            problems.push_back(text);
    }
};
}

TEST_CASE("Mac graphics: 24-bit depth, which Apple's GPUs don't have, becomes 32-bit")
{
    CHECK(ToNri(nvrhi::Format::D24S8) == nri::Format::D32_SFLOAT_S8_UINT);
}

TEST_CASE("Mac graphics: a depth-stencil texture is read one part at a time")
{
    using F = nvrhi::Format;
    CHECK(PlanesOf(F::D24S8, F::UNKNOWN) == nri::PlaneBits::DEPTH);
    CHECK(PlanesOf(F::D24S8, F::X24G8_UINT) == nri::PlaneBits::STENCIL);
    CHECK(PlanesOf(F::D32S8, F::X32G8_UINT) == nri::PlaneBits::STENCIL);
    CHECK(PlanesOf(F::D32, F::UNKNOWN) == nri::PlaneBits::ALL);
    CHECK(PlanesOf(F::RGBA8_UNORM, F::UNKNOWN) == nri::PlaneBits::ALL);
}

TEST_CASE("Mac graphics: cube textures are read as cubes and written as arrays")
{
    using D = nvrhi::TextureDimension;
    CHECK(ViewOf(D::Texture2D, false) == nri::TextureView::TEXTURE);
    CHECK(ViewOf(D::Texture3D, true) == nri::TextureView::STORAGE_TEXTURE);
    CHECK(ViewOf(D::Texture2DArray, false) == nri::TextureView::TEXTURE_ARRAY);
    CHECK(ViewOf(D::TextureCube, false) == nri::TextureView::TEXTURE_CUBE);
    CHECK(ViewOf(D::TextureCubeArray, false) == nri::TextureView::TEXTURE_CUBE_ARRAY);
    CHECK(ViewOf(D::TextureCubeArray, true) == nri::TextureView::STORAGE_TEXTURE_ARRAY);
}

TEST_CASE("Mac graphics: the interface's blending")
{
    nvrhi::BlendState::RenderTarget target;
    target.setBlendEnable(true).setSrcBlend(nvrhi::BlendFactor::SrcAlpha).setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
        .setSrcBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha).setDestBlendAlpha(nvrhi::BlendFactor::Zero);
    const nri::ColorAttachmentDesc blend = ToNri(target, nvrhi::Format::RGBA8_UNORM);
    CHECK(blend.blendEnabled);
    CHECK(blend.colorWriteMask == nri::ColorWriteBits::RGBA);
    CHECK(blend.colorBlend.srcFactor == nri::BlendFactor::SRC_ALPHA);
    CHECK(blend.colorBlend.dstFactor == nri::BlendFactor::ONE_MINUS_SRC_ALPHA);
    CHECK(blend.alphaBlend.srcFactor == nri::BlendFactor::ONE_MINUS_SRC_ALPHA);
    CHECK(blend.alphaBlend.dstFactor == nri::BlendFactor::ZERO);
    CHECK(blend.colorBlend.op == nri::BlendOp::ADD);
}

TEST_CASE("Mac window: the mouse is in the picture's pixels, two to a point on a Retina screen")
{
    CHECK(ToPixels(100.5, 1280, 2560) == doctest::Approx(201));
    CHECK(ToPixels(100.5, 1280, 1280) == doctest::Approx(100.5));
    CHECK(ToPixels(7, 0, 0) == doctest::Approx(7)); // (minimized)
    CHECK(ToPoints(201, 1280, 2560) == doctest::Approx(100.5));
    CHECK(ToPoints(7, 0, 0) == doctest::Approx(7));
}

TEST_CASE("Mac window: its pictures store blue first, as macOS's windows do")
{
    CHECK(WindowFormat(nvrhi::Format::RGBA8_UNORM) == nvrhi::Format::BGRA8_UNORM);
    CHECK(WindowFormat(nvrhi::Format::SRGBA8_UNORM) == nvrhi::Format::SBGRA8_UNORM);
    CHECK(WindowFormat(nvrhi::Format::BGRA8_UNORM) == nvrhi::Format::BGRA8_UNORM);
}

TEST_CASE("Mac graphics: textures of each kind are made, cleared and copied without a complaint")
{
    Messages messages;
    {
        nvrhi::DeviceHandle inner = CreateNriDevice(Gpu::None, &messages);
        REQUIRE(inner);
        nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(inner);
        auto texture = [&](nvrhi::TextureDimension dimension, nvrhi::Format format, uint32_t slices, bool target) {
            nvrhi::TextureDesc desc;
            desc.setDimension(dimension).setWidth(16).setHeight(16).setArraySize(slices).setFormat(format).setIsRenderTarget(target)
                .setIsTypeless(target).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
            nvrhi::TextureHandle made = device->createTexture(desc);
            CHECK(made);
            return made;
        };
        using D = nvrhi::TextureDimension;
        using F = nvrhi::Format;
        nvrhi::TextureHandle plain = texture(D::Texture2D, F::RGBA8_UNORM, 1, true);
        nvrhi::TextureHandle other = texture(D::Texture2D, F::RGBA8_UNORM, 1, true);
        nvrhi::TextureHandle cubes = texture(D::TextureCubeArray, F::RGBA8_UNORM, 6, true);
        nvrhi::TextureHandle volume = texture(D::Texture3D, F::RGBA8_UNORM, 1, false);
        nvrhi::TextureHandle depth = texture(D::Texture2DArray, F::D24S8, 2, true);

        nvrhi::CommandListHandle commands = device->createCommandList();
        nvrhi::EventQueryHandle done = device->createEventQuery();
        for (int frame = 0; frame < 4; frame++) // opened again and again, waiting only at the end
        {
            commands->open();
            commands->clearTextureFloat(cubes, nvrhi::AllSubresources, nvrhi::Color(1.0f));
            commands->clearDepthStencilTexture(depth, nvrhi::AllSubresources, true, 0.0f, true, 0);
            commands->clearDepthStencilTexture(depth, nvrhi::AllSubresources, false, 0.0f, true, 1);
            const uint32_t pixels[16 * 16] = {};
            commands->writeTexture(volume, 0, 0, pixels, 16 * 4, sizeof(pixels));
            commands->copyTexture(plain, nvrhi::TextureSlice(), other, nvrhi::TextureSlice());
            commands->close();
            device->executeCommandList(commands);
        }
        device->setEventQuery(done, nvrhi::CommandQueue::Graphics);
        device->waitEventQuery(done);
        CHECK(device->pollEventQuery(done));
        CHECK(device->waitForIdle());
    }
    for (const std::string& problem : messages.problems)
        MESSAGE(problem);
    CHECK(messages.problems.empty());
}

TEST_CASE("Mac graphics: clears, GPU timers and reading back, without a complaint")
{
    Messages messages;
    {
        nvrhi::DeviceHandle inner = CreateNriDevice(Gpu::None, &messages);
        REQUIRE(inner);
        nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(inner);

        nvrhi::TextureDesc cells;
        cells.setDimension(nvrhi::TextureDimension::Texture3D).setWidth(8).setHeight(8).setDepth(8).setFormat(nvrhi::Format::R32_UINT)
            .setIsUAV(true).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
        nvrhi::TextureHandle grid = device->createTexture(cells);
        nvrhi::TextureHandle sky = device->createTexture(nvrhi::TextureDesc().setWidth(16).setHeight(16).setMipLevels(3)
            .setFormat(nvrhi::Format::RGBA16_FLOAT).setIsUAV(true).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
        nvrhi::BufferDesc counts;
        counts.setByteSize(256).setCanHaveRawViews(true).setCanHaveUAVs(true).enableAutomaticStateTracking(nvrhi::ResourceStates::UnorderedAccess);
        nvrhi::BufferHandle counters = device->createBuffer(counts);
        nvrhi::BufferDesc back;
        back.setByteSize(256).setCpuAccess(nvrhi::CpuAccessMode::Read);
        nvrhi::BufferHandle readback = device->createBuffer(back);
        REQUIRE((grid && sky && counters && readback));

        std::vector<nvrhi::TimerQueryHandle> timers;
        for (int i = 0; i < 300; i++) // more than one block of them
            timers.push_back(device->createTimerQuery());
        CHECK_FALSE(device->pollTimerQuery(timers[0]));

        nvrhi::CommandListHandle commands = device->createCommandList();
        commands->open();
        for (nvrhi::ITimerQuery* timer : timers)
            commands->beginTimerQuery(timer);
        commands->clearTextureUInt(grid, nvrhi::AllSubresources, 0);
        commands->clearTextureFloat(sky, nvrhi::AllSubresources, nvrhi::Color(0.0f));
        commands->clearBufferUInt(counters, 0);
        commands->clearBufferUInt(counters, 7);
        commands->copyBuffer(readback, 0, counters, 0, 256);
        for (nvrhi::ITimerQuery* timer : timers)
            commands->endTimerQuery(timer);
        commands->close();
        CHECK_FALSE(device->pollTimerQuery(timers[0])); // not sent yet
        device->executeCommandList(commands);
        CHECK(device->pollTimerQuery(timers[0]));
        CHECK(device->pollTimerQuery(timers[299]));
        device->mapBuffer(readback, nvrhi::CpuAccessMode::Read);
        device->unmapBuffer(readback);
        device->resetTimerQuery(timers[0]);
        CHECK_FALSE(device->pollTimerQuery(timers[0]));
        CHECK(device->waitForIdle());
    }
    for (const std::string& problem : messages.problems)
        MESSAGE(problem);
    CHECK(messages.problems.empty());
}

TEST_CASE("Mac denoiser: MetalFX is built in, whatever the plugins folder holds")
{
    ray::StartDenoiserPlugin("/no/such/folder", nvrhi::GraphicsAPI::D3D12, false, false, 0);
    ray::DenoiserPlugin* denoiser = ray::LoadedDenoiserPlugin();
    REQUIRE(denoiser);
    CHECK(denoiser->BuiltIn());
    CHECK(denoiser->Name() == "MetalFX");
    CHECK(denoiser->Notice().empty());    // nothing owed in a game's credits
    CHECK(denoiser->Downloads().empty()); // nothing to install
    CHECK_FALSE(denoiser->NeedsInstall());
    CHECK_FALSE(denoiser->Available());
    CHECK(denoiser->RenderSize(ray::QualityResolution::Performance, 1920, 1080).x == 960);

    Messages messages;
    {
        nvrhi::DeviceHandle device = CreateNriDevice(Gpu::None, &messages);
        REQUIRE(device);
        denoiser->AfterDevice(device); // the stand-in has no Metal device behind it
        CHECK_FALSE(denoiser->Available());
        CHECK(denoiser->Status().find("can't run") != std::string::npos);
        nvrhi::CommandListHandle commands = device->createCommandList();
        commands->open();
        CHECK_FALSE(RecordClassic(commands, [](void*) { FAIL("there is nothing to record into"); }));
        commands->close();
    }
    ray::StopDenoiserPlugin();
    CHECK(ray::LoadedDenoiserPlugin() == nullptr);
}

// On the real Metal device, which makes and records everything, but the GPU is sent nothing.
TEST_CASE("Mac denoiser: MetalFX records into the middle of a frame, at any size, without a complaint")
{
    Messages messages;
    {
        nvrhi::DeviceHandle inner = CreateNriDevice(Gpu::MetalUnsent, &messages);
        std::unique_ptr<ray::DenoiserPlugin> denoiser = MakeMetalFx();
        if (inner)
            denoiser->AfterDevice(inner);
        if (!inner || !denoiser->Available())
        {
            MESSAGE("not run: " << denoiser->Status());
            return;
        }
        nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(inner);
        auto image = [&](nvrhi::Format format, uint32_t width, uint32_t height) {
            return device->createTexture(nvrhi::TextureDesc().setWidth(width).setHeight(height).setFormat(format).setIsUAV(true)
                .enableAutomaticStateTracking(nvrhi::ResourceStates::UnorderedAccess));
        };
        nvrhi::TimerQueryHandle around = device->createTimerQuery();
        nvrhi::CommandListHandle commands = device->createCommandList();
        for (uint32_t frame = 0; frame < 4; frame++)
        {
            using F = nvrhi::Format;
            const uint32_t width = frame < 2 ? 640 : 320, height = frame < 2 ? 360 : 180; // Native, then Performance
            std::vector<nvrhi::TextureHandle> all;
            auto one = [&](F format) { all.push_back(image(format, width, height)); return all.back().Get(); };
            ray::DenoiserPlugin::Images images;
            images.color = one(F::RGBA16_FLOAT);
            images.diffuseAlbedo = one(F::RGBA8_UNORM);
            images.specularAlbedo = one(F::RGBA8_UNORM);
            images.normalRoughness = one(F::RGBA16_FLOAT);
            images.depth = one(F::R32_FLOAT);
            images.specularHitDistance = one(F::R16_FLOAT);
            images.motionVectors = one(F::RG16_FLOAT);
            images.fogLayer = frame == 3 ? nullptr : one(F::RGBA16_FLOAT);
            nvrhi::TextureHandle output = device->createTexture(nvrhi::TextureDesc().setWidth(640).setHeight(360).setFormat(F::RGBA16_FLOAT)
                .setIsUAV(true).setIsRenderTarget(true).enableAutomaticStateTracking(nvrhi::ResourceStates::UnorderedAccess));
            images.output = output;
            commands->open();
            commands->beginTimerQuery(around);
            commands->clearTextureFloat(images.color, nvrhi::AllSubresources, nvrhi::Color(0.5f));
            CHECK(denoiser->Denoise(commands, images, {}, {}, { 0.25f, -0.25f }, frame == 0, frame));
            commands->clearTextureFloat(images.output, nvrhi::AllSubresources, nvrhi::Color(0.0f)); // the frame goes on after it
            commands->endTimerQuery(around);
            commands->close();
            device->executeCommandList(commands);
        }
        CHECK(denoiser->Status() == "MetalFX: running");
        CHECK(device->waitForIdle());
    }
    for (const std::string& problem : messages.problems)
        MESSAGE(problem);
    CHECK(messages.problems.empty());
}
