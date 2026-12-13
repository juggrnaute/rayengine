// RayEngine - the game UI's Text Field's typing (ui/UiTextEdit.h).
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiTextEdit.h"

#include <algorithm>

namespace ray
{
    namespace
    {
        bool Continues(char c) { return (static_cast<unsigned char>(c) & 0xC0u) == 0x80u; }
        bool IsSpace(char c) { return c == ' ' || c == '\t'; }
    }

    int UiTextPrevious(const std::string& text, int at)
    {
        at = std::clamp(at, 0, int(text.size()));
        if (at == 0)
            return 0;
        --at;
        while (at > 0 && Continues(text[size_t(at)]))
            --at;
        return at;
    }

    int UiTextNext(const std::string& text, int at)
    {
        const int size = int(text.size());
        at = std::clamp(at, 0, size);
        if (at == size)
            return size;
        ++at;
        while (at < size && Continues(text[size_t(at)]))
            ++at;
        return at;
    }

    int UiTextWordLeft(const std::string& text, int at)
    {
        at = std::clamp(at, 0, int(text.size()));
        while (at > 0 && IsSpace(text[size_t(at - 1)]))
            --at;
        while (at > 0 && !IsSpace(text[size_t(at - 1)]))
            --at;
        return at;
    }

    int UiTextWordRight(const std::string& text, int at)
    {
        const int size = int(text.size());
        at = std::clamp(at, 0, size);
        while (at < size && !IsSpace(text[size_t(at)]))
            ++at;
        while (at < size && IsSpace(text[size_t(at)]))
            ++at;
        return at;
    }

    std::string UiUtf8(uint32_t c)
    {
        std::string out;
        if (c < 0x80u)
            out += char(c);
        else if (c < 0x800u)
            out += char(0xC0u | (c >> 6)), out += char(0x80u | (c & 0x3Fu));
        else if (c < 0x10000u)
        {
            if (c >= 0xD800u && c <= 0xDFFFu)
                return {};   // (half of a pair: not a character)
            out += char(0xE0u | (c >> 12)), out += char(0x80u | ((c >> 6) & 0x3Fu)), out += char(0x80u | (c & 0x3Fu));
        }
        else if (c <= 0x10FFFFu)
            out += char(0xF0u | (c >> 18)), out += char(0x80u | ((c >> 12) & 0x3Fu)), out += char(0x80u | ((c >> 6) & 0x3Fu)),
                out += char(0x80u | (c & 0x3Fu));
        return out;
    }

    void UiTextEdit::Clamp()
    {
        const int size = int(text.size());
        caret = std::clamp(caret, 0, size);
        anchor = std::clamp(anchor, 0, size);
        while (caret > 0 && caret < size && Continues(text[size_t(caret)]))
            --caret;
        while (anchor > 0 && anchor < size && Continues(text[size_t(anchor)]))
            --anchor;
    }

    bool UiTextEdit::Insert(const std::string& utf8, UiTextContent content, int mostBytes)
    {
        Clamp();
        const int start = SelectionStart(), end = SelectionEnd();
        std::string next = text.substr(0, size_t(start));
        const std::string after = text.substr(size_t(end));
        bool changed = end != start;
        // A character at a time: taken if the field takes it there and there is room.
        for (int at = 0; at < int(utf8.size());)
        {
            const int to = UiTextNext(utf8, at);
            const std::string one = utf8.substr(size_t(at), size_t(to - at));
            at = to;
            const unsigned char first = static_cast<unsigned char>(one[0]);
            if (first < 0x20u || first == 0x7Fu)
                continue;   // (a line break, a tab, a control character)
            if (content != UiTextContent::Anything)
            {
                const bool digit = one.size() == 1 && one[0] >= '0' && one[0] <= '9';
                const bool minus = one == "-" && next.empty() && (after.empty() || after[0] != '-');
                const bool point = content == UiTextContent::Number && one == "." && next.find('.') == std::string::npos
                    && after.find('.') == std::string::npos;
                if (!digit && !minus && !point)
                    continue;
            }
            if (mostBytes > 0 && int(next.size() + one.size() + after.size()) > mostBytes)
                break;
            next += one;
            changed = true;
        }
        caret = anchor = int(next.size());
        text = next + after;
        return changed;
    }

    bool UiTextEdit::EraseBack(bool word)
    {
        Clamp();
        if (!HasSelection())
            anchor = word ? UiTextWordLeft(text, caret) : UiTextPrevious(text, caret);
        if (!HasSelection())
            return false;
        return Insert("");
    }

    bool UiTextEdit::EraseForward(bool word)
    {
        Clamp();
        if (!HasSelection())
            anchor = word ? UiTextWordRight(text, caret) : UiTextNext(text, caret);
        if (!HasSelection())
            return false;
        return Insert("");
    }

    void UiTextEdit::MoveLeft(bool select, bool word)
    {
        Clamp();
        if (!select && HasSelection())
            caret = anchor = SelectionStart();
        else
        {
            caret = word ? UiTextWordLeft(text, caret) : UiTextPrevious(text, caret);
            if (!select)
                anchor = caret;
        }
    }

    void UiTextEdit::MoveRight(bool select, bool word)
    {
        Clamp();
        if (!select && HasSelection())
            caret = anchor = SelectionEnd();
        else
        {
            caret = word ? UiTextWordRight(text, caret) : UiTextNext(text, caret);
            if (!select)
                anchor = caret;
        }
    }

    void UiTextEdit::MoveTo(int place, bool select)
    {
        caret = place;
        if (!select)
            anchor = place;
        Clamp();
    }

    void UiTextEdit::SelectAll()
    {
        anchor = 0;
        caret = int(text.size());
    }
}
