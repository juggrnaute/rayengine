// RayEngine - the editor's play mode (gameplay G1, G2) and the Fly tool. Playing runs the
// project's systems (play/GameRuntime) with the mouse and keys captured for them, through the
// editor's camera; Stop puts back what they changed. The Fly tool flies the camera
// (play/NoclipCamera) while editing; play mode flew it too until 2026-10-20 .
// Copyright (c) 2026 RayEngine contributors.

#include "editor/PlayCapture.h"
#include "editor/Editor.h"

#include "Viewer.h"
#include "editor/EditorTheme.h"
#include "play/GameKeys.h"
#include "project/AssetFiles.h"

#include <rayengine/Input.h>

#include <donut/core/log.h>

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace donut;
using namespace donut::math;

namespace ray
{
    bool Editor::MouseButtonUpdate(int button, int action, int mods)
    {
        // The left button over the game: its own, whatever Control does elsewhere on a Mac.
        if (button != GLFW_MOUSE_BUTTON_LEFT || !m_playing || !(m_captured || m_viewportHovered))
            return ImGui_Renderer::MouseButtonUpdate(button, action, mods);
        AddGameMouseButton(button, action == GLFW_PRESS);
        return ImGui::GetIO().WantCaptureMouse;
    }

    void Editor::StartPlay()
    {
        if (m_playing || !CanPlay() || m_drag != Drag::None || m_gizmoDragging)
            return;
        // Code that doesn't build: said here, not while it's being written (2026-11-03).
        if (m_viewer.CodeBroken())
        {
            log::warning("Can't play: the project's code has errors (listed above). Fix them and save.");
            m_openCodeBroken = true;
            return;
        }
        SetFlyTool(false);
        m_playing = true;
        m_playGeneration = m_sceneGeneration;
        m_playErrorsBefore = m_console.Count(ConsoleLog::Level::Error);
        m_consoleRaised = false;
        // Brushes and the outline belong to editing.
        SetScatterTool(false);
        SetSculptTool(false);
        m_outlineBeforePlay = m_viewer.OutlineEnabled();
        m_viewer.SetOutlineEnabled(false);
        // The game looks through the editor's camera, as it is (play mode no longer flies: the author,
        // 2026-10-20, now that the Fly tool does; a project's own camera comes later). Kept, for
        // Stop to put back if anything moves it.
        m_cameraBeforePlay = m_viewer.Camera();
        m_captureRequested = true;
        m_captureLook = float2(0.f);
        // The project's systems start running (play/GameRuntime).
        m_viewer.BeginPlay();
    }

    void Editor::StopPlay()
    {
        if (!m_playing)
            return;
        m_playing = false;
        m_captured = false;
        m_captureRequested = false;
        m_viewer.EndPlay();   // everything the game changed put back
        // The Inspector showed the running game's values (and changed them): the scene's again.
        m_inspectedKey[0] = ~uint64_t(0);
        m_placementKey[0] = ~uint64_t(0);
        m_viewer.SetOutlineEnabled(m_outlineBeforePlay);
        // The editor's camera as it was, unless another scene has opened meanwhile (it placed its own);
        // back from scenes the game loaded, as it was too.
        if (m_playGeneration == m_sceneGeneration || m_viewer.PlayingAnotherScene())
        {
            // Its place, not its lens: the lens is the one the picture is drawn with, which EndPlay
            // put back. Play from a Camera's view (Look Through) kept that Camera's lens in the copy,
            // so after Stop the colliders, the gizmo and clicks were worked out with another field of
            // view than the picture: the collider beside the character (2026-11-10).
            const float lens = m_viewer.Camera().verticalFovDegrees;
            m_viewer.Camera() = m_cameraBeforePlay;
            m_viewer.Camera().verticalFovDegrees = lens;
        }
    }

    void Editor::SetFlyTool(bool on)
    {
        if (on == m_flyTool || (on && (m_playing || m_drag != Drag::None || m_gizmoDragging)))
            return;
        m_flyTool = on;
        m_captureRequested = on;
        if (!on)
        {
            m_captured = false;
            return;
        }
        SetScatterTool(false);
        SetSculptTool(false);
        // Fly on from where the camera is; the tool that was chosen comes back after.
        m_noclip.Place(m_viewer.Camera().Position(), m_viewer.Camera().Forward());
        m_captureLook = float2(0.f);
    }

