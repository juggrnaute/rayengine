// RayEngine - the game UI's Text Field (docs/plans/ui.md, U6b): the typing itself. A line of text
// (UTF-8), a caret and a selection, and what the keys do to them. Places are bytes of the text, always
// between whole characters. No ECS, no GPU, no fonts.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>

namespace ray
{
    // What a Text Field takes: anything, a whole number (digits, a minus first), or a number (those
    // and one point).
    enum class UiTextContent : uint8_t { Anything, WholeNumber, Number };

    struct UiTextEdit
    {
        std::string text;
        int caret = 0;    // where typing goes
        int anchor = 0;   // the selection's other end (== caret: nothing selected)

        [[nodiscard]] bool HasSelection() const { return caret != anchor; }
        [[nodiscard]] int SelectionStart() const { return caret < anchor ? caret : anchor; }
        [[nodiscard]] int SelectionEnd() const { return caret < anchor ? anchor : caret; }
        [[nodiscard]] std::string Selected() const { return text.substr(size_t(SelectionStart()), size_t(SelectionEnd() - SelectionStart())); }

        // Types `utf8` over the selection, at the caret: only what `content` takes, no line breaks or
        // control characters, and no more than fits in `mostBytes` (0: any; whole characters only).
        // True if the text changed.
        bool Insert(const std::string& utf8, UiTextContent content = UiTextContent::Anything, int mostBytes = 0);
        // Backspace and Delete: the selection, else the character (or with `word`, the word) before or
        // after the caret. True if the text changed.
        bool EraseBack(bool word = false);
        bool EraseForward(bool word = false);
        // The arrows: a character (or a word) left or right; with `select`, the selection grows from
        // where it started; without, a selection collapses to its end that way.
        void MoveLeft(bool select, bool word = false);
        void MoveRight(bool select, bool word = false);
        void MoveTo(int place, bool select);   // Home (0), End (the text's size), a click
        void SelectAll();
        // Caret and anchor kept inside the text, between whole characters (after the text was set from elsewhere).
        void Clamp();
    };

    // The place before or after `at` (between whole UTF-8 characters), and a word's start or end.
    int UiTextPrevious(const std::string& text, int at);
    int UiTextNext(const std::string& text, int at);
    int UiTextWordLeft(const std::string& text, int at);
    int UiTextWordRight(const std::string& text, int at);
    // A character (Unicode) as UTF-8 ("" for one that isn't valid).
    std::string UiUtf8(uint32_t character);
}
