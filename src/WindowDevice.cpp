// RayEngine - the window and the graphics device, whichever the system has (WindowDevice.h).
// Copyright (c) 2026 RayEngine contributors.

#include "WindowDevice.h"

#include <GLFW/glfw3.h>

#ifdef __APPLE__
#include "render/mac/DockIcon.h"
#include "render/mac/MacDeviceManager.h"
#include "render/mac/WindowSize.h"

#include <donut/core/log.h>

#include <cstdlib>
#include <string_view>
#endif

namespace ray
{
#ifdef __APPLE__
    static mac::Gpu GpuToUse()
    {
        const char* practice = std::getenv("RAY_MAC_PRACTICE");
        const std::string_view asked = practice ? practice : "";
        return asked == "none" ? mac::Gpu::None : asked == "unsent" ? mac::Gpu::MetalUnsent : mac::Gpu::Metal;
    }

    donut::app::DeviceManager* CreateDeviceManager(nvrhi::GraphicsAPI)
    {
        return new mac::MacDeviceManager(GpuToUse());
    }

    bool OpenWindow(donut::app::DeviceManager& manager, const donut::app::DeviceCreationParameters& params, const char* title)
    {
        if (GpuToUse() != mac::Gpu::Metal)
        {
            donut::log::error("RAY_MAC_PRACTICE is for runs without a window (--headless).");
            return false;
        }
        if (!static_cast<mac::MacDeviceManager&>(manager).OpenWindow(params, title))
            return false;
        mac::ShowProgramIcon();
        return true;
    }

    void RunWindow(donut::app::DeviceManager& manager)
    {
        static_cast<mac::MacDeviceManager&>(manager).RunWindow();
    }

    const char* GraphicsApiName(nvrhi::GraphicsAPI)
    {
        return "Metal";
    }

    static void Sizes(GLFWwindow* window, int (&points)[2], int (&pixels)[2])
    {
        glfwGetWindowSize(window, &points[0], &points[1]);
        glfwGetFramebufferSize(window, &pixels[0], &pixels[1]);
    }

    void GetCursor(GLFWwindow* window, double& x, double& y)
    {
        int points[2] = {}, pixels[2] = {};
        Sizes(window, points, pixels);
        glfwGetCursorPos(window, &x, &y);
        x = mac::ToPixels(x, points[0], pixels[0]);
        y = mac::ToPixels(y, points[1], pixels[1]);
    }

    void SetCursor(GLFWwindow* window, double x, double y)
    {
        int points[2] = {}, pixels[2] = {};
        Sizes(window, points, pixels);
        glfwSetCursorPos(window, mac::ToPoints(x, points[0], pixels[0]), mac::ToPoints(y, points[1], pixels[1]));
    }
#else
    donut::app::DeviceManager* CreateDeviceManager(nvrhi::GraphicsAPI api)
    {
        return donut::app::DeviceManager::Create(api);
    }

    bool OpenWindow(donut::app::DeviceManager& manager, const donut::app::DeviceCreationParameters& params, const char* title)
    {
        return manager.CreateWindowDeviceAndSwapChain(params, title);
    }

    void RunWindow(donut::app::DeviceManager& manager)
    {
        manager.RunMessageLoop();
    }

    const char* GraphicsApiName(nvrhi::GraphicsAPI api)
    {
        return api == nvrhi::GraphicsAPI::D3D12 ? "DirectX 12" : api == nvrhi::GraphicsAPI::VULKAN ? "Vulkan" : "DirectX 11";
    }

    void GetCursor(GLFWwindow* window, double& x, double& y)
    {
        glfwGetCursorPos(window, &x, &y);
    }

    void SetCursor(GLFWwindow* window, double x, double y)
    {
        glfwSetCursorPos(window, x, y);
    }
#endif

    void HoldCursor(GLFWwindow* window, double& x, double& y)
    {
        SetCursor(window, x, y);
        GetCursor(window, x, y);
    }
}
