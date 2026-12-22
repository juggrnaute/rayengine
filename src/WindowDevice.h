// RayEngine - the window and the graphics device, whichever the system has: Donut's DirectX 12 or Vulkan, or the Mac's Metal
// (render/mac). The editor and the player open theirs here.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/app/DeviceManager.h>

struct GLFWwindow;

namespace ray
{
    // Null if this build doesn't have that graphics API. (A Mac has only Metal, which goes by D3D12's name in the code: its
    // shaders are DirectX 12's, converted. RAY_MAC_PRACTICE=none or =unsent in the environment, headless only, uses a
    // stand-in for the GPU, or the real one without sending it anything: docs/plans/mac.md.)
    donut::app::DeviceManager* CreateDeviceManager(nvrhi::GraphicsAPI api);
    bool OpenWindow(donut::app::DeviceManager& manager, const donut::app::DeviceCreationParameters& params, const char* title);
    void RunWindow(donut::app::DeviceManager& manager);   // until it's closed

    const char* GraphicsApiName(nvrhi::GraphicsAPI api);  // for people: "DirectX 12", "Vulkan", "Metal"

    // The mouse in the picture's pixels, as MousePosUpdate has it. GLFW's own are in points on a Mac: half as many, on a
    // Retina screen.
    void GetCursor(GLFWwindow* window, double& x, double& y);
    void SetCursor(GLFWwindow* window, double x, double y);
    // Puts it at x, y, and changes them to where it really went (the system may round), to measure movement from.
    void HoldCursor(GLFWwindow* window, double& x, double& y);
}
