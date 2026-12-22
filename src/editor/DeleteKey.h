// RayEngine - whether Delete was pressed. A Mac's "delete" key is where others have Backspace (Fn with it is Delete).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <imgui.h>

namespace ray
{
    inline bool DeletePressed()
    {
#ifdef __APPLE__
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
            return true;
#endif
        return ImGui::IsKeyPressed(ImGuiKey_Delete, false);
    }
}
