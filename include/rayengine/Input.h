// RayEngine - the keyboard, mouse and game controllers while playing, and the cursor. The cursor is
// the game's to decide (SetCursor): free (shown, moving: the default, for menus and pointing games) or
// locked (hidden and held: the mouse turns the camera). In the editor the game has the keyboard and
// mouse while the Scene panel has focus (free: a click on another panel gives them back; locked: Esc
// does), otherwise every key reads as up, so typing in a panel never moves the player. Game
// controllers are the game's all the time it plays. Nothing to set up: plug a controller in.
#pragma once

#include "rayengine/Math.h"
#include "rayengine/detail/Api.h"

namespace ray
{
    // A key, by what's printed on it (a US layout's positions).
    enum class Key : unsigned char
    {
        None = 0,
        A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
        Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
        Space, Enter, Escape, Tab, Backspace,
        LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt,
        Up, Down, Left, Right,
        F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
        PageUp, PageDown, Home, End,
        Count
    };

    // How the game has the cursor (Input::SetCursor).
    enum class Cursor : unsigned char
    {
        // Shown and moving: the pointer clicks the game's UI (and whatever else the game uses it for).
        Free = 0,
        // Hidden and held where it is: the mouse's movement (MouseMove) turns the camera.
        Locked = 1,
    };

    // A mouse button.
    enum class MouseButton : unsigned char
    {
        Left = 0,
        Right = 1,
        Middle = 2,
    };

    // A game controller's button, by the names on an Xbox controller; any common controller works
    // (PlayStation, Switch Pro and most others), its buttons in the same places.
    enum class GamepadButton : unsigned char
    {
        A = 0,          // the bottom face button (Cross on PlayStation, B on Switch)
        B,              // the right face button (Circle; A on Switch)
        X,              // the left face button (Square; Y on Switch)
        Y,              // the top face button (Triangle; X on Switch)
        LeftBumper,     // the shoulder button over the left trigger (L1)
        RightBumper,    // (R1)
        View,           // the small button left of centre (Share or Create on PlayStation, - on Switch)
        Menu,           // the small button right of centre (Options; + on Switch): pausing
        LeftStick,      // the left stick pressed in (L3)
        RightStick,     // the right stick pressed in (R3)
        Up,             // the d-pad's
        Down,
        Left,
        Right,
        LeftTrigger,    // the left trigger pressed past halfway, as a button (L2); Input::LeftTrigger for how far
        RightTrigger,   // (R2)
        Count
    };

    namespace Input
    {
        // Whether the key is down now (held: true every frame until it's let go).
        inline bool Held(Key key) { return detail::g_api && detail::g_api->frame->keysHeld[static_cast<unsigned char>(key)] != 0; }
        // Whether the key went down this frame (true for one frame per press: for jumping, using, toggling).
        inline bool Pressed(Key key) { return detail::g_api && detail::g_api->frame->keysPressed[static_cast<unsigned char>(key)] != 0; }
        // Whether the mouse button is down now.
        inline bool Held(MouseButton button) { return detail::g_api && detail::g_api->frame->buttonsHeld[static_cast<unsigned char>(button)] != 0; }
        // Whether the mouse button went down this frame.
        inline bool Pressed(MouseButton button) { return detail::g_api && detail::g_api->frame->buttonsPressed[static_cast<unsigned char>(button)] != 0; }
        // How far the mouse moved this frame, in pixels (x right, y down). Multiply by a sensitivity
        // (degrees per pixel) to turn something; don't multiply by Time::Delta (it's already per frame).
        inline Vec2 MouseMove() { return detail::g_api ? Vec2{ detail::g_api->frame->mouseX, detail::g_api->frame->mouseY } : Vec2{}; }
        // Scroll wheel steps this frame (positive: away from you).
        inline float Scroll() { return detail::g_api ? detail::g_api->frame->scroll : 0.f; }
        // Whether the game has the mouse and keyboard now (in the editor: the Scene panel has them).
        inline bool Captured() { return detail::g_api && detail::g_api->frame->inputCaptured != 0; }
        // Locks the cursor (hidden, held: for looking around) or frees it (shown: for menus). Free
        // when the game starts: a game that looks around with the mouse locks it as it starts, and
        // frees it for its menus. Any time; it stays as set until set again.
        inline void SetCursor(Cursor cursor)
        {
            if (detail::g_api)
                detail::g_api->setCursor(detail::g_api->engine, cursor == Cursor::Locked ? 1 : 0);
        }
        // How the cursor is now.
        inline Cursor GetCursor() { return detail::g_api && detail::g_api->frame->cursorLocked != 0 ? Cursor::Locked : Cursor::Free; }
        // Where the pointer is over the game's picture, in pixels from its top-left (x right, y down);
        // { -1, -1 } while it's somewhere else (another panel, outside the window) or locked.
        inline Vec2 Pointer() { return detail::g_api ? Vec2{ detail::g_api->frame->pointerX, detail::g_api->frame->pointerY } : Vec2{ -1.f, -1.f }; }

