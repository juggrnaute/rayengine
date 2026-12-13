// RayEngine - the UI view's edits: see UiEdit.h.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiEdit.h"

#include "ui/UiLayout.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    Json::Value UiRectFieldsForBox(const UiRect& rect, const float (&box)[4], const float (&inner)[4], bool resizedX, bool resizedY,
        bool stacked)
    {
        Json::Value fields(Json::objectValue);
        const uint8_t pins[2] = { rect.pinX, rect.pinY };
        const char* const offsetName[2] = { "x", "y" };
        const char* const endName[2] = { "right", "bottom" };
        const char* const lengthName[2] = { "width", "height" };
        const char* const sizeName[2] = { "widthSize", "heightSize" };
        const bool resized[2] = { resizedX, resizedY };
        for (int a = 0; a < 2; ++a)
        {
            const float start = inner[a], end = inner[a + 2];
            const float x0 = box[a], x1 = box[a + 2];
            const float length = std::max(x1 - x0, 0.f);
            if (pins[a] == uint8_t(UiPin::Stretch) && !stacked)
            {
                // Stretched: its two margins say where both edges are.
                fields[offsetName[a]] = double(std::round(x0 - start));
                fields[endName[a]] = double(std::max(std::round(end - x1), 0.f));
                continue;
            }
            if (resized[a])
            {
                fields[sizeName[a]] = "Fixed";
                fields[lengthName[a]] = double(std::round(length));
            }
            if (stacked)
                continue;
            const float offset = pins[a] == uint8_t(UiPin::End) ? end - x1
                : pins[a] == uint8_t(UiPin::Centre)              ? x0 - start - ((end - start) - length) * 0.5f
                                                                 : x0 - start;
            fields[offsetName[a]] = double(std::round(offset));
        }
        return fields;
    }

    void UiKeepShape(const float (&start)[4], int handle, float (&box)[4])
    {
        const float w0 = std::max(start[2] - start[0], 1.f), h0 = std::max(start[3] - start[1], 1.f);
        const bool horizontal = (handle & 3) != 0, vertical = (handle & 12) != 0;
        float w = box[2] - box[0], h = box[3] - box[1];
        if (horizontal && vertical)
        {
            const float sx = w / w0, sy = h / h0;
            const float s = std::max(std::fabs(sx - 1.f) >= std::fabs(sy - 1.f) ? sx : sy, 1.f / std::min(w0, h0));
            w = w0 * s;
            h = h0 * s;
            if (handle & 1) box[0] = box[2] - w; else box[2] = box[0] + w;
            if (handle & 4) box[1] = box[3] - h; else box[3] = box[1] + h;
        }
        else if (horizontal)
        {
            h = std::max(w * h0 / w0, 1.f);
            const float middle = (start[1] + start[3]) * 0.5f;
            box[1] = middle - h * 0.5f;
            box[3] = middle + h * 0.5f;
        }
        else if (vertical)
        {
            w = std::max(h * w0 / h0, 1.f);
            const float middle = (start[0] + start[2]) * 0.5f;
            box[0] = middle - w * 0.5f;
            box[2] = middle + w * 0.5f;
        }
    }
}
