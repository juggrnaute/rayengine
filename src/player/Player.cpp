// RayEngine - the player: splash, the game's input.
// Copyright (c) 2026 RayEngine contributors.

#include "player/Player.h"
#include "project/ThirdParty.h"
#include "TrademarkText.h"

#include "Viewer.h"
#include "WindowDevice.h"
#include "play/GameKeys.h"
#include "play/GameRuntime.h"
#include "Options.h"
#include "project/AssetMeta.h"

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>

using namespace donut;

namespace ray
{
    Player::Player(app::DeviceManager* deviceManager, Viewer& viewer, const Options& options)
        : ImGui_Renderer(deviceManager), m_viewer(viewer), m_options(options)
    {
    }

    bool Player::Init()
    {
        if (!ImGui_Renderer::Init(m_viewer.GetShaderFactory()))
            return false;
        float scaleX = 1.f, scaleY = 1.f;
        GetDeviceManager()->GetDPIScaleInfo(scaleX, scaleY);
        m_scale = std::max(scaleX, 1.f);
        // (Made at this size times the display's scale, a whole number of pixels: main's explicit scaling.)
        const float fontSize = std::round(17.f * scaleX) / scaleX;
        m_font = CreateFontFromFile(*m_viewer.RootFs(), "/assets/fonts/Inter-Regular.ttf", fontSize);
        m_titleFont = CreateFontFromFile(*m_viewer.RootFs(), "/assets/fonts/Inter-SemiBold.ttf", fontSize);
        ImGui::GetIO().IniFilename = nullptr;   // (nothing of the player's windows is remembered)
        ApplyStyle();
        return true;
    }

    void Player::ApplyStyle()
    {
        ImGui::GetStyle() = ImGuiStyle();
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(m_scale);
        ImGui::GetStyle().WindowRounding = 6.f * m_scale;
        ImGui::GetStyle().FrameRounding = 4.f * m_scale;
    }

    void Player::DisplayScaleChanged(float scaleX, float scaleY)
    {
        ImGui_Renderer::DisplayScaleChanged(scaleX, scaleY);
        m_scale = std::max(scaleX, 1.f);
        ApplyStyle();
    }

    bool Player::MousePosUpdate(double x, double y)
    {
        if (m_captured)
            return true;   // (measured directly in Animate while the game has the mouse)
        return ImGui_Renderer::MousePosUpdate(x, y);
    }

    bool Player::MouseButtonUpdate(int button, int action, int mods)
    {
        if (button != GLFW_MOUSE_BUTTON_LEFT)
            return ImGui_Renderer::MouseButtonUpdate(button, action, mods);
        AddGameMouseButton(button, action == GLFW_PRESS);
        return ImGui::GetIO().WantCaptureMouse;
    }

    void Player::SetCaptured(bool captured)
    {
        GLFWwindow* window = GetDeviceManager()->GetWindow();
        if (captured == m_captured || !window)
            return;
        m_captured = captured;
        if (captured)
        {
            // Hidden and held at the window's centre; Animate measures how far it moved each frame and
            // puts it back (as the editor's play mode: GLFW's disabled cursor jumps on Windows).
            int width = 0, height = 0;
            glfwGetFramebufferSize(window, &width, &height);   // (in pixels, as the mouse is)
            m_lockedAtX = std::floor(width * 0.5);
            m_lockedAtY = std::floor(height * 0.5);
            HoldCursor(window, m_lockedAtX, m_lockedAtY);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
        }
        else
        {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            ImGui::GetIO().AddMousePosEvent(float(m_lockedAtX), float(m_lockedAtY));
        }
        m_lookX = m_lookY = 0.f;
    }

    void Player::Animate(float elapsedSeconds)
    {
        m_clock += elapsedSeconds;
        GLFWwindow* window = GetDeviceManager()->GetWindow();
        // The window losing focus (Alt+Tab): the game pauses and lets go of the mouse; back in it, the
        // game goes on and takes the mouse again. (No menu of the engine's: 2026-10-27.)
        const bool focused = window && glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0;
        if (m_focused && !focused && m_started && !m_paused)
        {
            m_paused = true;
            m_viewer.SetGamePaused(true);
            SetCaptured(false);
        }
        else if (!m_focused && focused && m_paused)
        {
            m_paused = false;
            m_viewer.SetGamePaused(false);
        }
        m_focused = focused;
        if (m_captured && window)
        {
            double x = 0.0, y = 0.0;
            GetCursor(window, x, y);
            if (x != m_lockedAtX || y != m_lockedAtY)
            {
                m_lookX += float(x - m_lockedAtX);
                m_lookY += float(y - m_lockedAtY);
                SetCursor(window, m_lockedAtX, m_lockedAtY);
            }
        }
        ImGui_Renderer::Animate(elapsedSeconds);
    }

