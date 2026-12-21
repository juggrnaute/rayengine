// RayEngine - the window library's errors.
// Copyright (c) 2026 RayEngine contributors.

#include "WindowErrors.h"

#include <donut/core/log.h>

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <set>
#include <string>

namespace ray
{
    void LogWindowErrors()
    {
        // (GLFW calls it on the thread that called GLFW: the main one.)
        glfwSetErrorCallback([](int, const char* text) {
            static std::set<std::string> said;   // (once each: some would come every frame)
            if (said.size() < 100 && said.insert(text ? text : "").second)
                donut::log::warning("Window: %s", text ? text : "unknown error");
        });
    }
}