        // Game controllers: `pad` 0 is the first connected (the default), up to 3 the fourth; the
        // others read as nothing connected.

        // Whether a controller is connected there.
        inline bool GamepadConnected(int pad = 0)
        {
            return detail::g_api && pad >= 0 && pad < 4 && (detail::g_api->frame->padsConnected >> pad & 1u) != 0;
        }
        // Whether the controller's button is down now (false with none connected).
        inline bool Held(GamepadButton button, int pad = 0)
        {
            return GamepadConnected(pad) && button < GamepadButton::Count &&
                   detail::g_api->frame->padHeld[pad][static_cast<unsigned char>(button)] != 0;
        }
        // Whether it went down this frame (true for one frame per press).
        inline bool Pressed(GamepadButton button, int pad = 0)
        {
            return GamepadConnected(pad) && button < GamepadButton::Count &&
                   detail::g_api->frame->padPressed[pad][static_cast<unsigned char>(button)] != 0;
        }
        // The left stick: x right, y up (pushed away from you), each -1 to 1, never longer than 1; exactly
        // (0, 0) at rest (a small dead zone is taken off, the same in every direction). Multiply by
        // Time::Delta for a speed, as with keys.
        inline Vec2 LeftStick(int pad = 0)
        {
            return GamepadConnected(pad) ? Vec2{ detail::g_api->frame->padAxes[pad][0], detail::g_api->frame->padAxes[pad][1] } : Vec2{};
        }
        // The right stick, the same way: usually looking around (degrees a second times Time::Delta, not
        // the mouse's degrees per pixel).
        inline Vec2 RightStick(int pad = 0)
        {
            return GamepadConnected(pad) ? Vec2{ detail::g_api->frame->padAxes[pad][2], detail::g_api->frame->padAxes[pad][3] } : Vec2{};
        }
        // How far the left trigger is pulled: 0 let go, 1 all the way.
        inline float LeftTrigger(int pad = 0) { return GamepadConnected(pad) ? detail::g_api->frame->padAxes[pad][4] : 0.f; }
        // How far the right trigger is pulled.
        inline float RightTrigger(int pad = 0) { return GamepadConnected(pad) ? detail::g_api->frame->padAxes[pad][5] : 0.f; }

        // Which way the player wants to walk, from whichever they use: W A S D or the arrow keys, and the
        // first controller's left stick. x right, y forward, never longer than 1 (keys give 1, a stick
        // part way less: walking slowly). Turn it by the camera's or the player's facing to move.
        inline Vec2 Move()
        {
            Vec2 keys{ (Held(Key::D) || Held(Key::Right) ? 1.f : 0.f) - (Held(Key::A) || Held(Key::Left) ? 1.f : 0.f),
                (Held(Key::W) || Held(Key::Up) ? 1.f : 0.f) - (Held(Key::S) || Held(Key::Down) ? 1.f : 0.f) };
            const Vec2 stick = LeftStick();
            Vec2 move{ keys.x + stick.x, keys.y + stick.y };
            const float length2 = move.x * move.x + move.y * move.y;
            if (length2 > 1.f)
            {
                const float scale = 1.f / std::sqrt(length2);
                move = { move.x * scale, move.y * scale };
            }
            return move;
        }

        // Back: Esc or a controller's B pressed this frame, for closing a menu (or opening the pause menu).
        inline bool Back() { return Pressed(Key::Escape) || Pressed(GamepadButton::B); }
    }
}
