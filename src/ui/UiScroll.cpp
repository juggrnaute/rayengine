// RayEngine - the game UI's scrolling (ui/UiScroll.h).
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiScroll.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    float UiScrollMost(float content, float view)
    {
        const float most = content - view;
        return std::isfinite(most) && most > 0.5f ? most : 0.f;
    }

    namespace
    {
        // A handle along a track `length` long: its start and length.
        void Handle(float length, float content, float view, float shown, float least, float& start, float& size)
        {
            const float most = UiScrollMost(content, view);
            size = most > 0.f ? std::clamp(length * view / content, std::min(least, length), length) : length;
            const float share = most > 0.f ? std::clamp(shown / most, 0.f, 1.f) : 0.f;
            start = (length - size) * share;
        }
    }

    UiScrollBars UiScrollBarsFor(const UiBox& view, float contentWidth, float contentHeight, float shownX, float shownY, bool down,
        bool across, float thickness, float unit)
    {
        UiScrollBars bars;
        const float inset = kUiScrollBarInset * unit, least = kUiScrollHandleLeast * unit;
        if (!(thickness > 0.f))
            return bars;
        // (Where both show, each stops short of the corner they'd share.)
        const float corner = down && across ? thickness + inset : 0.f;
        if (down && view.height > 2.f * inset + corner + 1.f && view.width > thickness + 2.f * inset)
        {
            UiScrollBar& bar = bars.down;
            bar.shown = true;
            bar.track = { view.x + view.width - inset - thickness, view.y + inset, thickness, view.height - 2.f * inset - corner };
            float start = 0.f, size = 0.f;
            Handle(bar.track.height, contentHeight, view.height, shownY, least, start, size);
            bar.handle = { bar.track.x, bar.track.y + start, thickness, size };
        }
        if (across && view.width > 2.f * inset + corner + 1.f && view.height > thickness + 2.f * inset)
        {
            UiScrollBar& bar = bars.across;
            bar.shown = true;
            bar.track = { view.x + inset, view.y + view.height - inset - thickness, view.width - 2.f * inset - corner, thickness };
            float start = 0.f, size = 0.f;
            Handle(bar.track.width, contentWidth, view.width, shownX, least, start, size);
            bar.handle = { bar.track.x + start, bar.track.y, size, thickness };
        }
        return bars;
    }

    float UiScrollFromHandle(float handleStart, float trackStart, float trackLength, float handleLength, float most)
    {
        const float room = trackLength - handleLength;
        if (!(room > 0.f) || !(most > 0.f))
            return 0.f;
        return std::clamp((handleStart - trackStart) / room, 0.f, 1.f) * most;
    }

    float UiScrollGlide(float shown, float target, float seconds)
    {
        if (!(seconds > 0.f) || !std::isfinite(shown))
            return target;
        const float next = target + (shown - target) * std::exp(-seconds / kUiScrollGlideSeconds);
        return std::abs(next - target) < 0.05f ? target : next;
    }

    void UiScrollSpring(float& stretch, float& speed, float seconds)
    {
        if (!(seconds > 0.f) || !std::isfinite(stretch) || !std::isfinite(speed))
        {
            if (!std::isfinite(stretch) || !std::isfinite(speed))
                stretch = speed = 0.f;
            return;
        }
        // The critically damped spring, worked out exactly for the step (right at any frame time).
        const float w = kUiScrollSpringRate;
        const float pull = speed + w * stretch;
        const float decay = std::exp(-w * seconds);
        const float next = (stretch + pull * seconds) * decay;
        speed = (speed - w * pull * seconds) * decay;
        stretch = std::clamp(next, -kUiScrollSpringMost, kUiScrollSpringMost);
        if (std::abs(stretch) < 0.05f && std::abs(speed) < 1.f)
            stretch = speed = 0.f;
    }

    float UiScrollSpringKick(float speed, float amount)
    {
        // (A kick of v stretches it v / (rate * e) at its furthest.)
        const float perPoint = kUiScrollSpringGive * kUiScrollSpringRate * 2.7182818f;
        const float most = kUiScrollSpringMost * kUiScrollSpringRate * 2.7182818f;
        return std::clamp(speed + amount * perPoint, -most, most);
    }

    UiListWindow UiListRowsInView(int count, float pitch, float view, float scrolled, int extra)
    {
        UiListWindow window;
        if (count <= 0 || !(pitch > 0.f) || !(view > 0.f) || !std::isfinite(scrolled))
            return window;
        // (The last row a part of which shows: one starting exactly at the view's end doesn't.)
        const double first = std::floor(double(scrolled) / pitch), last = std::ceil((double(scrolled) + view) / pitch) - 1.0;
        window.first = int(std::clamp(first - extra, 0.0, double(count)));
        window.end = int(std::clamp(last + 1.0 + extra, double(window.first), double(count)));
        return window;
    }

    float UiListLength(int count, float rowHeight, float gap)
    {
        if (count <= 0)
            return 0.f;
        return float(double(count) * std::max(rowHeight, 0.f) + double(count - 1) * std::max(gap, 0.f));
    }
}
