// RayEngine - the keyboard's keys for the game (ray::Key, include/rayengine/Input.h) as Dear ImGui
// names them: the editor's play mode and the player (game builds GB2) read the game's input through
// ImGui, which both run.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "play/GameRuntime.h"

#include <rayengine/Input.h>

#include <imgui.h>

#include <cstdio>
#include <iterator>

namespace ray
{
    // The Control keys themselves. On a Mac ImGui calls them Super (it swaps them with Cmd, for shortcuts): a game's
    // "hold Ctrl to crouch" means the key with Control on it, on every system.
#ifdef __APPLE__
    inline constexpr ImGuiKey kLeftControl = ImGuiKey_LeftSuper, kRightControl = ImGuiKey_RightSuper;
#else
    inline constexpr ImGuiKey kLeftControl = ImGuiKey_LeftCtrl, kRightControl = ImGuiKey_RightCtrl;
#endif

    // ImGui's key for each ray::Key, in ray::Key's order (index 0: none).
    inline constexpr ImGuiKey kGameKeys[] = {
        ImGuiKey_None,
        ImGuiKey_A, ImGuiKey_B, ImGuiKey_C, ImGuiKey_D, ImGuiKey_E, ImGuiKey_F, ImGuiKey_G, ImGuiKey_H, ImGuiKey_I, ImGuiKey_J,
        ImGuiKey_K, ImGuiKey_L, ImGuiKey_M, ImGuiKey_N, ImGuiKey_O, ImGuiKey_P, ImGuiKey_Q, ImGuiKey_R, ImGuiKey_S, ImGuiKey_T,
        ImGuiKey_U, ImGuiKey_V, ImGuiKey_W, ImGuiKey_X, ImGuiKey_Y, ImGuiKey_Z,
        ImGuiKey_0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4, ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9,
        ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_Escape, ImGuiKey_Tab, ImGuiKey_Backspace,
        ImGuiKey_LeftShift, ImGuiKey_RightShift, kLeftControl, kRightControl, ImGuiKey_LeftAlt, ImGuiKey_RightAlt,
        ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
        ImGuiKey_F1, ImGuiKey_F2, ImGuiKey_F3, ImGuiKey_F4, ImGuiKey_F5, ImGuiKey_F6, ImGuiKey_F7, ImGuiKey_F8, ImGuiKey_F9,
        ImGuiKey_F10, ImGuiKey_F11, ImGuiKey_F12,
        ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_Home, ImGuiKey_End,
    };
    static_assert(std::size(kGameKeys) == size_t(Key::Count), "a ray::Key without ImGui's key");

    // A mouse button for the game. On a Mac ImGui makes Control+click a right click, which is right for the editor's
    // panels; in a game Control is a key like any other (crouch, then shoot). One pressed as a right click is still
    // let go as one.
    inline void AddGameMouseButton(int button, bool down)
    {
        ImGuiIO& io = ImGui::GetIO();
        const bool macs = io.ConfigMacOSXBehaviors;
        if (!io.MouseCtrlLeftAsRightClick)
            io.ConfigMacOSXBehaviors = false;
        io.AddMouseButtonEvent(button, down);
        io.ConfigMacOSXBehaviors = macs;
    }

    // UI U6b: what was typed this frame, for a Text Field (PlayInput's typed, textKeys, pasted), from
    // ImGui's input: the characters and editing keys with the system's key repeat.
    inline void FillTextInput(PlayInput& game)
    {
        const ImGuiIO& io = ImGui::GetIO();
        game.typedCount = 0;
        for (int i = 0; i < io.InputQueueCharacters.Size && game.typedCount < 32; ++i)
            game.typed[game.typedCount++] = uint32_t(io.InputQueueCharacters[i]);
        auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
        const bool ctrl = io.KeyCtrl || io.KeySuper;
        uint16_t keys = 0;
        keys |= pressed(ImGuiKey_LeftArrow) ? kTextKeyLeft : 0;
        keys |= pressed(ImGuiKey_RightArrow) ? kTextKeyRight : 0;
        keys |= pressed(ImGuiKey_Home) ? kTextKeyHome : 0;
        keys |= pressed(ImGuiKey_End) ? kTextKeyEnd : 0;
        keys |= pressed(ImGuiKey_Backspace) ? kTextKeyBackspace : 0;
        keys |= pressed(ImGuiKey_Delete) ? kTextKeyDelete : 0;
        keys |= ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ? kTextKeyEnter : 0;
        keys |= ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? kTextKeyEscape : 0;
        keys |= ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false) ? kTextKeySelectAll : 0;
        keys |= ctrl && ImGui::IsKeyPressed(ImGuiKey_C, false) ? kTextKeyCopy : 0;
        keys |= ctrl && ImGui::IsKeyPressed(ImGuiKey_X, false) ? kTextKeyCut : 0;
        keys |= io.KeyShift ? kTextKeyShift : 0;
        keys |= ctrl ? kTextKeyWord : 0;
        game.pasted[0] = '\0';
        if (ctrl && pressed(ImGuiKey_V))
        {
            keys |= kTextKeyPaste;
            if (const char* text = ImGui::GetClipboardText())
                std::snprintf(game.pasted, sizeof(game.pasted), "%s", text);
        }
        game.textKeys = keys;
    }
}