    void Editor::UpdateFlying(const ImVec2& origin, const ImVec2& size)
    {
        if (!m_playing && !m_flyTool)
            return;
        if (m_playing && (!CanPlay() || m_playGeneration != m_sceneGeneration))
        {
            StopPlay();   // prefab mode opened, or the scene closed or changed
            return;
        }
        const ImGuiIO& io = ImGui::GetIO();

        // Taking and freeing the mouse. The Fly tool takes it. Playing, the game decides (ray::Input::
        // SetCursor; 2026-11-12: "it should just be 100% handled by gameplay code"): locked,
        // the editor takes it as the Fly tool does (Esc, or the window losing focus, frees it; a click
        // in the Scene takes it again; the game locking it again takes it while the Scene has focus);
        // free (as the game starts), nothing is taken: the game has the keys while the Scene panel has
        // focus and the pointer while it's over it. The Fly tool just ends, leaving the camera where it
        // flew to.
        const bool gameLocks = m_playing && m_viewer.GameCursorLocked();
        if (gameLocks && !m_gameLockedBefore && m_viewportFocused)
            m_captureRequested = true;   // (locked again: a menu closed)
        m_gameLockedBefore = gameLocks;
        if (m_captured && m_playing && !gameLocks)
            m_captured = false;   // (the game freed it: a menu opened)
        bool freedByEscape = false;
        if (m_captured && (!m_focused || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
        {
            freedByEscape = m_playing && m_focused;   // (Esc, not the window losing focus: the game still gets this Esc, PlayCapture.h)
            m_captured = false;
            if (m_flyTool)
            {
                SetFlyTool(false);
                return;
            }
        }
        else if (!m_captured && m_focused && (m_flyTool || gameLocks)
            && (m_captureRequested || (m_playing && m_viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))))
        {
            m_captured = true;
            // Held at the Scene's centre, so ImGui sees the mouse over the Scene the whole time
            // (no panel under it reacts), and the cursor reappears there when freed. Whole pixels:
            // the cursor can only be put on one, and a half-pixel lock read back as movement every
            // frame, a slow drift upwards (2026-10-19).
            m_captureAtX = std::floor(origin.x + size.x * 0.5f);
            m_captureAtY = std::floor(origin.y + size.y * 0.5f);
            m_captureLook = float2(0.f);
            ImGui::SetWindowFocus();   // the Scene: a text field that had focus lets go of the keys
        }
        if (m_captured || m_flyTool || !m_playing)
            m_captureRequested = false;   // (playing with the cursor free: kept, for when the game locks it)

        NoclipCamera::Input input;
        if (m_captured && m_flyTool)
        {
            auto key = [](ImGuiKey a, ImGuiKey b = ImGuiKey_None) {
                return ImGui::IsKeyDown(a) || (b != ImGuiKey_None && ImGui::IsKeyDown(b)) ? 1.f : 0.f;
            };
            input.look = m_captureLook;
            input.forward = key(ImGuiKey_W, ImGuiKey_UpArrow) - key(ImGuiKey_S, ImGuiKey_DownArrow);
            input.right = key(ImGuiKey_D, ImGuiKey_RightArrow) - key(ImGuiKey_A, ImGuiKey_LeftArrow);
            input.up = std::min(1.f, key(ImGuiKey_Space) + key(ImGuiKey_E)) - std::min(1.f, key(kLeftControl, kRightControl) + key(ImGuiKey_Q));
            input.fast = io.KeyShift;
            input.scroll = io.MouseWheel;
        }
        // The game's input: the keyboard while the game has it (captured, or the cursor free and the
        // Scene panel focused); the mouse while captured, or free over the Scene; nothing otherwise.
        if (m_playing)
        {
            PlayInput game;
            const bool keys = GameHasKeys(m_captured, freedByEscape, gameLocks, m_viewportFocused);
            const bool mouse = m_captured || (!gameLocks && m_viewportHovered);
            game.captured = keys;
            if (keys)
                for (size_t k = 1; k < std::size(kGameKeys); ++k)
                {
                    game.keysHeld[k] = ImGui::IsKeyDown(kGameKeys[k]) ? 1 : 0;
                    game.keysPressed[k] = ImGui::IsKeyPressed(kGameKeys[k], false) ? 1 : 0;
                }
            if (keys)
                FillTextInput(game);   // (UI U6b: what was typed, for a Text Field)
            if (mouse)
            {
                for (int b = 0; b < 3; ++b)
                {
                    game.buttonsHeld[b] = ImGui::IsMouseDown(b) ? 1 : 0;
                    game.buttonsPressed[b] = ImGui::IsMouseClicked(b) ? 1 : 0;
                }
                game.mouseX = m_captured ? m_captureLook.x : io.MouseDelta.x;
                game.mouseY = m_captured ? m_captureLook.y : io.MouseDelta.y;
                game.scroll = io.MouseWheel;
            }
            if (!gameLocks && m_viewportHovered && size.x > 0.f && size.y > 0.f)
            {
                game.pointerU = std::clamp((io.MousePos.x - origin.x) / size.x, 0.f, 1.f);
                game.pointerV = std::clamp((io.MousePos.y - origin.y) / size.y, 0.f, 1.f);
            }
            m_viewer.SetPlayInput(game);
            // (UI U6b: what the player copied or cut from a Text Field goes to the clipboard.)
            if (std::string copied; m_viewer.TakeUiCopied(copied))
                ImGui::SetClipboardText(copied.c_str());
        }
        m_captureLook = float2(0.f);
        if (!m_flyTool)
            return;   // (playing: the camera stays; the mouse and keys are the game's)
        m_noclip.Update(input, io.DeltaTime);

        // The renderers read the editor's camera: aim it.
        const float3 eye = m_noclip.Position();
        m_viewer.Camera().LookAt(eye, eye + m_noclip.Forward() * 5.f);
    }

    void Editor::DrawFlyOverlay(const ImVec2& origin, const ImVec2& size)
    {
        // No text over the scene while flying or playing (2026-11-03: the controls are in the
        // Fly tool's and Play's tooltips); playing keeps its frame.
        if (!m_playing)
            return;
        // A frame in the accent colour: this is the game, not the scene being edited.
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float thickness = 2.f * m_scale;
        drawList->AddRect(ImVec2(origin.x + thickness * 0.5f, origin.y + thickness * 0.5f),
            ImVec2(origin.x + size.x - thickness * 0.5f, origin.y + size.y - thickness * 0.5f), kEditorAccent, 0.f, thickness);
    }
}
