// RayEngine - the Mac's window and device (MacDeviceManager.h).
// Copyright (c) 2026 RayEngine contributors.

#include "MacDeviceManager.h"
#include "Presenter.h"
#include "WindowSize.h"

#include <nvrhi/validation.h>

#include <algorithm>

// (Here and not by GLFW's header: its version pulls Apple's Objective-C headers into C++.)
extern "C" void* glfwGetCocoaWindow(GLFWwindow* window);

namespace ray::mac
{
MacDeviceManager::MacDeviceManager(Gpu gpu) : m_gpu(gpu) {}
MacDeviceManager::~MacDeviceManager() = default;

bool MacDeviceManager::OpenWindow(const donut::app::DeviceCreationParameters& params, const char* title)
{
    // Donut asks GLFW for an X11 window on anything but Windows. Started here first, GLFW stays as it is.
    glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE); // (an .app would change the folder the program runs in)
    if (!glfwInit() || !CreateWindowDeviceAndSwapChain(params, title))
        return false;
    glfwSetCursorPosCallback(m_Window, MouseMoved);
    FollowWindowSize();
    return true;
}

void MacDeviceManager::RunWindow()
{
    m_PreviousFrameTimestamp = glfwGetTime();
    while (!glfwWindowShouldClose(m_Window))
    {
        if (m_callbacks.beforeFrame)
            m_callbacks.beforeFrame(*this, m_FrameIndex);
        glfwPollEvents();
        FollowWindowSize();
        if (!AnimateRenderPresent())
            break;
    }
    GetDevice()->waitForIdle();
}

bool MacDeviceManager::RunUnseen(uint32_t frames, uint32_t width, uint32_t height)
{
    m_windowVisible = true;
    BackBufferResizing();
    m_DeviceParams.backBufferWidth = width;
    m_DeviceParams.backBufferHeight = height;
    ResizeSwapChain();
    BackBufferResized();
    for (uint32_t frame = 0; frame < frames; frame++)
        if (!AnimateRenderPresent())
            return false;
    return GetDevice()->waitForIdle();
}

void MacDeviceManager::FollowWindowSize()
{
    int width = 0, height = 0;
    glfwGetFramebufferSize(m_Window, &width, &height);
    m_windowVisible = width > 0 && height > 0 && !glfwGetWindowAttrib(m_Window, GLFW_ICONIFIED);
    if (!m_windowVisible)
        return;
    m_windowIsInFocus = glfwGetWindowAttrib(m_Window, GLFW_FOCUSED) == GLFW_TRUE;
    m_DeviceParams.vsyncEnabled = m_RequestedVSync;
    if (int(m_DeviceParams.backBufferWidth) == width && int(m_DeviceParams.backBufferHeight) == height)
        return;
    BackBufferResizing();
    m_DeviceParams.backBufferWidth = uint32_t(width);
    m_DeviceParams.backBufferHeight = uint32_t(height);
    ResizeSwapChain();
    BackBufferResized();
}

void MacDeviceManager::MouseMoved(GLFWwindow* window, double x, double y)
{
    int points[2] = {}, pixels[2] = {};
    glfwGetWindowSize(window, &points[0], &points[1]);
    glfwGetFramebufferSize(window, &pixels[0], &pixels[1]);
    static_cast<MacDeviceManager*>(static_cast<DeviceManager*>(glfwGetWindowUserPointer(window)))
        ->MousePosUpdate(ToPixels(x, points[0], pixels[0]), ToPixels(y, points[1], pixels[1]));
}

bool MacDeviceManager::EnumerateAdapters(std::vector<donut::app::AdapterInfo>& adapters)
{
    donut::app::AdapterInfo info;
    info.name = m_gpuName.empty() ? "Apple GPU" : m_gpuName; // (a Mac has the one)
    adapters = { info };
    return true;
}

bool MacDeviceManager::CreateDevice()
{
    nvrhi::IMessageCallback* messages = m_DeviceParams.messageCallback;
    if (!messages)
        messages = &donut::app::DefaultMessageCallback::GetInstance();
    m_device = CreateNriDevice(m_gpu, messages);
    if (!m_device)
        return false;
    m_gpuName = GpuName(m_device);
    if (m_DeviceParams.enableNvrhiValidationLayer)
        m_checked = nvrhi::validation::createValidationLayer(m_device);
    return true;
}

bool MacDeviceManager::CreateSwapChain()
{
    m_DeviceParams.swapChainFormat = WindowFormat(m_DeviceParams.swapChainFormat);
    m_presenter = Presenter::Create(m_device, glfwGetCocoaWindow(m_Window), m_DeviceParams.swapChainFormat);
    if (!m_presenter)
        return false;
    ResizeSwapChain();
    return !m_pictures.empty();
}

void MacDeviceManager::DestroyDeviceAndSwapChain()
{
    if (m_device)
        m_device->waitForIdle();
    m_presenter = nullptr;
    m_pictures.clear();
    m_checked = nullptr;
    m_device = nullptr;
}

void MacDeviceManager::ResizeSwapChain()
{
    m_device->waitForIdle();
    if (m_presenter)
    {
        float scaleX = 1, scaleY = 1;
        glfwGetWindowContentScale(m_Window, &scaleX, &scaleY);
        m_presenter->Resize(m_DeviceParams.backBufferWidth, m_DeviceParams.backBufferHeight, scaleX);
    }
    m_pictures.clear();
    nvrhi::TextureDesc desc;
    desc.setWidth(m_DeviceParams.backBufferWidth).setHeight(m_DeviceParams.backBufferHeight)
        .setFormat(WindowFormat(m_DeviceParams.swapChainFormat)).setIsRenderTarget(true).setDebugName("Window")
        .enableAutomaticStateTracking(nvrhi::ResourceStates::CopySource); // what Presenter needs it in, after each command list
    // One more than the frames that may be on their way, so the next is always free.
    const uint32_t count = std::max(m_DeviceParams.swapChainBufferCount, m_DeviceParams.maxFramesInFlight + 1);
    for (uint32_t i = 0; i < count; i++)
    {
        nvrhi::TextureHandle picture = m_device->createTexture(desc);
        if (!picture)
        {
            m_pictures.clear();
            return;
        }
        m_pictures.push_back(picture);
    }
    m_current = 0;
}

bool MacDeviceManager::BeginFrame()
{
    if (m_pictures.empty())
        return false;
    if (m_presenter)
    {
        m_presenter->SetVsync(m_DeviceParams.vsyncEnabled);
        m_presenter->WaitUntilBehindBy(m_DeviceParams.maxFramesInFlight - 1); // this one makes up the number
    }
    return true;
}

bool MacDeviceManager::Present()
{
    const bool shown = !m_presenter || m_presenter->Show(m_pictures[m_current]);
    m_current = (m_current + 1) % uint32_t(m_pictures.size());
    return shown;
}

uint64_t MacDeviceManager::FramesOnScreen() const
{
    return m_presenter ? m_presenter->FramesOnScreen() : 0;
}
}
