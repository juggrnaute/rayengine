// RayEngine - shows the Mac's finished pictures in a window. NRI draws them on Metal 4; an ordinary (Metal 3) queue copies
// them to the window. NRI's own swap chain presents through Metal 4 and crashed macOS's WindowServer, which logs the user
// out, so it's never made here (docs/plans/mac.md, "Step 1").
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <memory>

namespace ray::mac
{
class Presenter
{
public:
    // `device` is from CreateNriDevice, not wrapped in NVRHI's checks; `window` is an NSWindow. Null on failure.
    static std::unique_ptr<Presenter> Create(nvrhi::IDevice* device, void* window, nvrhi::Format format);
    virtual ~Presenter() = default; // waits for the frames still on their way; destroy it before the device

    virtual void Resize(uint32_t width, uint32_t height, float pixelsPerPoint) = 0;
    virtual void SetVsync(bool on) = 0;
    // Hands over a picture the device has been told to draw. False if the GPU failed.
    virtual bool Show(nvrhi::ITexture* picture) = 0;
    // Waits until at most `frames` pictures are still on their way: the older ones may then be drawn into again.
    virtual void WaitUntilBehindBy(uint32_t frames) = 0;
    virtual uint64_t FramesOnScreen() const = 0; // that macOS says were shown
};
}
