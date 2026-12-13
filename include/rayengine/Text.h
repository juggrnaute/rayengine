// RayEngine - a short text a component can hold: shown in the Inspector as a text box and saved with
// the scene, as a std::string can't be (a component is plain bytes the engine copies).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstring>
#include <string>

namespace ray
{
    // Up to 63 characters (bytes of UTF-8), kept inside the component itself. As a component field
    // it shows as a text box; longer text is cut short. Read it as `.c_str()` or `.Str()`; set it
    // with `= "words"`.
    struct Text
    {
        // The most it holds, in bytes.
        static constexpr size_t kMost = 63;
        // The text, ended by a zero byte.
        char value[kMost + 1] = {};

        // Empty.
        Text() = default;
        // Holding `text` (cut short past kMost bytes).
        Text(const char* text) { *this = text; }
        // Sets it to `text` (cut short past kMost bytes).
        Text& operator=(const char* text)
        {
            // (Copied by hand: Visual Studio warns about strncpy in every project that includes this.)
            std::memset(value, 0, sizeof value);
            for (size_t i = 0; text && i < kMost && text[i] != '\0'; ++i)
                value[i] = text[i];
            return *this;
        }
        // The same from a std::string.
        Text& operator=(const std::string& text) { return *this = text.c_str(); }

        // The text, for anything that takes a C string (ray::Scene::Load, ray::Log).
        const char* c_str() const { return value; }
        // The text as a std::string.
        std::string Str() const { return value; }
        // Whether it holds nothing.
        bool Empty() const { return value[0] == '\0'; }
        // Whether it holds exactly `other`.
        bool operator==(const char* other) const { return other && std::strcmp(value, other) == 0; }
        // Whether two hold the same text.
        bool operator==(const Text& other) const { return std::strcmp(value, other.value) == 0; }
    };
}