    void Player::GatherInput()
    {
        const ImGuiIO& io = ImGui::GetIO();
        PlayInput game;
        const bool has = !m_paused && m_focused;
        game.captured = has;
        if (has)
        {
            for (size_t k = 1; k < std::size(kGameKeys); ++k)
            {
                game.keysHeld[k] = ImGui::IsKeyDown(kGameKeys[k]) ? 1 : 0;
                game.keysPressed[k] = ImGui::IsKeyPressed(kGameKeys[k], false) ? 1 : 0;
            }
            FillTextInput(game);   // (UI U6b: what was typed, for a Text Field)
            for (int b = 0; b < 3; ++b)
            {
                game.buttonsHeld[b] = ImGui::IsMouseDown(b) ? 1 : 0;
                game.buttonsPressed[b] = ImGui::IsMouseClicked(b) ? 1 : 0;
            }
            game.mouseX = m_captured ? m_lookX : io.MouseDelta.x;
            game.mouseY = m_captured ? m_lookY : io.MouseDelta.y;
            game.scroll = io.MouseWheel;
            // The pointer, while the cursor is free and over the window.
            const ImVec2 at = io.MousePos;
            if (!m_captured && io.DisplaySize.x > 0.f && io.DisplaySize.y > 0.f && at.x >= 0.f && at.y >= 0.f && at.x < io.DisplaySize.x
                && at.y < io.DisplaySize.y)
            {
                game.pointerU = at.x / io.DisplaySize.x;
                game.pointerV = at.y / io.DisplaySize.y;
            }
        }
        m_lookX = m_lookY = 0.f;
        m_viewer.SetPlayInput(game);
        // (UI U6b: what the player copied or cut from a Text Field goes to the clipboard.)
        if (std::string copied; m_viewer.TakeUiCopied(copied))
            ImGui::SetClipboardText(copied.c_str());
    }

    void Player::buildUI()
    {
        if (ImFont* font = m_font ? m_font->GetScaledFont() : nullptr)
            ImGui::PushFont(font, 0.f);
        else
            ImGui::PushFont(nullptr, 0.f);

        // The splash: while the game loads, and for its shortest showing.
        const bool loading = m_viewer.Loading();
        if (!m_started && !loading && !m_viewer.LoadFailed() && m_clock >= kSplashSeconds)
        {
            m_started = true;
            m_viewer.BeginPlay();
            if (!m_viewer.Playing())
                log::error("The game couldn't start (the messages above say why).");
            // From here, errors go to the game's log file, never a box over the game for the player to
            // click away (one a frame would make it unplayable). Loading's still showed one: the game
            // closes after it.
            log::EnableOutputToMessageBox(false);
            SetCaptured(m_focused && m_viewer.GameCursorLocked());
        }
        // (Kept a moment after the start, until the scene settles where the game's camera is: no noisy
        // or half-placed first frames. Settling, in Viewer.h.)
        if (m_started && m_firstFrames && !m_viewer.Settling())
            m_firstFrames = false;
        if (!m_started || m_firstFrames)
            DrawSplash();
        else
        {
            // The game has the keys and mouse while its window has the focus; the cursor is hidden and
            // held only while the game locks it (ray::Input::SetCursor: free as it starts).
            SetCaptured(!m_paused && m_focused && m_viewer.GameCursorLocked());
            GatherInput();
        }
        ImGui::PopFont();
    }

    void Player::DrawSplash()
    {
        // Every build shows it (docs/plans/game-build.md, GB4): the engine's name and the credit its
        // NVIDIA parts ask for. NVIDIA's logo joins it once NVIDIA has approved its use.
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.02f, 0.025f, 1.f));
        ImGui::Begin("##splash", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBringToFrontOnFocus);
        const float fade = float(std::clamp(m_clock / 0.6, 0.0, 1.0));
        auto centred = [&](const char* text, float y, float alpha) {
            const ImVec2 size = ImGui::CalcTextSize(text);
            ImGui::SetCursorPos(ImVec2((viewport->Size.x - size.x) * 0.5f, y));
            ImGui::TextColored(ImVec4(1.f, 1.f, 1.f, alpha * fade), "%s", text);
        };
        ImFont* title = m_titleFont ? m_titleFont->GetScaledFont() : nullptr;
        ImGui::PushFont(title, title ? title->LegacySize * 2.6f : 0.f);
        centred("RayEngine", viewport->Size.y * 0.42f, 1.f);
        ImGui::PopFont();
        // A denoiser plugin's line, where its maker asks for one on a game's splash (render/DenoiserPlugin.h): in its
        // maker's words. None installed: nothing.
        // (Its trademark sign as a raised "TM": the player's font has no such character.)
        {
            const DenoiserPlugin* plugin = LoadedDenoiserPlugin();
            // (Off in the project's Build Settings: the game's developer shows it their own way.)
            const std::string mark = plugin && m_viewer.PluginSplashLine() ? plugin->SplashLine() : std::string();
            const ImVec2 size = CalcTrademarkTextSize(mark);
            if (!mark.empty())
            {
                ImGui::SetCursorPos(ImVec2((viewport->Size.x - size.x) * 0.5f, viewport->Size.y * 0.42f + 70.f * m_scale));
                TextWithTrademark(mark, ImVec4(1.f, 1.f, 1.f, 0.65f * fade));
            }
        }
        const std::string& loadingText = m_viewer.LoadingText();
        if (m_viewer.LoadFailed())
            centred("The game couldn't load (see the log).", viewport->Size.y * 0.85f, 0.8f);
        else if (!loadingText.empty())
        {
            // What it's doing, and for how long: the first start on a graphics card (or after a driver
            // update) waits while the driver prepares the renderer's shaders, a minute or more.
            const double seconds = m_viewer.LoadingStepSeconds();
            const int dots = int(m_clock * 2.0) % 4;
            std::string line = loadingText + std::string(size_t(dots), '.') + std::string(size_t(3 - dots), ' ');
            if (seconds >= 3.0)
                line += "  " + std::to_string(int(seconds)) + " s";
            centred(line.c_str(), viewport->Size.y * 0.85f, 0.45f);
            if (seconds >= 8.0)
                centred("The first start on this graphics card prepares its shaders: this can take a few minutes. Later starts are quick.",
                    viewport->Size.y * 0.85f + 26.f * m_scale, 0.35f);
        }
        ImGui::End();
        ImGui::PopStyleColor();
    }
}
