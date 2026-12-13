// RayEngine - game UI's layout (docs/plans/ui.md, "Layout: stacks and sizes"): where every element of
// a Screen goes, in points (a Screen is 1080 points tall, as wide as its shape makes it). Each axis
// has a size (Fixed, Fit its contents, Fill what the parent leaves) and, outside a stack, a pin (to
// the start, the centre or the end of the parent, or stretched between both edges). A parent can stack
// its children in a row or a column, with a gap, padding, alignment and wrapping. Plain data and
// arithmetic: no ECS, no GPU (scene/UiComponents fills it from the scene; tests feed it their own).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace ray
{
    // A Screen's height in points, whatever the window's (the width follows its shape).
    inline constexpr float kUiScreenHeight = 1080.f;

    enum class UiSize : uint8_t { Fixed, Fit, Fill };
    // Outside a stack, where an element sits along an axis of its parent: from the start (left, top),
    // around the centre, from the end (right, bottom), or stretched between the two edges.
    enum class UiPin : uint8_t { Start, Centre, End, Stretch };
    enum class UiStack : uint8_t { None, Row, Column };
    // Where a stack's children sit along it (Spread: the space left goes between them).
    enum class UiAlign : uint8_t { Start, Centre, End, Spread };
    // Where they sit across it (Stretch: as wide, or tall, as the stack's inside).
    enum class UiCross : uint8_t { Start, Centre, End, Stretch };

    // One axis of an element's placement.
    struct UiAxis
    {
        UiSize size = UiSize::Fixed;
        float length = 100.f;   // points, when Fixed
        UiPin pin = UiPin::Start;
        // Start: from the parent's start edge, inward; End: from its end edge, inward; Centre: from its
        // centre, towards the end (right, down); Stretch: the margin at the start.
        float offset = 0.f;
        float endMargin = 0.f;  // Stretch: the margin at the end
    };

    struct UiElement
    {
        UiAxis x, y;
        float fillWeight = 1.f;     // a Fill element's share of what's left, against its Fill siblings
        // How it places its children.
        UiStack stack = UiStack::None;
        float gap = 0.f;            // between stacked children (and between wrapped rows)
        float paddingX = 0.f;       // inside its left and right edges
        float paddingY = 0.f;       // inside its top and bottom edges
        UiAlign align = UiAlign::Start;
        UiCross cross = UiCross::Start;
        bool wrap = false;          // onto more rows (or columns) when the stack is full
        // In a stacking parent, placed by its pins as if the parent didn't stack (a badge on a button).
        bool ignoreStack = false;
        // Its contents' own size, for Fit with no children (an image's, later a text's), points.
        float contentWidth = 0.f;
        float contentHeight = 0.f;
        // Contents whose size depends on the width they're given (text that wraps): measured with the
        // width its parent can give it, less padding, instead of contentWidth and contentHeight.
        std::function<void(float availableWidth, float& width, float& height)> measureContent;
        std::vector<uint32_t> children;   // indices into the list, in Hierarchy order
    };

    // Where an element ended up: points from the Screen's top-left corner.
    struct UiBox
    {
        float x = 0.f, y = 0.f, width = 0.f, height = 0.f;
    };

    // Lays out the tree under `root` (the Screen, given the whole screen: `width` x kUiScreenHeight
    // points); `boxes` gets one per element (those not under `root` are left as they were).
    void LayoutUi(const std::vector<UiElement>& elements, uint32_t root, float width, float height, std::vector<UiBox>& boxes);

    // The size an element wants given `availableWidth` x `availableHeight` (what its parent can give):
    // Fixed lengths as they are, Fit (and Fill, which its parent then widens) from its contents.
    void MeasureUi(const std::vector<UiElement>& elements, uint32_t element, float availableWidth, float availableHeight, float& width,
        float& height);
}
