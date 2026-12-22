// RayEngine - the player (game builds GB2, docs/plans/game-build.md): a project's game without the
// editor. Drawn over the Viewer's picture with Dear ImGui: the splash while the game loads (every
// build shows it), then the game with the mouse and keys its own (Esc too). No menu of the engine's:
// the game's own UI quits and sets its graphics (ray::Game::Quit, ray::Graphics; 2026-10-27).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/app/imgui_renderer.h>

#include <memory>

namespace ray
{
    class Viewer;
    struct Options;

    class Player : public donut::app::ImGui_Renderer
    {
    public:
        Player(donut::app::DeviceManager* deviceManager, Viewer& viewer, const Options& options);
        bool Init();
        // The display scale reported: the framework resets the style then; the player's is applied again.
        void DisplayScaleChanged(float scaleX, float scaleY) override;
        void ApplyStyle();

        // The splash's shortest showing, seconds (it stays longer while the game loads).
        static constexpr double kSplashSeconds = 2.5;

        void Animate(float elapsedSeconds) override;
        bool MousePosUpdate(double x, double y) override;
        bool MouseButtonUpdate(int button, int action, int mods) override;

    protected:
        void buildUI() override;

    private:
        void DrawSplash();
        void SetCaptured(bool captured);
        void GatherInput();

        Viewer& m_viewer;
        const Options& m_options;
        float m_scale = 1.f;
        std::shared_ptr<donut::app::RegisteredFont> m_font;
        std::shared_ptr<donut::app::RegisteredFont> m_titleFont;
        double m_clock = 0.0;               // seconds since the player started
        bool m_started = false;             // the game is playing (past the splash)
        bool m_firstFrames = true;          // the splash kept until its first scene settles
        bool m_paused = false;              // (while the window hasn't the focus)
        bool m_captured = false;            // the mouse is the game's: hidden, held at the window's centre
        double m_lockedAtX = 0.0, m_lockedAtY = 0.0;
        float m_lookX = 0.f, m_lookY = 0.f; // the mouse's movement this frame, pixels
        bool m_focused = true;
    };
}
