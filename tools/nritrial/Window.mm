// NRI (Metal 4) draws a triangle into a texture of ours; an ordinary (Metal 3) queue copies it to a window.
// Presenting through Metal 4, as NRI's own swap chain does, is the likely cause of the WindowServer crashes
// (docs/plans/mac.md, "Step 1"), so NRI's swap chain is never made here.
// OPENS A WINDOW: only with the author's OK for that run, with work saved.

// NRI's headers first: Apple's define INTEL as a macro, which breaks an enum in NRI's.
#include "Common.h"
#include "Extensions/NRIWrapperMetal.h"

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <atomic>
#include <cmath>

using namespace trial;

namespace
{
// In points, as the sample that crashed (Triangle --width=1280 --height=720).
constexpr CGFloat kWindowWidth = 1280, kWindowHeight = 720;
constexpr double kSeconds = 5.0;
}

int main(int argc, char** argv)
{
    if (argc != 3 || std::strcmp(argv[1], "--open-window") != 0)
    {
        std::printf("Nothing opened. To open a window for %.0f seconds: %s --open-window <shader folder>\n", kSeconds, argv[0]);
        return 2;
    }
    alarm(20); // a stuck GPU wait ends the program instead of hanging
    std::setbuf(stdout, nullptr); // each line is out before the next step, should something crash

    @autoreleasepool
    {
        const std::vector<char> vertexCode = ReadFile(std::string(argv[2]) + "/Triangle.vs.dxil");
        const std::vector<char> fragmentCode = ReadFile(std::string(argv[2]) + "/Triangle.fs.dxil");

        // NRI, drawing only.
        nri::AdapterDesc adapter = {};
        uint32_t adapterCount = 1;
        Check(nri::nriEnumerateAdapters(&adapter, adapterCount), "list the GPUs");
        nri::DeviceCreationDesc deviceCreation = {};
        deviceCreation.graphicsAPI = nri::GraphicsAPI::METAL;
        deviceCreation.adapterDesc = &adapter;
        deviceCreation.enableNRIValidation = true;
        nri::Device* device = nullptr;
        Check(nri::nriCreateDevice(deviceCreation, device), "create the device");
        nri::CoreInterface core = {};
        Check(nri::nriGetInterface(*device, NRI_INTERFACE(nri::CoreInterface), &core), "get NRI's functions");
        nri::WrapperMetalInterface wrapper = {};
        Check(nri::nriGetInterface(*device, NRI_INTERFACE(nri::WrapperMetalInterface), &wrapper), "get NRI's Metal functions");
        id<MTLDevice> metal = (__bridge id<MTLDevice>)core.GetDeviceNativeObject(device);
        id<MTLCommandQueue> presentQueue = [metal newCommandQueue];
        id<MTLSharedEvent> drawnEvent = [metal newSharedEvent];
        if (!presentQueue || !drawnEvent)
        {
            std::fprintf(stderr, "FAILED: create the presenter's queue and event\n");
            return 1;
        }

        // The window, not shown until everything else is ready.
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, kWindowWidth, kWindowHeight)
                                                       styleMask:NSWindowStyleMaskTitled
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        window.releasedWhenClosed = NO;
        window.title = @"NRI drawing, ordinary Metal presenting";
        [window center];
        const CGFloat scale = window.backingScaleFactor;
        const uint32_t width = uint32_t(kWindowWidth * scale), height = uint32_t(kWindowHeight * scale);
        CAMetalLayer* layer = [CAMetalLayer layer];
        layer.device = metal;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.framebufferOnly = NO; // the copy writes into it
        layer.contentsScale = scale;
        layer.drawableSize = CGSizeMake(width, height);
        window.contentView.layer = layer;
        window.contentView.wantsLayer = YES;

        nri::Queue* queue = nullptr;
        Check(core.GetQueue(*device, nri::QueueType::GRAPHICS, 0, queue), "get the queue");
        nri::CommandAllocator* allocator = nullptr;
        Check(core.CreateCommandAllocator(*queue, allocator), "create the command allocator");
        nri::CommandBuffer* commands = nullptr;
        Check(core.CreateCommandBuffer(*allocator, commands), "create the command buffer");
        nri::FenceMetalDesc fenceDesc = {};
        fenceDesc.mtlSharedEvent = (__bridge void*)drawnEvent;
        nri::Fence* drawn = nullptr;
        Check(wrapper.CreateFenceMetal(*device, fenceDesc, drawn), "share the event with NRI");

        const nri::Format format = nri::Format::BGRA8_UNORM;
        nri::TextureDesc textureDesc = {};
        textureDesc.type = nri::TextureType::TEXTURE_2D;
        textureDesc.usage = nri::TextureUsageBits::COLOR_ATTACHMENT;
        textureDesc.format = format;
        textureDesc.width = nri::Dim_t(width);
        textureDesc.height = nri::Dim_t(height);
        textureDesc.mipNum = 1;
        textureDesc.layerNum = 1;
        textureDesc.sampleNum = 1;
        nri::Texture* texture = nullptr;
        Check(core.CreateCommittedTexture(*device, nri::MemoryLocation::DEVICE, 0.0f, textureDesc, texture), "create the texture");
        id<MTLTexture> metalTexture = (__bridge id<MTLTexture>)reinterpret_cast<void*>(core.GetTextureNativeObject(texture));
        nri::TextureViewDesc viewDesc = {};
        viewDesc.texture = texture;
        viewDesc.type = nri::TextureView::COLOR_ATTACHMENT;
        viewDesc.format = format;
        nri::Descriptor* target = nullptr;
        Check(core.CreateTextureView(viewDesc, target), "create the texture's view");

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
        Check(core.CreateGraphicsPipeline(*device, pipelineDesc, pipeline), "create the pipeline");

        std::printf("Showing a %u x %u window for %.0f seconds\n", width, height, kSeconds);
        [window makeKeyAndOrderFront:nil];
        [NSApp finishLaunching];

        static std::atomic<uint32_t> shown{ 0 }; // frames macOS says reached the screen
        uint32_t presented = 0;
        nri::AccessLayoutStage state = {};
        bool failed = false;
        const CFTimeInterval start = CACurrentMediaTime();
        int lastSecond = -1;
        for (uint64_t frame = 1; !failed; frame++)
        {
            @autoreleasepool
            {
                const double time = CACurrentMediaTime() - start;
                if (time >= kSeconds)
                    break;
                if (int(time) != lastSecond)
                {
                    lastSecond = int(time);
                    std::printf("  %d s, %u frames\n", lastSecond, presented);
                }
                while (NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])
                    [NSApp sendEvent:event];

                // 1. NRI draws. The background's brightness moves, so every frame differs.
                core.ResetCommandAllocator(*allocator);
                Check(core.BeginCommandBuffer(*commands, nullptr), "begin recording");
                nri::TextureBarrierDesc textureBarrier = {};
                textureBarrier.texture = texture;
                textureBarrier.before = state;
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
                const float grey = 0.15f + 0.1f * float(std::sin(time * 3.0));
                attachment.clearValue.color.f = { grey, grey, grey, 1.0f };
                nri::RenderingDesc rendering = {};
                rendering.colors = &attachment;
                rendering.colorNum = 1;
                core.CmdBeginRendering(*commands, rendering);
                const nri::Viewport viewport = { 0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f };
                const nri::Rect scissor = { 0, 0, nri::Dim_t(width), nri::Dim_t(height) };
                core.CmdSetViewports(*commands, &viewport, 1);
                core.CmdSetScissors(*commands, &scissor, 1);
                core.CmdSetPipelineLayout(*commands, nri::BindPoint::GRAPHICS, *layout);
                core.CmdSetPipeline(*commands, *pipeline);
                core.CmdDraw(*commands, { 3, 1, 0, 0 });
                core.CmdEndRendering(*commands);
                textureBarrier.before = textureBarrier.after;
                textureBarrier.after = { nri::AccessBits::COPY_SOURCE, nri::Layout::COPY_SOURCE, nri::StageBits::COPY };
                core.CmdBarrier(*commands, barrier);
                state = textureBarrier.after;
                Check(core.EndCommandBuffer(*commands), "end recording");
                nri::FenceSubmitDesc signal = {};
                signal.fence = drawn;
                signal.value = frame;
                signal.stages = nri::StageBits::ALL;
                nri::QueueSubmitDesc submit = {};
                submit.commandBuffers = &commands;
                submit.commandBufferNum = 1;
                submit.signalFences = &signal;
                submit.signalFenceNum = 1;
                Check(core.QueueSubmit(*queue, submit), "submit to the GPU");

                // 2. The ordinary queue waits for NRI's signal, copies and presents.
                id<CAMetalDrawable> drawable = [layer nextDrawable];
                id<MTLCommandBuffer> copy = [presentQueue commandBuffer];
                [copy encodeWaitForEvent:drawnEvent value:frame];
                if (drawable)
                {
                    id<MTLBlitCommandEncoder> blit = [copy blitCommandEncoder];
                    [blit copyFromTexture:metalTexture toTexture:drawable.texture];
                    [blit endEncoding];
                    [drawable addPresentedHandler:^(id<MTLDrawable> done) {
                        if (done.presentedTime > 0)
                            shown++;
                    }];
                    [copy presentDrawable:drawable];
                    presented++;
                }
                [copy commit];
                [copy waitUntilCompleted]; // one frame at a time: the texture and allocator are free again
                if (copy.status != MTLCommandBufferStatusCompleted)
                {
                    std::fprintf(stderr, "FAILED: the copy: %s\n", copy.error.localizedDescription.UTF8String ?: "unknown error");
                    failed = true;
                }
            }
        }

        [window orderOut:nil];
        [window close];
        usleep(200000); // the last frames' handlers
        core.DeviceWaitIdle(device);
        const uint32_t reached = shown;
        std::printf("%u frames presented, %u reached the screen\n", presented, reached);
        std::printf("%s\n", !failed && reached > 0 ? "PASSED (if the window showed the triangle)" : "FAILED");
        failed = failed || reached == 0;

        core.DestroyPipeline(pipeline);
        core.DestroyPipelineLayout(layout);
        core.DestroyDescriptor(target);
        metalTexture = nil;
        core.DestroyTexture(texture);
        core.DestroyFence(drawn);
        core.DestroyCommandBuffer(commands);
        core.DestroyCommandAllocator(allocator);
        presentQueue = nil;
        layer.device = nil;
        metal = nil;
        nri::nriDestroyDevice(device);
        return failed ? 1 : 0;
    }
}
