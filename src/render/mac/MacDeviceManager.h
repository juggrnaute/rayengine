// RayEngine - the Mac's window and device, in the shape of Donut's for DirectX and Vulkan. The device is NVRHI on NRI; the
// window's pictures are textures of ours, shown by Presenter.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "NriBackend.h"

#include <donut/app/DeviceManager.h>

#include <memory>

namespace ray::mac
{
class Presenter;

class MacDeviceManager final : public donut::app::DeviceManager
{
public:
    explicit MacDeviceManager(Gpu gpu = Gpu::Metal);
    ~MacDeviceManager() override;

    // Use these two in place of Donut's CreateWindowDeviceAndSwapChain and RunMessageLoop, which ask for a Linux window and
    // draw at half a Retina screen's sharpness. The width and height asked for are in points.
    bool OpenWindow(const donut::app::DeviceCreationParameters& params, const char* title);
    void RunWindow();
    // Goes through the frames with nothing shown: for tests, on NRI's stand-in device.
    bool RunUnseen(uint32_t frames, uint32_t width, uint32_t height);

    bool EnumerateAdapters(std::vector<donut::app::AdapterInfo>& adapters) override;
    nvrhi::IDevice* GetDevice() const override { return m_checked ? m_checked.Get() : m_device.Get(); }
    const char* GetRendererString() const override { return m_gpuName.c_str(); }
    nvrhi::GraphicsAPI GetGraphicsAPI() const override { return nvrhi::GraphicsAPI::D3D12; } // (as the device: NriObjects.h)
    nvrhi::ITexture* GetCurrentBackBuffer() override { return GetBackBuffer(m_current); }
    nvrhi::ITexture* GetBackBuffer(uint32_t index) override { return index < m_pictures.size() ? m_pictures[index].Get() : nullptr; }
    uint32_t GetCurrentBackBufferIndex() override { return m_current; }
    uint32_t GetBackBufferCount() override { return uint32_t(m_pictures.size()); }
    uint64_t FramesOnScreen() const;

protected:
    bool CreateInstanceInternal() override { return true; }
    bool CreateDevice() override;
    bool CreateSwapChain() override;
    void DestroyDeviceAndSwapChain() override;
    void ResizeSwapChain() override;
    bool BeginFrame() override;
    bool Present() override;

private:
    void FollowWindowSize(); // Donut's UpdateWindowSize, in pixels
    static void MouseMoved(GLFWwindow* window, double x, double y);

    Gpu m_gpu;
    nvrhi::DeviceHandle m_device;
    nvrhi::DeviceHandle m_checked; // m_device behind NVRHI's checks, when they're on
    std::string m_gpuName;
    std::unique_ptr<Presenter> m_presenter;
    std::vector<nvrhi::TextureHandle> m_pictures;
    uint32_t m_current = 0;
};
}
