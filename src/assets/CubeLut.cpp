// RayEngine - .cube colour lookup tables.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/CubeLut.h"

#include <cmath>
#include <cstdlib>

namespace ray
{
    namespace
    {
        bool ParseFloats(std::string_view line, float* values, int count)
        {
            const char* p = line.data();
            const char* end = line.data() + line.size();
            for (int i = 0; i < count; ++i)
            {
                while (p < end && (*p == ' ' || *p == '\t'))
                    ++p;
                // (std::from_chars for floats isn't in every standard library this builds with.)
                std::string token;
                while (p < end && *p != ' ' && *p != '\t')
                    token += *p++;
                if (token.empty())
                    return false;
                char* stop = nullptr;
                values[i] = std::strtof(token.c_str(), &stop);
                if (!stop || *stop != '\0' || !std::isfinite(values[i]))
                    return false;
            }
            while (p < end && (*p == ' ' || *p == '\t'))
                ++p;
            return p == end;
        }
    }

    bool ParseCubeLut(std::string_view text, CubeLut& out, std::string& error)
    {
        out = CubeLut();
        size_t lineNumber = 0;
        size_t pos = 0;
        while (pos <= text.size())
        {
            const size_t next = text.find('\n', pos);
            std::string_view line = text.substr(pos, next == std::string_view::npos ? std::string_view::npos : next - pos);
            pos = next == std::string_view::npos ? text.size() + 1 : next + 1;
            ++lineNumber;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
                line.remove_suffix(1);
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
                line.remove_prefix(1);
            if (line.empty() || line.front() == '#')
                continue;
            const auto keyword = [&](std::string_view word) {
                return line.size() > word.size() && line.substr(0, word.size()) == word && (line[word.size()] == ' ' || line[word.size()] == '\t');
            };
            if (keyword("TITLE"))
                continue;
            if (keyword("LUT_1D_SIZE"))
            {
                error = "it's a 1D table (only 3D tables, LUT_3D_SIZE, are taken)";
                return false;
            }
            if (keyword("LUT_3D_SIZE"))
            {
                float size = 0.f;
                if (!ParseFloats(line.substr(11), &size, 1) || size < 2.f || size > 64.f || size != std::floor(size))
                {
                    error = "line " + std::to_string(lineNumber) + ": LUT_3D_SIZE must be a whole number from 2 to 64";
                    return false;
                }
                out.size = uint32_t(size);
                continue;
            }
            if (keyword("DOMAIN_MIN") || keyword("DOMAIN_MAX"))
            {
                float v[3];
                const bool min = keyword("DOMAIN_MIN");
                if (!ParseFloats(line.substr(10), v, 3) || v[0] != (min ? 0.f : 1.f) || v[1] != (min ? 0.f : 1.f) || v[2] != (min ? 0.f : 1.f))
                {
                    error = "line " + std::to_string(lineNumber) + ": only tables over 0 to 1 are taken (DOMAIN_MIN 0 0 0, DOMAIN_MAX 1 1 1)";
                    return false;
                }
                continue;
            }
            if ((line.front() >= 'A' && line.front() <= 'Z') || (line.front() >= 'a' && line.front() <= 'z'))
                continue;   // (another keyword this engine doesn't need)
            float v[3];
            if (!ParseFloats(line, v, 3))
            {
                error = "line " + std::to_string(lineNumber) + " isn't three numbers";
                return false;
            }
            if (out.size == 0)
            {
                error = "the colours come before LUT_3D_SIZE";
                return false;
            }
            out.rgb.insert(out.rgb.end(), v, v + 3);
        }
        if (out.size == 0)
        {
            error = "it has no LUT_3D_SIZE";
            return false;
        }
        const size_t expected = size_t(out.size) * out.size * out.size;
        if (out.rgb.size() != expected * 3)
        {
            error = "it has " + std::to_string(out.rgb.size() / 3) + " colours, not " + std::to_string(expected) + " (" +
                std::to_string(out.size) + " cubed)";
            return false;
        }
        return true;
    }
}
