// RayEngine - the game UI's controls while playing (docs/plans/ui.md, U3a): which one the pointer is
// over (the topmost thing drawn under it, and the control it's part of: a Button's own text counts as
// the Button), pressing, clicking, flipping a Toggle, dragging a Slider. Reads the boxes the last frame
// laid out (ui/UiScene's UiDrawList) and writes each control's UiControlState, and a Toggle's or
// Slider's value when the player changes it, for the game's code to read this frame (include/rayengine/
// Ui.h). No GPU: tested on its own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Flecs.h"

#include <string>
#include <cstdint>

namespace ray
{
    struct UiDrawList;

    // The pointer this frame, in the pixels the UI was laid out in.
    struct UiPointer
    {
        bool over = false;      // over the game's picture (not another panel, not locked)
        float x = 0.f, y = 0.f;
        bool held = false;      // the left button down now
        bool pressed = false;   // went down this frame
        bool moved = false;     // moved this frame (the focus look goes until the keys or a controller are used)
        float scroll = 0.f;     // the wheel's steps this frame (positive: away from you, the contents come down)
    };

    // The keyboard's and controllers' say this frame (U3b), while the cursor is free: which way focus
    // moves (the arrows, the d-pad, a flick of the left stick: one step per press), and pressing the
    // focused control (Enter, A).
    struct UiNavigation
    {
        int x = 0, y = 0;       // -1 left / up, 1 right / down
        bool press = false;
        bool held = false;      // Enter or A down now (or pressed this frame): the pressed control looks pressed
        // The way held down now (the arrows, the d-pad, the left stick pushed over): after a moment
        // it steps again and again, as a held key types (2026-11-16).
        int heldX = 0, heldY = 0;
        // U5a, a Scroll View's: the right stick (-1 to 1; right and down positive) and Page Up (-1) or
        // Page Down (1), Home (-2) or End (2).
        float scrollX = 0.f, scrollY = 0.f;
        int page = 0;
    };

    // What was typed this frame, for a Text Field (U6b). The characters and the editing keys come with
    // the system's own key repeat (a held Backspace keeps erasing); `shift` and `word` (Ctrl) are held
    // now. `pasted`: the clipboard's text, when `paste`.
    struct UiTyping
    {
        std::u32string typed;
        bool left = false, right = false, home = false, end = false, backspace = false, erase = false;
        bool enter = false, escape = false, selectAll = false, copy = false, cut = false, paste = false;
        bool shift = false, word = false;
        std::string pasted;
    };

    // A direction held: its first repeat after this long, then one every so often (seconds).
    inline constexpr float kUiRepeatDelay = 0.4f;
    inline constexpr float kUiRepeatEvery = 0.1f;

    class UiInteraction
    {
    public:
        // One frame: the pointer against `drawn`'s boxes (last frame's layout), each control's state
        // written (UiControlState on its entity: hovered, held, clicked and changed this frame).
        // `seconds` since the last Update eases the controls' looks (UiControlState's amounts); 0 sets them
        // straight to their states.
        void Update(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, const UiNavigation& navigation = {},
            float seconds = 0.f, const UiTyping& typing = {});
        // Play stopped or started: nothing pressed, every state let go.
        void Reset(flecs::world& world);

        // The control under the pointer last Update (0: none), and the one pressed on (0: none).
        [[nodiscard]] flecs::entity_t Hovered() const { return m_hovered; }
        [[nodiscard]] flecs::entity_t PressedOn() const { return m_pressedOn; }
        // The control the keys and controllers act on (0: none yet), and whether its look shows.
        [[nodiscard]] flecs::entity_t Focused() const { return m_focused; }
        [[nodiscard]] bool FocusShown() const { return m_focusShown; }
        // The Text Field being typed into (0: none). While there is one, the keys are its: the game's
        // code shouldn't act on them (the viewer keeps them from it).
        [[nodiscard]] flecs::entity_t Editing() const { return m_editing; }
        // Text the player copied or cut from a Text Field since last asked (for the clipboard); false: none.
        bool TakeCopied(std::string& text);
        // The Scroll View whose bar's handle is being dragged (0: none).
        [[nodiscard]] flecs::entity_t ScrollHeld() const { return m_scrollHeld; }

    private:
        void Navigate(flecs::world& world, const UiDrawList& drawn, const UiNavigation& navigation);
        // The Scroll Views (U5a): the wheel, a bar's handle dragged, the right stick and the page keys;
        // then each one's glide and spring. True while a handle is held (the pointer is its alone).
        bool Scroll(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, const UiNavigation& navigation, float seconds);
        // The focused control scrolled into sight, in every Scroll View it is inside.
        void BringIntoView(flecs::world& world, const UiDrawList& drawn, flecs::entity_t control);

        flecs::entity_t m_hovered = 0;
        flecs::entity_t m_pressedOn = 0;
        flecs::entity_t m_focused = 0;
        // A Text Field's typing (U6b): begun by a click or by Enter or A on the focused one; this
        // frame's keys applied; ended by Enter (submitted), Esc (what it held put back) or a click elsewhere.
        void Type(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, flecs::entity_t under, bool pressFocused,
            const UiTyping& typing, float seconds);
        void StopEditing(flecs::world& world, bool putBack);
        flecs::entity_t m_editing = 0;
        bool m_selecting = false;             // dragging a selection with the pointer
        std::string m_copied;
        bool m_hasCopied = false;
        int m_repeatX = 0, m_repeatY = 0;     // the way held, repeating
        float m_repeatIn = 0.f;               // seconds until its next step
        flecs::entity_t m_scrollHeld = 0;     // the Scroll View whose handle is being dragged
        bool m_scrollHeldAcross = false;      // its bottom bar's (else its right one's)
        float m_scrollGrab = 0.f;             // where on the handle it was taken, pixels from its start
        flecs::entity_t m_keyPressedOn = 0;   // pressed with Enter or A, looking pressed while it's held
        bool m_focusShown = false;
    };

    // The control `entity` is part of: itself, or the nearest above it with a Button, Toggle or Slider
    // (0: none, or it's under a Screen first).
    flecs::entity_t UiControlOf(flecs::entity entity);
    // Whether a control can be used by the player now (its Interactable).
    bool UiInteractable(flecs::entity control);
}
