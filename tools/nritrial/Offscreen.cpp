// Draws one triangle through NRI's Metal backend into a texture, copies it back and writes a .bmp.
// No window, no swap chain and no window library, on purpose: NRI's windowed samples crashed macOS's
// WindowServer twice (2026-12-21, docs/plans/mac.md, "Step 1"). Keep it that way.

#include "Common.h"

using namespace trial;

int main(int argc, char** argv)
{
    if (argc != 4 || std::strcmp(argv[1], "--run") != 0)
    {
        std::printf("Nothing drawn. To use the GPU: %s --run <shader folder> <output.bmp>\n", argv[0]);
        return 2;
    }
    alarm(20); // a stuck GPU wait ends the program instead of hanging

    const std::string shaderFolder = argv[2];
    const std::vector<char> vertexCode = ReadFile(shaderFolder + "/Triangle.vs.dxil");
    const std::vector<char> fragmentCode = ReadFile(shaderFolder + "/Triangle.fs.dxil");

    nri::AdapterDesc adapter = {};
    uint32_t adapterCount = 1;
    Check(nri::nriEnumerateAdapters(&adapter, adapterCount), "list the GPUs");

    nri::DeviceCreationDesc deviceDesc = {};
    deviceDesc.graphicsAPI = nri::GraphicsAPI::METAL;
    deviceDesc.adapterDesc = &adapter;
    deviceDesc.enableNRIValidation = true;
    nri::Device* device = nullptr;
    Check(nri::nriCreateDevice(deviceDesc, device), "create the device");

    nri::CoreInterface core = {};
    Check(nri::nriGetInterface(*device, NRI_INTERFACE(nri::CoreInterface), &core), "get NRI's functions");
    std::printf("Device: %s\n", adapter.name);

    nri::Queue* queue = nullptr;
    Check(core.GetQueue(*device, nri::QueueType::GRAPHICS, 0, queue), "get the queue");
    nri::CommandAllocator* allocator = nullptr;
    Check(core.CreateCommandAllocator(*queue, allocator), "create the command allocator");
    nri::CommandBuffer* commands = nullptr;
    Check(core.CreateCommandBuffer(*allocator, commands), "create the command buffer");
    nri::Fence* fence = nullptr;
    Check(core.CreateFence(*device, {}, fence), "create the fence");

    const nri::Format format = nri::Format::RGBA8_UNORM;
    nri::TextureDesc textureDesc = {};
    textureDesc.type = nri::TextureType::TEXTURE_2D;
    textureDesc.usage = nri::TextureUsageBits::COLOR_ATTACHMENT;
    textureDesc.format = format;
    textureDesc.width = nri::Dim_t(kWidth);
    textureDesc.height = nri::Dim_t(kHeight);
    textureDesc.mipNum = 1;
    textureDesc.layerNum = 1;
    textureDesc.sampleNum = 1;
    nri::Texture* texture = nullptr;
    Check(core.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 0.0f, textureDesc, texture), "create the texture");

    nri::TextureViewDesc viewDesc = {};
    viewDesc.texture = texture;
    viewDesc.type = nri::TextureView::COLOR_ATTACHMENT;
    viewDesc.format = format;
    nri::Descriptor* target = nullptr;
    Check(core.CreateTextureView(viewDesc, target), "create the texture's view");

    const auto& alignment = core.GetDeviceDesc(*device).memoryAlignment;
    const uint32_t rowPitch = Align(kWidth * 4, alignment.uploadBufferTextureRow);
    const uint32_t slicePitch = Align(rowPitch * kHeight, alignment.uploadBufferTextureSlice);
    nri::BufferDesc bufferDesc = {};
    bufferDesc.size = slicePitch;
    nri::Buffer* readback = nullptr;
    Check(core.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 0.0f, bufferDesc, readback), "create the readback buffer");

    nri::PipelineLayoutDesc layoutDesc = {};
    layoutDesc.shaderStages = nri::StageBits::VERTEX_SHADER | nri::StageBits::FRAGMENT_SHADER;
    nri::PipelineLayout* layout = nullptr;
    Check(core.CreatePipelineLayout(*device, layoutDesc, layout), "create the pipeline layout");

    nri::ShaderDesc shaders[2] = {};
    shaders[0].stage = nri::StageBits::VERTEX_SHADER;
    shaders[0].bytecode = vertexCode.data();
    shaders[0].size = vertexCode.size();
    shaders[0].entryPointName = "MainVs";
    shaders[1].stage = nri::StageBits::FRAGMENT_SHADER;
    shaders[1].bytecode = fragmentCode.data();
    shaders[1].size = fragmentCode.size();
    shaders[1].entryPointName = "MainFs";

    nri::ColorAttachmentDesc colorDesc = {};
    colorDesc.format = format;
    colorDesc.colorWriteMask = nri::ColorWriteBits::RGBA;
    nri::GraphicsPipelineDesc pipelineDesc = {};
    pipelineDesc.pipelineLayout = layout;
    pipelineDesc.inputAssembly.topology = nri::Topology::TRIANGLE_LIST;
    pipelineDesc.rasterization.fillMode = nri::FillMode::SOLID;
    pipelineDesc.rasterization.cullMode = nri::CullMode::NONE;
    pipelineDesc.outputMerger.colors = &colorDesc;
    pipelineDesc.outputMerger.colorNum = 1;
    pipelineDesc.shaders = shaders;
    pipelineDesc.shaderNum = 2;
    nri::Pipeline* pipeline = nullptr;
    Check(core.CreateGraphicsPipeline(*device, pipelineDesc, pipeline), "create the pipeline (converts the shaders)");

    Check(core.BeginCommandBuffer(*commands, nullptr), "begin recording");
    {
        nri::TextureBarrierDesc textureBarrier = {};
        textureBarrier.texture = texture;
        textureBarrier.after = { nri::AccessBits::COLOR_ATTACHMENT, nri::Layout::COLOR_ATTACHMENT, nri::StageBits::COLOR_ATTACHMENT };
        textureBarrier.mipNum = 1;
        textureBarrier.layerNum = 1;
        nri::BarrierDesc barrier = {};
        barrier.textures = &textureBarrier;
        barrier.textureNum = 1;
        core.CmdBarrier(*commands, barrier);

        nri::AttachmentDesc attachment = {};
        attachment.descriptor = target;
        attachment.loadOp = nri::LoadOp::CLEAR;
        attachment.storeOp = nri::StoreOp::STORE;
        attachment.clearValue.color.f = { 0.1f, 0.1f, 0.1f, 1.0f };
        nri::RenderingDesc rendering = {};
        rendering.colors = &attachment;
        rendering.colorNum = 1;
        core.CmdBeginRendering(*commands, rendering);
        const nri::Viewport viewport = { 0.0f, 0.0f, float(kWidth), float(kHeight), 0.0f, 1.0f };
        const nri::Rect scissor = { 0, 0, nri::Dim_t(kWidth), nri::Dim_t(kHeight) };
        core.CmdSetViewports(*commands, &viewport, 1);
        core.CmdSetScissors(*commands, &scissor, 1);
        core.CmdSetPipelineLayout(*commands, nri::BindPoint::GRAPHICS, *layout);
        core.CmdSetPipeline(*commands, *pipeline);
        core.CmdDraw(*commands, { 3, 1, 0, 0 });
        core.CmdEndRendering(*commands);

        textureBarrier.before = textureBarrier.after;
        textureBarrier.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
        core.CmdBarrier(*commands, barrier);

        nri::TextureDataLayoutDesc dataLayout = {};
        dataLayout.rowPitch = rowPitch;
        dataLayout.slicePitch = slicePitch;
        nri::TextureRegionDesc region = {};
        region.width = nri::Dim_t(kWidth);
        region.height = nri::Dim_t(kHeight);
        region.depth = 1;
        core.CmdReadbackTextureToBuffer(*commands, *readback, dataLayout, *texture, region);
    }
    Check(core.EndCommandBuffer(*commands), "end recording");

    nri::FenceSubmitDesc signal = {};
    signal.fence = fence;
    signal.value = 1;
    signal.stages = nri::StageBits::ALL;
    nri::QueueSubmitDesc submit = {};
    submit.commandBuffers = &commands;
    submit.commandBufferNum = 1;
    submit.signalFences = &signal;
    submit.signalFenceNum = 1;
    Check(core.QueueSubmit(*queue, submit), "submit to the GPU");
    core.Wait(*fence, 1);

    int exitCode = 1;
    if (const auto* pixels = static_cast<const uint8_t*>(core.MapBuffer(*readback, 0, nri::WHOLE_SIZE)))
    {
        // The corner must be the background and the middle the triangle, or the picture is wrong whatever NRI reported.
        const uint8_t* corner = pixels;
        const uint8_t* middle = pixels + size_t(kHeight / 2) * rowPitch + size_t(kWidth / 2) * 4;
        const bool cornerRight = corner[0] == corner[1] && corner[1] == corner[2] && corner[0] > 15 && corner[0] < 40;
        const bool middleRight = middle[0] + middle[1] + middle[2] > 200;
        std::printf("Corner %d %d %d, middle %d %d %d\n", corner[0], corner[1], corner[2], middle[0], middle[1], middle[2]);
        const bool written = WriteBmp(argv[3], pixels, rowPitch);
        core.UnmapBuffer(*readback);
        exitCode = cornerRight && middleRight && written ? 0 : 1;
        std::printf("%s: %s\n", exitCode == 0 ? "PASSED" : "FAILED", argv[3]);
    }
    else
        std::fprintf(stderr, "FAILED: can't read the picture back\n");

    core.DeviceWaitIdle(device);
    core.DestroyPipeline(pipeline);
    core.DestroyPipelineLayout(layout);
    core.DestroyDescriptor(target);
    core.DestroyTexture(texture);
    core.DestroyBuffer(readback);
    core.DestroyFence(fence);
    core.DestroyCommandBuffer(commands);
    core.DestroyCommandAllocator(allocator);
    nri::nriDestroyDevice(device);
    return exitCode;
}
