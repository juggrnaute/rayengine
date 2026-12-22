// RayEngine - shows the Mac's finished pictures in a window (Presenter.h).
// Copyright (c) 2026 RayEngine contributors.

#include "Presenter.h"

// NRI's headers first: Apple's define INTEL as a macro, which breaks an enum in NRI's.
#include "NriObjects.h"
#include "Extensions/NRIWrapperMetal.h"

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <atomic>
#include <deque>

namespace ray::mac
{
namespace
{
MTLPixelFormat ToMetal(nvrhi::Format format)
{
    switch (format)
    {
    case nvrhi::Format::BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
    case nvrhi::Format::SBGRA8_UNORM: return MTLPixelFormatBGRA8Unorm_sRGB;
    case nvrhi::Format::R10G10B10A2_UNORM: return MTLPixelFormatRGB10A2Unorm;
    case nvrhi::Format::RGBA16_FLOAT: return MTLPixelFormatRGBA16Float;
    default: return MTLPixelFormatInvalid;
    }
}

class MetalPresenter final : public Presenter
{
public:
    MetalPresenter(Device& device) : m_device(device), m_shown(std::make_shared<std::atomic<uint64_t>>(0)) {}

    ~MetalPresenter() override
    {
        WaitUntilBehindBy(0);
        if (m_drawn)
            m_device.core.DestroyFence(m_drawn);
    }

    bool Create(NSWindow* window, nvrhi::Format format)
    {
        const MTLPixelFormat pixelFormat = ToMetal(format);
        id<MTLDevice> metal = (__bridge id<MTLDevice>)m_device.core.GetDeviceNativeObject(m_device.device);
        m_queue = [metal newCommandQueue];
        m_event = [metal newSharedEvent];
        nri::WrapperMetalInterface wrapper = {};
        if (!window || pixelFormat == MTLPixelFormatInvalid || !m_queue || !m_event
            || !m_device.Ok(nri::nriGetInterface(*m_device.device, NRI_INTERFACE(nri::WrapperMetalInterface), &wrapper), "get its Metal functions"))
            return false;
        nri::FenceMetalDesc fence = {};
        fence.mtlSharedEvent = (__bridge void*)m_event;
        if (!m_device.Ok(wrapper.CreateFenceMetal(*m_device.device, fence, m_drawn), "share an event with the window's queue"))
            return false;

        m_layer = [CAMetalLayer layer];
        m_layer.device = metal;
        m_layer.pixelFormat = pixelFormat;
        m_layer.framebufferOnly = NO; // the copy writes into it
        // The engine's colours are sRGB's. Unsaid, a Mac's wide-gamut screen shows them too saturated.
        CGColorSpaceRef colours = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        m_layer.colorspace = colours;
        CGColorSpaceRelease(colours);
        window.contentView.layer = m_layer;
        window.contentView.wantsLayer = YES;
        return true;
    }

    void Resize(uint32_t width, uint32_t height, float pixelsPerPoint) override
    {
        WaitUntilBehindBy(0);
        m_layer.contentsScale = pixelsPerPoint;
        m_layer.drawableSize = CGSizeMake(width, height);
    }

    void SetVsync(bool on) override
    {
        if (m_layer.displaySyncEnabled != on)
            m_layer.displaySyncEnabled = on;
    }

    bool Show(nvrhi::ITexture* picture) override
    {
        @autoreleasepool
        {
            nri::FenceSubmitDesc signal = {};
            signal.fence = m_drawn;
            signal.value = m_frame + 1;
            signal.stages = nri::StageBits::ALL;
            nri::QueueSubmitDesc submit = {};
            submit.signalFences = &signal;
            submit.signalFenceNum = 1;
            if (!m_device.Ok(m_device.core.QueueSubmit(*m_device.queue, submit), "say a frame is drawn"))
                return false;
            m_frame++;

            id<MTLTexture> source = (__bridge id<MTLTexture>)reinterpret_cast<void*>(
                m_device.core.GetTextureNativeObject(nvrhi::checked_cast<Texture*>(picture)->texture));
            id<CAMetalDrawable> drawable = [m_layer nextDrawable]; // none while the window can't be seen: that frame is skipped
            id<MTLCommandBuffer> copy = [m_queue commandBuffer];
            [copy encodeWaitForEvent:m_event value:m_frame];
            // (While the window is being dragged larger, the two can differ for a frame.)
            if (drawable && drawable.texture.width == source.width && drawable.texture.height == source.height)
            {
                id<MTLBlitCommandEncoder> blit = [copy blitCommandEncoder];
                [blit copyFromTexture:source toTexture:drawable.texture];
                [blit endEncoding];
                std::shared_ptr<std::atomic<uint64_t>> shown = m_shown; // the handler may run after this object is gone
                [drawable addPresentedHandler:^(id<MTLDrawable> done) {
                    if (done.presentedTime > 0)
                        (*shown)++;
                }];
                [copy presentDrawable:drawable];
            }
            [copy commit];
            m_copies.push_back(copy);
            return !m_failed;
        }
    }

    void WaitUntilBehindBy(uint32_t frames) override
    {
        while (m_copies.size() > frames)
        {
            id<MTLCommandBuffer> copy = m_copies.front();
            [copy waitUntilCompleted];
            if (copy.status == MTLCommandBufferStatusError && !m_failed)
            {
                m_failed = true;
                m_device.messages->message(nvrhi::MessageSeverity::Error,
                    (std::string("Showing a frame failed: ") + (copy.error.localizedDescription.UTF8String ?: "no reason given")).c_str());
            }
            m_copies.pop_front();
        }
    }

    uint64_t FramesOnScreen() const override { return *m_shown; }

private:
    Device& m_device;
    id<MTLCommandQueue> m_queue = nil;
    id<MTLSharedEvent> m_event = nil; // counts frames drawn: the copy waits for its own
    nri::Fence* m_drawn = nullptr;    // the same event, as NRI has it
    CAMetalLayer* m_layer = nil;
    std::deque<id<MTLCommandBuffer>> m_copies; // still on their way, oldest first
    std::shared_ptr<std::atomic<uint64_t>> m_shown;
    uint64_t m_frame = 0;
    bool m_failed = false;
};
}

std::unique_ptr<Presenter> Presenter::Create(nvrhi::IDevice* device, void* window, nvrhi::Format format)
{
    auto presenter = std::make_unique<MetalPresenter>(*nvrhi::checked_cast<Device*>(device));
    if (!presenter->Create((__bridge NSWindow*)window, format))
        return nullptr;
    return presenter;
}
}
