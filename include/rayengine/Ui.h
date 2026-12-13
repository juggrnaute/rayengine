// RayEngine - the game UI's controls while playing: a Button clicked, a Toggle flipped, a Slider moved.
// Get one as any component: `self.Get<ray::Button>()`, a system's `ray::Slider&` parameter, or
// `ray::Find<ray::Button>()`. Their settings are fields (a Toggle's `on`, a Slider's `value`, any
// control's `interactable`): read them, and set them (the game's own changes don't count as Changed).
// What the player did is read as it is for keys: true for the one frame it happened, no events to wire.
// The pointer works them while the cursor is free; so do the keys and controllers: the arrows, the
// d-pad or the left stick move focus to the nearest control that way, Enter or A presses it (a Slider
// takes left and right as its value), and Input::Back() is Esc or B, for closing a menu.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/detail/Api.h"

#include <cstdint>

namespace ray::detail
{
    // What the player is doing to a control this frame (EngineApi::uiState's bits: 1 hovered, 2 held,
    // 4 clicked, 8 changed, 16 focused, 32 a Text Field typed into, 64 its Enter).
    inline uint32_t UiState(uint64_t object) { return object != 0 && g_api ? g_api->uiState(g_api->engine, object) : 0u; }
}

namespace ray
{
    // A Button: Clicked() the frame the player lets go of it, pressed on it (the mouse's left button).
    struct Button : detail::ButtonFields
    {
        // Let go of, pressed on it: true for one frame, as Input::Pressed is.
        bool Clicked() const { return (detail::UiState(rayObject) & 4u) != 0; }
        // The pointer is over it (and nothing on top of it).
        bool Hovered() const { return (detail::UiState(rayObject) & 1u) != 0; }
        // Pressed and still held: the pointer still on it, or Enter or A still down.
        bool Held() const { return (detail::UiState(rayObject) & 2u) != 0; }
        // The keys' or a controller's: the one Enter or A would press (it shows a ring).
        bool Focused() const { return (detail::UiState(rayObject) & 16u) != 0; }
    };

    // A Toggle: its `on` field is whether it's ticked. Changed() the frame the player flipped it.
    struct Toggle : detail::ToggleFields
    {
        // Flipped by the player this frame (its `on` already the new one).
        bool Changed() const { return (detail::UiState(rayObject) & 8u) != 0; }
        // The pointer is over it (and nothing on top of it).
        bool Hovered() const { return (detail::UiState(rayObject) & 1u) != 0; }
        // The keys' or a controller's: the one Enter or A would flip (it shows a ring).
        bool Focused() const { return (detail::UiState(rayObject) & 16u) != 0; }
    };

    // A Slider: its `value` field, between `minimum` and `maximum`. Changed() each frame the player
    // moved it (dragging: every frame it moved).
    struct Slider : detail::SliderFields
    {
        // Moved by the player this frame (its `value` already the new one).
        bool Changed() const { return (detail::UiState(rayObject) & 8u) != 0; }
        // The pointer is over it (and nothing on top of it).
        bool Hovered() const { return (detail::UiState(rayObject) & 1u) != 0; }
        // Being dragged by the player.
        bool Held() const { return (detail::UiState(rayObject) & 2u) != 0; }
        // The keys' or a controller's: left and right move it (it shows a ring).
        bool Focused() const { return (detail::UiState(rayObject) & 16u) != 0; }
    };

    // A Text Field: its `text` field is what it holds (up to 63 bytes). The player types into it after
    // clicking it, or pressing Enter or A while it has focus. While it is typed into, the keyboard is
    // its alone: Input::Held and Pressed say nothing, so letters typed don't also move the player.
    struct TextField : detail::TextFieldFields
    {
        // Its text was changed by the player this frame (`text` already the new one).
        bool Changed() const { return (detail::UiState(rayObject) & 8u) != 0; }
        // Enter was pressed while it was typed into, this frame: the text is meant (a name confirmed, a
        // chat line sent). Esc instead puts back what it held and is not Submitted.
        bool Submitted() const { return (detail::UiState(rayObject) & 64u) != 0; }
        // Being typed into now (its caret shows).
        bool Editing() const { return (detail::UiState(rayObject) & 32u) != 0; }
        // The pointer is over it (and nothing on top of it).
        bool Hovered() const { return (detail::UiState(rayObject) & 1u) != 0; }
        // The keys' or a controller's: the one Enter or A would start typing into (it shows a ring).
        bool Focused() const { return (detail::UiState(rayObject) & 16u) != 0; }
    };

    // (The engine's: what a Button is, for Get<Button>.)
    inline detail::ComponentDesc* RayComponentDesc(Button*) { return &detail::ButtonFields_rayDesc; }
    // (The engine's: what a Toggle is, for Get<Toggle>.)
    inline detail::ComponentDesc* RayComponentDesc(Toggle*) { return &detail::ToggleFields_rayDesc; }
    // (The engine's: what a Slider is, for Get<Slider>.)
    inline detail::ComponentDesc* RayComponentDesc(Slider*) { return &detail::SliderFields_rayDesc; }
    // (The engine's: what a Text Field is, for Get<TextField>.)
    inline detail::ComponentDesc* RayComponentDesc(TextField*) { return &detail::TextFieldFields_rayDesc; }
    // (Checked: nothing added to a Text Field's fields but calls.)
    static_assert(sizeof(TextField) == sizeof(detail::TextFieldFields), "a Text Field is its fields, and calls");
    // (Checked: nothing added to a Button's fields but calls.)
    static_assert(sizeof(Button) == sizeof(detail::ButtonFields), "a Button is its fields, and calls");
    // (Checked: nothing added to a Toggle's fields but calls.)
    static_assert(sizeof(Toggle) == sizeof(detail::ToggleFields), "a Toggle is its fields, and calls");
    // (Checked: nothing added to a Slider's fields but calls.)
    static_assert(sizeof(Slider) == sizeof(detail::SliderFields), "a Slider is its fields, and calls");
}
