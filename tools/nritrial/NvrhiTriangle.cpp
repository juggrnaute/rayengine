// The same triangle as Offscreen.cpp, but asked for through NVRHI, the layer RayEngine draws with, running on
// NRI (src/render/mac). Drawn to a texture, copied back and written as a .bmp: no window, like the others.
// NVRHI's own validation checks the calls on the way in, NRI's checks ours on the way out
// (on the GPU run only: NRI turns its checks off for the do-nothing device).

#include "Common.h"
#include "TrialMessages.h"
#include "render/mac/NriBackend.h"

#include <nvrhi/validation.h>

using namespace trial;
using ray::mac::CreateNriDevice;
using ray::mac::Gpu;

namespace
{
nvrhi::ShaderHandle LoadShader(nvrhi::IDevice* device, const std::string& path, nvrhi::ShaderType type, const char* entry)
{
    const std::vector<char> code = ReadFile(path);
    return device->createShader(nvrhi::ShaderDesc().setShaderType(type).setEntryName(entry).setDebugName(entry), code.data(), code.size());
}

int Draw(Gpu gpu, Messages& messages, const std::string& shaderFolder, const char* output)
{
    nvrhi::DeviceHandle nriDevice = CreateNriDevice(gpu, &messages);
    if (!nriDevice)
        return Fail("create the device");
    nvrhi::DeviceHandle device = nvrhi::validation::createValidationLayer(nriDevice);

    nvrhi::ShaderHandle vertex = LoadShader(device, shaderFolder + "/Triangle.vs.dxil", nvrhi::ShaderType::Vertex, "MainVs");
    nvrhi::ShaderHandle pixel = LoadShader(device, shaderFolder + "/Triangle.fs.dxil", nvrhi::ShaderType::Pixel, "MainFs");

    nvrhi::TextureDesc textureDesc;
    textureDesc.setWidth(kWidth).setHeight(kHeight).setFormat(nvrhi::Format::RGBA8_UNORM).setIsRenderTarget(true)
        .setDebugName("Triangle").enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget);
    nvrhi::TextureHandle texture = device->createTexture(textureDesc);
    nvrhi::StagingTextureHandle staging = device->createStagingTexture(textureDesc, nvrhi::CpuAccessMode::Read);
    if (!texture || !staging)
        return Fail("create the textures");
    nvrhi::FramebufferHandle framebuffer = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
    if (!framebuffer)
        return Fail("create the framebuffer");

    nvrhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.setVertexShader(vertex).setPixelShader(pixel);
    pipelineDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    pipelineDesc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
    nvrhi::GraphicsPipelineHandle pipeline = device->createGraphicsPipeline(pipelineDesc, framebuffer->getFramebufferInfo());
    nvrhi::CommandListHandle commands = device->createCommandList();
    if (!pipeline || !commands)
        return Fail("create the pipeline and command list");

    commands->open();
    commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0.1f, 0.1f, 0.1f, 1.0f));
    nvrhi::GraphicsState state;
    state.setPipeline(pipeline).setFramebuffer(framebuffer);
    state.viewport.addViewportAndScissorRect(framebuffer->getFramebufferInfo().getViewport());
    commands->setGraphicsState(state);
    commands->draw(nvrhi::DrawArguments().setVertexCount(3));
    commands->copyTexture(staging, nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
    commands->close();
    if (!device->executeCommandList(commands))
        return Fail("submit to the GPU");
    if (!device->waitForIdle())
        return Fail("wait for the GPU");

    if (gpu == Gpu::None)
    {
        std::printf("Every call went through, nothing drawn\n");
        return messages.problems ? 1 : 0;
    }

    size_t rowPitch = 0;
    const auto* pixels = static_cast<const uint8_t*>(
        device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
    if (!pixels)
        return Fail("read the picture back");
    // The corner must be the background and the middle the triangle, or the picture is wrong whatever was reported.
    const uint8_t* corner = pixels;
    const uint8_t* middle = pixels + size_t(kHeight / 2) * rowPitch + size_t(kWidth / 2) * 4;
    const bool cornerRight = corner[0] == corner[1] && corner[1] == corner[2] && corner[0] > 15 && corner[0] < 40;
    const bool middleRight = middle[0] + middle[1] + middle[2] > 200;
    std::printf("Corner %d %d %d, middle %d %d %d\n", corner[0], corner[1], corner[2], middle[0], middle[1], middle[2]);
    const bool written = WriteBmp(output, pixels, uint32_t(rowPitch));
    device->unmapStagingTexture(staging);
    return cornerRight && middleRight && written ? 0 : 1;
}
}

int main(int argc, char** argv)
{
    const bool dry = argc == 3 && std::strcmp(argv[1], "--dry-run") == 0;
    if (!dry && (argc != 4 || std::strcmp(argv[1], "--run") != 0))
    {
        std::printf("Nothing drawn.\nTo check the calls without the GPU: %s --dry-run <shader folder>\n"
                    "To use the GPU: %s --run <shader folder> <output.bmp>\n", argv[0], argv[0]);
        return 2;
    }
    alarm(20); // a stuck GPU wait ends the program instead of hanging

    Messages messages;
    int exitCode = Draw(dry ? Gpu::None : Gpu::Metal, messages, argv[2], dry ? nullptr : argv[3]);
    if (messages.problems) // some only show up as things are destroyed
        exitCode = 1;
    std::printf("%s (%d problems reported)\n", exitCode == 0 ? "PASSED" : "FAILED", messages.problems);
    return exitCode;
}
