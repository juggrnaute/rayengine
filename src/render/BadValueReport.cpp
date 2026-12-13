// RayEngine - the bad pixel finder's findings and its Console line (BadValueReport.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/BadValueReport.h"

#include <cstdio>
#include <cstring>

namespace ray
{
    BadValueFinding ReadBadValueSlot(const uint32_t* words, const std::string& name, uint32_t width, uint32_t height)
    {
        BadValueFinding f;
        f.name = name;
        f.width = width;
        f.height = height;
        f.count = words[BAD_VALUE_COUNT];
        f.kinds = words[BAD_VALUE_KINDS];
        f.firstAt = words[BAD_VALUE_FIRST_AT];
        std::memcpy(&f.most, &words[BAD_VALUE_MOST], sizeof(float));
        f.mostAt = words[BAD_VALUE_MOST_AT];
        return f;
    }

    std::string DescribeBadValues(const std::vector<BadValueFinding>& findings)
    {
        std::string line;
        for (const BadValueFinding& f : findings)
        {
            if (f.count == 0)
                continue;
            std::string kinds;
            auto add = [&](uint32_t bit, const char* word) {
                if (f.kinds & bit)
                    kinds += (kinds.empty() ? "" : ", ") + std::string(word);
            };
            add(BAD_VALUE_NAN, "not a number");
            add(BAD_VALUE_INFINITE, "infinite");
            add(BAD_VALUE_TOO_BRIGHT, "too bright");
            const uint32_t w = f.width > 0 ? f.width : 1u;
            char text[320];
            std::snprintf(text, sizeof(text), "%s%s: %u bad pixels (%s), the first at (%u, %u) of %u x %u; brightest %.4g at (%u, %u)",
                line.empty() ? "" : "; then ", f.name.c_str(), f.count, kinds.c_str(), f.firstAt % w, f.firstAt / w, f.width, f.height,
                f.most, f.mostAt % w, f.mostAt / w);
            line += text;
        }
        if (line.empty())
            return line;
        // (The clean ones' brightest too: a sky that is merely far too bright says where light comes from.)
        std::string clean;
        for (const BadValueFinding& f : findings)
            if (f.count == 0)
            {
                char text[160];
                std::snprintf(text, sizeof(text), "%s%s %.4g", clean.empty() ? "" : ", ", f.name.c_str(), f.most);
                clean += text;
            }
        return "Bad pixels: " + line + (clean.empty() ? std::string() : "; brightest in the others: " + clean) + ".";
    }

}
