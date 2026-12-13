// RayEngine - game UI's layout: see UiLayout.h.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiLayout.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        // An axis of a box or a size: 0 across (x, width), 1 down (y, height).
        float& Pos(UiBox& b, int axis) { return axis == 0 ? b.x : b.y; }
        float& Len(UiBox& b, int axis) { return axis == 0 ? b.width : b.height; }
        const UiAxis& AxisOf(const UiElement& e, int axis) { return axis == 0 ? e.x : e.y; }
        float PaddingOf(const UiElement& e, int axis) { return axis == 0 ? e.paddingX : e.paddingY; }
        int MainAxis(const UiElement& e) { return e.stack == UiStack::Column ? 1 : 0; }

        float Finite(float v) { return std::isfinite(v) ? v : 0.f; }
        float NonNegative(float v) { return std::max(Finite(v), 0.f); }

        struct Size
        {
            float v[2] = { 0.f, 0.f };
        };

        Size Measure(const std::vector<UiElement>& elements, uint32_t index, float availW, float availH, int depth);

        // Children's sizes as laid in a stack: lines of them (one line unless it wraps).
        struct Line
        {
            std::vector<uint32_t> items;   // positions in the flow list
            float main = 0.f;              // their lengths along the stack, gaps included
            float cross = 0.f;             // the longest across it
        };

        std::vector<Line> Lines(const UiElement& e, const std::vector<Size>& sizes, float innerMain)
        {
            const int main = MainAxis(e);
            const int cross = 1 - main;
            const float gap = NonNegative(e.gap);
            std::vector<Line> lines(1);
            for (uint32_t i = 0; i < sizes.size(); ++i)
            {
                const float length = sizes[i].v[main];
                Line* line = &lines.back();
                if (e.wrap && !line->items.empty() && line->main + gap + length > innerMain + 0.001f)
                {
                    lines.emplace_back();
                    line = &lines.back();
                }
                line->main += (line->items.empty() ? 0.f : gap) + length;
                line->cross = std::max(line->cross, sizes[i].v[cross]);
                line->items.push_back(i);
            }
            return lines;
        }

        std::vector<uint32_t> FlowChildren(const std::vector<UiElement>& elements, const UiElement& e)
        {
            std::vector<uint32_t> flow;
            if (e.stack == UiStack::None)
                return flow;
            for (uint32_t c : e.children)
                if (c < elements.size() && !elements[c].ignoreStack)
                    flow.push_back(c);
            return flow;
        }

        Size Measure(const std::vector<UiElement>& elements, uint32_t index, float availW, float availH, int depth)
        {
            Size out;
            if (index >= elements.size() || depth > 64)
                return out;
            const UiElement& e = elements[index];
            const float avail[2] = { NonNegative(availW), NonNegative(availH) };
            // What its children can be given: its own length if Fixed, else what it was offered; less padding.
            float inner[2];
            for (int a = 0; a < 2; ++a)
            {
                const UiAxis& axis = AxisOf(e, a);
                const float own = axis.size == UiSize::Fixed ? NonNegative(axis.length) : avail[a];
                inner[a] = std::max(own - 2.f * NonNegative(PaddingOf(e, a)), 0.f);
            }

            Size content;
            if (e.children.empty() && e.measureContent)
            {
                float w = 0.f, h = 0.f;
                e.measureContent(inner[0], w, h);
                content.v[0] = NonNegative(w);
                content.v[1] = NonNegative(h);
            }
            else if (e.children.empty())
            {
                content.v[0] = NonNegative(e.contentWidth);
                content.v[1] = NonNegative(e.contentHeight);
            }
            else
            {
                const std::vector<uint32_t> flow = FlowChildren(elements, e);
                // Pinned children (all of them, when it doesn't stack): as far as each reaches from its pin.
                for (uint32_t c : e.children)
                {
                    if (c >= elements.size() || (e.stack != UiStack::None && !elements[c].ignoreStack))
                        continue;
                    const Size child = Measure(elements, c, inner[0], inner[1], depth + 1);
                    for (int a = 0; a < 2; ++a)
                    {
                        const UiAxis& axis = AxisOf(elements[c], a);
                        const float reach = axis.pin == UiPin::Stretch ? NonNegative(axis.offset) + NonNegative(axis.endMargin) + child.v[a]
                                                                       : child.v[a] + std::fabs(Finite(axis.offset));
                        content.v[a] = std::max(content.v[a], reach);
                    }
                }
                if (!flow.empty())
                {
                    const int main = MainAxis(e);
                    std::vector<Size> sizes;
                    for (uint32_t c : flow)
                        sizes.push_back(Measure(elements, c, inner[0], inner[1], depth + 1));
                    float longest = 0.f, across = 0.f;
                    const std::vector<Line> lines = Lines(e, sizes, inner[main]);
                    for (size_t l = 0; l < lines.size(); ++l)
                    {
                        longest = std::max(longest, lines[l].main);
                        across += (l ? NonNegative(e.gap) : 0.f) + lines[l].cross;
                    }
                    content.v[main] = std::max(content.v[main], longest);
                    content.v[1 - main] = std::max(content.v[1 - main], across);
                }
            }
            for (int a = 0; a < 2; ++a)
            {
                const UiAxis& axis = AxisOf(e, a);
                out.v[a] = axis.size == UiSize::Fixed ? NonNegative(axis.length) : content.v[a] + 2.f * NonNegative(PaddingOf(e, a));
            }
            return out;
        }

        void Arrange(const std::vector<UiElement>& elements, uint32_t index, std::vector<UiBox>& boxes, int depth);

        // A child placed by its pins inside `inner` (the parent's box less its padding).
        UiBox Pinned(const std::vector<UiElement>& elements, uint32_t c, const UiBox& inner, int depth)
        {
            const UiElement& child = elements[c];
            const Size wanted = Measure(elements, c, inner.width, inner.height, depth + 1);
            UiBox box;
            UiBox in = inner;
            for (int a = 0; a < 2; ++a)
            {
                const UiAxis& axis = AxisOf(child, a);
                const float start = Pos(in, a);
                const float room = Len(in, a);
                const float offset = Finite(axis.offset);
                float length = 0.f;
                if (axis.pin == UiPin::Stretch)
                    length = std::max(room - NonNegative(axis.offset) - NonNegative(axis.endMargin), 0.f);
                else if (axis.size == UiSize::Fill)
                    length = std::max(room - (axis.pin == UiPin::Centre ? 0.f : std::fabs(offset)), 0.f);
                else
                    length = wanted.v[a];
                Len(box, a) = length;
                switch (axis.pin)
                {
                case UiPin::Start: Pos(box, a) = start + offset; break;
                case UiPin::End: Pos(box, a) = start + room - length - offset; break;
                case UiPin::Centre: Pos(box, a) = start + (room - length) * 0.5f + offset; break;
                case UiPin::Stretch: Pos(box, a) = start + NonNegative(axis.offset); break;
                }
            }
            return box;
        }

        void ArrangeStack(const std::vector<UiElement>& elements, const UiElement& e, const UiBox& inner, std::vector<UiBox>& boxes,
            int depth)
        {
            const std::vector<uint32_t> flow = FlowChildren(elements, e);
            if (flow.empty())
                return;
            const int main = MainAxis(e);
            const int cross = 1 - main;
            UiBox in = inner;
            const float innerMain = Len(in, main);
            const float innerCross = Len(in, cross);
            const float gap = NonNegative(e.gap);

            std::vector<Size> sizes;
            for (uint32_t c : flow)
                sizes.push_back(Measure(elements, c, inner.width, inner.height, depth + 1));
            // Fill along the stack (not when wrapping: each row is only as long as its children): measured
            // as nothing first, then given the room left, by weight.
            if (!e.wrap)
                for (size_t i = 0; i < flow.size(); ++i)
                    if (AxisOf(elements[flow[i]], main).size == UiSize::Fill)
                        sizes[i].v[main] = 0.f;
            std::vector<Line> lines = Lines(e, sizes, innerMain);
            if (!e.wrap)
            {
                float weights = 0.f;
                for (uint32_t c : flow)
                    if (AxisOf(elements[c], main).size == UiSize::Fill)
                        weights += NonNegative(elements[c].fillWeight);
                const float left = std::max(innerMain - lines[0].main, 0.f);
                if (weights > 0.f)
                {
                    for (size_t i = 0; i < flow.size(); ++i)
                        if (AxisOf(elements[flow[i]], main).size == UiSize::Fill)
                            sizes[i].v[main] = left * NonNegative(elements[flow[i]].fillWeight) / weights;
                    lines = Lines(e, sizes, innerMain);
                }
            }

            // The rows (or columns) across the stack, aligned as its children are within a row.
            float total = 0.f;
            for (size_t l = 0; l < lines.size(); ++l)
                total += (l ? gap : 0.f) + lines[l].cross;
            if (lines.size() == 1 && !e.wrap)
                lines[0].cross = innerCross;   // (one row: its children align within the whole inside)
            float lineAt = Pos(in, cross);
            if (lines.size() > 1 || e.wrap)
            {
                if (e.cross == UiCross::Centre)
                    lineAt += (innerCross - total) * 0.5f;
                else if (e.cross == UiCross::End)
                    lineAt += innerCross - total;
            }
            for (const Line& line : lines)
            {
                // Along the row: the space left goes before (Start, Centre, End) or between (Spread).
                const float free = std::max(Len(in, main) - line.main, 0.f);
                float at = Pos(in, main);
                float between = gap;
                switch (e.align)
                {
                case UiAlign::Start: break;
                case UiAlign::Centre: at += free * 0.5f; break;
                case UiAlign::End: at += free; break;
                case UiAlign::Spread:
                    if (line.items.size() > 1)
                        between += free / float(line.items.size() - 1);
                    else
                        at += free * 0.5f;
                    break;
                }
                for (uint32_t i : line.items)
                {
                    const uint32_t c = flow[i];
                    const UiAxis& across = AxisOf(elements[c], cross);
                    UiBox box;
                    Pos(box, main) = at;
                    Len(box, main) = sizes[i].v[main];
                    float length = sizes[i].v[cross];
                    if (across.size == UiSize::Fill || (e.cross == UiCross::Stretch && across.size != UiSize::Fixed))
                        length = line.cross;
                    Len(box, cross) = length;
                    float offset = 0.f;
                    if (e.cross == UiCross::Centre)
                        offset = (line.cross - length) * 0.5f;
                    else if (e.cross == UiCross::End)
                        offset = line.cross - length;
                    Pos(box, cross) = lineAt + offset;
                    boxes[c] = box;
                    at += sizes[i].v[main] + between;
                }
                lineAt += line.cross + gap;
            }
        }

        void Arrange(const std::vector<UiElement>& elements, uint32_t index, std::vector<UiBox>& boxes, int depth)
        {
            if (index >= elements.size() || depth > 64)
                return;
            const UiElement& e = elements[index];
            UiBox inner = boxes[index];
            inner.x += NonNegative(e.paddingX);
            inner.y += NonNegative(e.paddingY);
            inner.width = std::max(inner.width - 2.f * NonNegative(e.paddingX), 0.f);
            inner.height = std::max(inner.height - 2.f * NonNegative(e.paddingY), 0.f);
            for (uint32_t c : e.children)
                if (c < elements.size() && (e.stack == UiStack::None || elements[c].ignoreStack))
                    boxes[c] = Pinned(elements, c, inner, depth);
            ArrangeStack(elements, e, inner, boxes, depth);
            for (uint32_t c : e.children)
                Arrange(elements, c, boxes, depth + 1);
        }
    }

    void MeasureUi(const std::vector<UiElement>& elements, uint32_t element, float availableWidth, float availableHeight, float& width,
        float& height)
    {
        const Size size = Measure(elements, element, availableWidth, availableHeight, 0);
        width = size.v[0];
        height = size.v[1];
    }

    void LayoutUi(const std::vector<UiElement>& elements, uint32_t root, float width, float height, std::vector<UiBox>& boxes)
    {
        if (root >= elements.size())
            return;
        boxes.resize(elements.size());
        boxes[root] = UiBox{ 0.f, 0.f, NonNegative(width), NonNegative(height) };
        Arrange(elements, root, boxes, 0);
    }
}
