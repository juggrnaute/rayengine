// RayEngine - game UI from the scene: see UiScene.h.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiScene.h"

#include "scene/Components.h"
#include "scene/SceneDocument.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "ui/UiText.h"
#include "ui/UiTextEdit.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace ray
{
    float LinearToDisplay(float linear)
    {
        const float c = std::clamp(std::isfinite(linear) ? linear : 0.f, 0.f, 1.f);
        return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
    }

    namespace
    {
        UiAxis AxisFrom(uint8_t size, float length, uint8_t pin, float offset, float endMargin)
        {
            UiAxis a;
            a.size = UiSize(std::min<uint8_t>(size, 2));
            a.length = length;
            a.pin = UiPin(std::min<uint8_t>(pin, 3));
            a.offset = offset;
            a.endMargin = endMargin;
            return a;
        }

        UiElement ElementFrom(const UiRect& r)
        {
            UiElement e;
            e.x = AxisFrom(r.widthSize, r.width, r.pinX, r.x, r.right);
            e.y = AxisFrom(r.heightSize, r.height, r.pinY, r.y, r.bottom);
            e.fillWeight = r.fillWeight;
            e.stack = UiStack(std::min<uint8_t>(r.stack, 2));
            e.gap = r.gap;
            e.paddingX = r.paddingX;
            e.paddingY = r.paddingY;
            e.align = UiAlign(std::min<uint8_t>(r.align, 3));
            e.cross = UiCross(std::min<uint8_t>(r.cross, 3));
            e.wrap = r.wrap;
            e.ignoreStack = r.ignoreStack;
            return e;
        }

        struct Tree
        {
            std::vector<UiElement> elements;
            std::vector<flecs::entity> entities;
            // Each instance's parts by what they hang under, in its Parts order (the prefab's), made once
            // an instance: asking the document for each element's children walked the whole list each
            // time (500 elements: 15 ms).
            std::unordered_map<flecs::entity_t, std::vector<flecs::entity>> partsUnder;
            std::unordered_set<flecs::entity_t> ownersDone;
        };

        // What's directly under an entity, in the Hierarchy's order: its parts, then the scene lines in it.
        std::vector<flecs::entity> Children(const SceneDocument& document, flecs::entity entity, Tree& tree)
        {
            const flecs::entity owner = SceneWorld::OwnerEntity(entity);
            if (owner && tree.ownersDone.insert(owner.id()).second)
                if (const Parts* parts = owner.try_get<Parts>())
                    for (flecs::entity_t id : parts->list)
                    {
                        const flecs::entity part(entity.world(), id);
                        if (const PartOf* of = part.is_alive() ? part.try_get<PartOf>() : nullptr)
                            tree.partsUnder[of->parent].push_back(part);
                    }
            std::vector<flecs::entity> children;
            if (const auto found = tree.partsUnder.find(entity.id()); found != tree.partsUnder.end())
                children = found->second;
            if (entity.has<SceneParent>())
            {
                const std::vector<flecs::entity> lines = document.ChildInstances(entity);
                children.insert(children.end(), lines.begin(), lines.end());
            }
            return children;
        }

        // A Text's font, read once (null: no fonts to draw with).
        const UiFont* FontFor(const UiTextContext& text, const Label& label, uint32_t& id)
        {
            if (!text.fonts)
                return nullptr;
            const std::string key = label.font.empty() || !text.keyOf ? std::string() : text.keyOf(label.font);
            return text.fonts->Get(key, id);
        }

        void AddChildren(const SceneDocument& document, flecs::entity entity, uint32_t index, Tree& tree, const UiTextureSize& textureSize,
            const UiTextContext& text, int depth)
        {
            if (depth > 64)
                return;
            for (flecs::entity child : Children(document, entity, tree))
            {
                const UiRect* rect = child.try_get<UiRect>();
                if (!rect || !rect->present || child.has<Inactive>())
                    continue;   // (not an element, or switched off: nor anything under it)
                UiElement element = ElementFrom(*rect);
                if (const UiImage* image = child.try_get<UiImage>(); image && image->present && !image->texture.empty() && textureSize)
                {
                    uint32_t w = 0, h = 0;
                    if (textureSize(image->texture, w, h))
                    {
                        element.contentWidth = float(w);   // (a point a pixel)
                        element.contentHeight = float(h);
                    }
                }
                if (const Label* label = child.try_get<Label>(); label && label->present)
                {
                    uint32_t id = 0;
                    if (const UiFont* font = FontFor(text, *label, id))
                    {
                        UiFonts* fonts = text.fonts;
                        const std::string words = label->text;
                        const float size = label->size, spacing = label->lineSpacing;
                        const bool wrap = label->wrap;
                        element.measureContent = [fonts, font, id, words, size, spacing, wrap](float available, float& w, float& h) {
                            const UiTextLayout& laid = fonts->Layout(id, *font, words, size, spacing, wrap ? available : 0.f).layout;
                            w = std::ceil(laid.width);
                            h = std::ceil(laid.height);
                        };
                    }
                }
                tree.elements.push_back(std::move(element));
                tree.entities.push_back(child);
                const uint32_t at = uint32_t(tree.elements.size() - 1);
                tree.elements[index].children.push_back(at);
                AddChildren(document, child, at, tree, textureSize, text, depth + 1);
            }
        }

        void SetColour(float (&out)[4], const donut::math::float3& linear, float opacity)
        {
            out[0] = LinearToDisplay(linear.x);
            out[1] = LinearToDisplay(linear.y);
            out[2] = LinearToDisplay(linear.z);
            out[3] = std::clamp(std::isfinite(opacity) ? opacity : 0.f, 0.f, 1.f);
        }

        int TextureIndex(UiDrawList& out, const std::string& guid)
        {
            for (size_t i = 0; i < out.textures.size(); ++i)
                if (out.textures[i] == guid)
                    return int(i);
            out.textures.push_back(guid);
            return int(out.textures.size() - 1);
        }

        // The size a Text is drawn at in its box `b` (points): its Size, or with Shrink to Fit the biggest
        // that fits, not below its Smallest Size (halving the gap: a dozen layouts, each remembered).
        float FittedSize(UiFonts& fonts, uint32_t fontId, const UiFont& font, const Label& label, const UiBox& b)
        {
            const float width = label.wrap ? b.width : 0.f;
            auto fits = [&](float size) {
                const UiTextLayout& laid = fonts.Layout(fontId, font, label.text, size, label.lineSpacing, width).layout;
                return laid.width <= b.width + 0.5f && laid.height <= b.height + 0.5f;
            };
            const float most = label.size;
            if (!label.shrinkToFit || fits(most))
                return most;
            float lo = std::min(label.minSize, most), hi = most;
            if (!fits(lo))
                return lo;
            for (int i = 0; i < 12 && hi - lo > 0.25f; ++i)
            {
                const float mid = 0.5f * (lo + hi);
                (fits(mid) ? lo : hi) = mid;
            }
            return std::floor(lo * 4.f) / 4.f;   // (quarter points: the same few sizes, frame after frame)
        }

        // A Text's letters, laid out in its box `b` (points), as quads on the font sheet: each line
        // aligned across the box, the whole text down it; each letter in its marks' style (bold pushed
        // out, italic slanted, its own colour and size), with the Text's outline; its shadow, a soft
        // copy of every letter, drawn first behind them all. Letters past the sheet's room this frame
        // are left out (the sheet is emptied and refilled next frame).
        void AddText(UiDrawList& out, const UiTextContext& text, const Label& label, const UiBox& b, float scale, flecs::entity_t entity,
            bool plain = false)
        {
            uint32_t fontId = 0;
            const UiFont* font = FontFor(text, label, fontId);
            if (!font)
                return;
            const float size = FittedSize(*text.fonts, fontId, *font, label, b);
            const UiFonts::Laid& laid = text.fonts->Layout(fontId, *font, label.text, size, label.lineSpacing, label.wrap ? b.width : 0.f, plain);
            const UiTextLayout& layout = laid.layout;
            const float down = label.alignDown == 1 ? (b.height - layout.height) * 0.5f : label.alignDown == 2 ? b.height - layout.height : 0.f;
            const int sheet = TextureIndex(out, kUiFontAtlasTexture);
            float colour[4], outlineColour[4], shadowColour[4];
            SetColour(colour, label.colour, label.opacity);
            SetColour(outlineColour, label.outlineColour, label.opacity);
            SetColour(shadowColour, label.shadowColour, label.shadowOpacity * label.opacity);

            // Every letter's quad once (its place, its sheet), then drawn as the shadow and as itself.
            struct Placed
            {
                UiDrawQuad quad;
                float bold = 0.f, outline = 0.f;   // points
            };
            std::vector<Placed> letters;
            letters.reserve(layout.glyphs.size());
            for (const UiTextLine& line : layout.lines)
            {
                const float across = label.align == 1 ? (b.width - line.width) * 0.5f : label.align == 2 ? b.width - line.width : 0.f;
                for (uint32_t i = line.first; i < line.first + line.count; ++i)
                {
                    const UiGlyphPlacement& g = layout.glyphs[i];
                    const UiFontAtlas::Entry* entry = text.fonts->Atlas().Find(fontId, *font, g.glyph);
                    if (!entry || entry->empty)
                        continue;
                    const UiTextStyle& style = g.style < laid.marked.styles.size() ? laid.marked.styles[g.style] : laid.marked.styles.front();
                    const float texel = g.size / float(kUiGlyphPixels);   // points a pixel of the sheet
                    Placed p;
                    UiDrawQuad& q = p.quad;
                    const float x = b.x + across + g.x + float(entry->left) * texel;
                    const float y = b.y + down + g.y - float(entry->top) * texel;
                    q.x0 = x * scale;
                    q.y0 = y * scale;
                    q.x1 = (x + float(entry->width) * texel) * scale;
                    q.y1 = (y + float(entry->height) * texel) * scale;
                    q.u0 = entry->u0, q.v0 = entry->v0, q.u1 = entry->u1, q.v1 = entry->v1;
                    if (style.coloured)
                    {
                        std::copy(std::begin(style.colour), std::end(style.colour), q.colour);
                        q.colour[3] *= colour[3];
                    }
                    else
                        std::copy(std::begin(colour), std::end(colour), q.colour);
                    q.texture = sheet;
                    q.glyph = true;
                    q.pixelsPerTexel = texel * scale;
                    q.slant = style.italic ? kUiItalicSlant : 0.f;
                    q.baseline = (b.y + down + g.y) * scale;
                    q.entity = entity;
                    // (The sheet keeps an eighth of a letter's size round it: bold, outline and half the shadow's
                    // softness kept inside that, kUiTextReach.)
                    p.bold = style.bold ? kUiBoldEm * g.size : 0.f;
                    p.outline = std::clamp(std::isfinite(label.outline) ? label.outline : 0.f, 0.f, kUiOutlineMost * g.size);
                    letters.push_back(p);
                }
            }
            if (label.shadow && shadowColour[3] > 0.f)
                for (const Placed& p : letters)
                {
                    UiDrawQuad q = p.quad;
                    const float across = label.shadowAcross * scale, downBy = label.shadowDown * scale;
                    q.x0 += across, q.x1 += across, q.y0 += downBy, q.y1 += downBy, q.baseline += downBy;
                    std::copy(std::begin(shadowColour), std::end(shadowColour), q.colour);
                    q.radius = p.bold * scale;
                    q.border = p.outline * scale;
                    const float letterSize = q.pixelsPerTexel / scale * float(kUiGlyphPixels);
                    const float softness = std::clamp(std::isfinite(label.shadowSoftness) ? label.shadowSoftness : 0.f, 0.f,
                        std::max(2.f * (kUiTextReach * letterSize - p.bold - p.outline), 0.f));
                    q.shadowSize = std::max(softness * scale, 1.f);   // (at least a pixel: the edge smoothed)
                    out.quads.push_back(q);
                }
            for (const Placed& p : letters)
            {
                UiDrawQuad q = p.quad;
                q.radius = p.bold * scale;
                q.border = p.outline * scale;
                std::copy(std::begin(outlineColour), std::end(outlineColour), q.borderColour);
                out.quads.push_back(q);
            }
        }
    }

    namespace
    {
        // A control's look this frame: hovered lighter, pressed darker (its Panel and Image), faded
        // when not interactable, a pressed Button a little smaller (with everything under it).
        struct ControlLook
        {
            float lighten = 0.f, darken = 0.f;   // towards white, towards black
            float opacity = 1.f;                 // everything under it
            float scale = 1.f;                   // everything under it, about its centre
            float ring = 0.f;                    // focused by the keys or a controller (U3b): a light ring round it, 0 to 1
            float mark = 1.f;                    // a Toggle's mark, 0 off to 1 on (eased: U4a)
        };

        // An eased amount's curve: slow in, slow out.
        float Smooth(float t)
        {
            t = std::clamp(t, 0.f, 1.f);
            return t * t * (3.f - 2.f * t);
        }

        ControlLook LookOf(flecs::entity entity)
        {
            ControlLook look;
            // How hovered, pressed and focused it looks, eased between them (U4a: UiInteraction moves the
            // amounts; none while editing, so the plain look).
            const UiControlState* state = entity.try_get<UiControlState>();
            const float hovered = state ? Smooth(state->hoverAmount) : 0.f, held = state ? Smooth(state->pressAmount) : 0.f;
            look.ring = state ? Smooth(state->focusAmount) : 0.f;
            if (const Toggle* t = entity.try_get<Toggle>(); t && t->present)
                look.mark = state && state->eased ? Smooth(state->onAmount) : (t->on ? 1.f : 0.f);
            if (const Button* b = entity.try_get<Button>(); b && b->present)
            {
                if (!b->interactable)
                    look.opacity = b->disabledOpacity;
                else
                {
                    look.lighten = b->hoverLighten * hovered * (1.f - held);
                    look.darken = b->pressDarken * held;
                    look.scale = 1.f + (b->pressScale - 1.f) * held;
                }
                return look;
            }
            // (A Text Field: a little lighter under the pointer; faded when it can't be typed into, in AddField.)
            if (const UiTextField* f = entity.try_get<UiTextField>(); f && f->present)
            {
                if (f->interactable)
                    look.lighten = 0.06f * hovered;
                return look;
            }
            // (A Toggle's and a Slider's: as a Button's by default.)
            const Toggle* t = entity.try_get<Toggle>();
            const Slider* s = entity.try_get<Slider>();
            if ((t && t->present) || (s && s->present))
            {
                const bool interactable = t && t->present ? t->interactable : s->interactable;
                if (!interactable)
                    look.opacity = 0.4f;
                else
                    look.lighten = 0.12f * hovered * (1.f - held), look.darken = 0.2f * held;
            }
            return look;
        }

        void Shade(float (&colour)[4], const ControlLook& look)
        {
            for (int c = 0; c < 3; ++c)
                colour[c] = colour[c] + (1.f - colour[c]) * look.lighten - colour[c] * look.darken;
        }

        UiDrawQuad Filled(float x0, float y0, float x1, float y1, const donut::math::float3& colour, float opacity, float radius,
            flecs::entity_t entity)
        {
            UiDrawQuad q;
            q.x0 = std::round(x0), q.y0 = std::round(y0), q.x1 = std::round(x1), q.y1 = std::round(y1);
            SetColour(q.colour, colour, opacity);
            q.radius = std::max(std::min(radius, std::min(q.x1 - q.x0, q.y1 - q.y0) * 0.5f), 0.f);
            q.entity = entity;
            return q;
        }

        // A Progress Bar's and a Slider's fill (over the element's Panel, its track).
        void AddFills(UiDrawList& out, flecs::entity entity, float x0, float y0, float x1, float y1, float radius, float pixelsPerPoint,
            const ControlLook& look)
        {
            if (const ProgressBar* bar = entity.try_get<ProgressBar>(); bar && bar->present)
            {
                const float v = std::clamp(std::isfinite(bar->value) ? bar->value : 0.f, 0.f, 1.f);
                if (v > 0.f)
                {
                    float a = x0, b = y0, c = x1, d = y1;
                    switch (bar->direction)
                    {
                    case 1: a = x1 - (x1 - x0) * v; break;   // right to left
                    case 2: b = y1 - (y1 - y0) * v; break;   // bottom to top
                    case 3: d = y0 + (y1 - y0) * v; break;   // top to bottom
                    default: c = x0 + (x1 - x0) * v; break;  // left to right
                    }
                    out.quads.push_back(Filled(a, b, c, d, bar->fillColour, 1.f, radius, entity.id()));
                }
            }
            if (const Slider* slider = entity.try_get<Slider>(); slider && slider->present)
            {
                const float range = slider->maximum - slider->minimum;
                const float v = range != 0.f ? std::clamp((slider->value - slider->minimum) / range, 0.f, 1.f) : 0.f;
                const float handle = std::max(slider->handleSize, 0.f) * pixelsPerPoint;
                const float at = x0 + handle * 0.5f + (x1 - x0 - handle) * v;   // (the handle's centre)
                const float thick = std::clamp(slider->trackThickness * pixelsPerPoint, 0.f, y1 - y0);
                const float cy = (y0 + y1) * 0.5f;
                if (thick > 0.f)
                {
                    out.quads.push_back(Filled(x0, cy - thick * 0.5f, x1, cy + thick * 0.5f, slider->trackColour, 1.f, thick * 0.5f, entity.id()));
                    Shade(out.quads.back().colour, look);
                    if (at > x0)
                    {
                        out.quads.push_back(Filled(x0, cy - thick * 0.5f, at, cy + thick * 0.5f, slider->fillColour, 1.f, thick * 0.5f, entity.id()));
                        Shade(out.quads.back().colour, look);
                    }
                }
            }
        }

        // A Toggle's mark and a Slider's handle (over the element's Image).
        void AddMarks(UiDrawList& out, flecs::entity entity, float x0, float y0, float x1, float y1, float radius, float pixelsPerPoint,
            const ControlLook& look)
        {
            if (const Toggle* toggle = entity.try_get<Toggle>(); toggle && toggle->present && look.mark > 0.f)
            {
                // Grows in from its centre as it comes on, and fades (U4a).
                const float size = std::min(x1 - x0, y1 - y0);
                const float inset = size * 0.22f + size * 0.28f * (1.f - look.mark);
                out.quads.push_back(Filled(x0 + inset, y0 + inset, x1 - inset, y1 - inset, toggle->markColour, look.mark,
                    std::max(radius - size * 0.11f, 0.f), entity.id()));
            }
            if (const Slider* slider = entity.try_get<Slider>(); slider && slider->present && slider->handleSize > 0.f)
            {
                const float range = slider->maximum - slider->minimum;
                const float v = range != 0.f ? std::clamp((slider->value - slider->minimum) / range, 0.f, 1.f) : 0.f;
                const float handle = slider->handleSize * pixelsPerPoint;
                const float cx = x0 + handle * 0.5f + (x1 - x0 - handle) * v, cy = (y0 + y1) * 0.5f;
                UiDrawQuad q = Filled(cx - handle * 0.5f, cy - handle * 0.5f, cx + handle * 0.5f, cy + handle * 0.5f, slider->handleColour, 1.f,
                    handle * 0.5f, entity.id());
                q.shadowSize = 2.f * pixelsPerPoint, q.shadowOffset = 1.f * pixelsPerPoint, q.shadowOpacity = 0.35f;
                Shade(q.colour, look);
                out.quads.push_back(q);
            }
        }

        // Where an element's drawing goes, with what's above it applied: x' = scale x + offset, its
        // colours' opacity times `opacity`.
        struct Placing
        {
            float scale = 1.f, offsetX = 0.f, offsetY = 0.f, opacity = 1.f;
        };

        void Place(UiDrawList& out, size_t first, const Placing& p)
        {
            if (p.scale == 1.f && p.offsetX == 0.f && p.offsetY == 0.f && p.opacity == 1.f)
                return;
            for (size_t i = first; i < out.quads.size(); ++i)
            {
                UiDrawQuad& q = out.quads[i];
                q.x0 = q.x0 * p.scale + p.offsetX, q.x1 = q.x1 * p.scale + p.offsetX;
                q.y0 = q.y0 * p.scale + p.offsetY, q.y1 = q.y1 * p.scale + p.offsetY;
                q.baseline = q.baseline * p.scale + p.offsetY;
                q.radius *= p.scale, q.border *= p.scale, q.shadowSize *= p.scale, q.shadowOffset *= p.scale;
                q.pixelsPerTexel *= p.scale;
                q.colour[3] *= p.opacity, q.borderColour[3] *= p.opacity, q.shadowOpacity *= p.opacity;
            }
        }
    }

    namespace
    {
        // What the Scroll Views above an element do to it (U5a): moved by how far they are scrolled,
        // cut to where they overlap. Pixels.
        struct Scrolled
        {
            float shiftX = 0.f, shiftY = 0.f;
            bool clipped = false;
            float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f, radius = 0.f;
            // (U6a) Under an element that follows a place in the world: not drawn while that place is
            // out of the picture or too far, and faded as it nears too far.
            bool hidden = false;
            float opacity = 1.f;
        };

        // The quads from `first` on cut to `cut`; the ones wholly outside it taken out.
        void Cut(UiDrawList& out, size_t first, const Scrolled& cut)
        {
            if (!cut.clipped)
                return;
            size_t kept = first;
            for (size_t i = first; i < out.quads.size(); ++i)
            {
                UiDrawQuad& q = out.quads[i];
                const float reach = q.glyph ? std::abs(q.slant) * (q.y1 - q.y0) + 1.f
                                            : (q.shadowOpacity > 0.f ? q.shadowSize + std::abs(q.shadowOffset) : 0.f) + 1.f;
                if (q.x1 + reach <= cut.x0 || q.x0 - reach >= cut.x1 || q.y1 + reach <= cut.y0 || q.y0 - reach >= cut.y1)
                    continue;
                q.clipped = true;
                q.clipX0 = cut.x0, q.clipY0 = cut.y0, q.clipX1 = cut.x1, q.clipY1 = cut.y1, q.clipRadius = cut.radius;
                if (kept != i)
                    out.quads[kept] = q;
                ++kept;
            }
            out.quads.resize(kept);
        }
    }

    namespace
    {
        // A Text Field (U6b): what it holds (or its placeholder, faint) in its Text's font, cut to its
        // box inside its padding; while it is typed into, the selection behind the letters and the
        // caret, the text moved left as far as keeps the caret in the box.
        void AddField(UiDrawList& out, const UiTextContext& text, flecs::entity entity, const Label& label, const UiTextField& field,
            const UiBox& b, float padX, float scale, const Scrolled& cut)
        {
            uint32_t fontId = 0;
            const UiFont* font = text.fonts ? FontFor(text, label, fontId) : nullptr;
            if (!font)
            {
                // No font to draw with: still a field, typed into at its end.
                UiTextFieldDrawn plain;
                plain.entity = entity.id();
                plain.inner = { (b.x + padX) * scale, b.y * scale, std::max(b.width - 2.f * padX, 0.f) * scale, b.height * scale };
                plain.places = { int(field.text.size()) };
                plain.stops = { plain.inner.x };
                out.fields.push_back(std::move(plain));
                return;
            }
            const UiTextFieldState* state = entity.try_get<UiTextFieldState>();
            const bool editing = state && state->editing;
            const bool faint = field.text.empty();
            Label shown = label;
            shown.text = faint ? field.placeholder : field.text;
            shown.wrap = false, shown.shrinkToFit = false, shown.align = 0;
            if (faint)
                shown.opacity *= 0.45f;
            if (!field.interactable)
                shown.opacity *= 0.4f;
            const UiBox inner{ b.x + padX, b.y, std::max(b.width - 2.f * padX, 0.f), b.height };

            // Where the caret sits before each character of what it holds, and after the last: the pen
            // of the first letter at or after that byte (a ligature's inside snaps to its start).
            UiTextFieldDrawn drawn;
            drawn.entity = entity.id();
            float endPen = 0.f, textHeight = shown.size;
            std::vector<float> stops;
            {
                const UiFonts::Laid& laid = text.fonts->Layout(fontId, *font, field.text, shown.size, shown.lineSpacing, 0.f, true);
                textHeight = laid.layout.height > 0.f ? laid.layout.height : shown.size * 1.2f;
                for (const UiGlyphPlacement& g : laid.layout.glyphs)
                    endPen = std::max(endPen, g.x - g.lead + g.advance);
                for (int place = 0;; place = UiTextNext(field.text, place))
                {
                    float x = endPen;
                    for (const UiGlyphPlacement& g : laid.layout.glyphs)
                        if (int(g.at) >= place)
                        {
                            x = g.x - g.lead;
                            break;
                        }
                    drawn.places.push_back(place);
                    stops.push_back(x);
                    if (place >= int(field.text.size()))
                        break;
                }
            }
            auto stopAt = [&](int place) {
                for (size_t i = 0; i < drawn.places.size(); ++i)
                    if (drawn.places[i] >= place)
                        return stops[i];
                return endPen;
            };
            float scroll = 0.f;
            if (editing)
            {
                const float caret = stopAt(state->caret), room = std::max(inner.width - 2.f, 1.f);
                scroll = state->scroll;
                if (caret - scroll > room)
                    scroll = caret - room;
                if (caret - scroll < 0.f)
                    scroll = caret;
                scroll = std::clamp(scroll, 0.f, std::max(endPen - room, 0.f));
                if (scroll != state->scroll)
                    entity.ensure<UiTextFieldState>().scroll = scroll;   // (kept for the next frame)
            }
            const float down = shown.alignDown == 1 ? (b.height - textHeight) * 0.5f : shown.alignDown == 2 ? b.height - textHeight : 0.f;
            const size_t first = out.quads.size();
            if (editing && state->caret != state->anchor)
            {
                const float from = stopAt(std::min(state->caret, state->anchor)), to = stopAt(std::max(state->caret, state->anchor));
                out.quads.push_back(Filled((inner.x - scroll + from) * scale, (b.y + down) * scale, (inner.x - scroll + to) * scale,
                    (b.y + down + textHeight) * scale, field.selectionColour, 0.5f * shown.opacity, 0.f, entity.id()));
            }
            if (!shown.text.empty() && shown.opacity > 0.f)
                AddText(out, text, shown, UiBox{ inner.x - scroll, b.y, std::max(inner.width, 1.f), b.height }, scale, entity.id(), true);
            // The caret: shown for half a second after it moves, then blinking.
            if (editing && (state->blink < 0.5f || std::fmod(state->blink, 1.f) < 0.5f))
            {
                const float x = std::round((inner.x - scroll + stopAt(state->caret)) * scale);
                const float wide = std::max(std::round(1.5f * scale), 1.f);
                out.quads.push_back(Filled(x, (b.y + down) * scale, x + wide, (b.y + down + textHeight) * scale, label.colour, label.opacity, 0.f,
                    entity.id()));
            }
            // Cut to its box inside the padding (and to what already cuts it).
            Scrolled within = cut;
            const float x0 = inner.x * scale, x1 = (inner.x + inner.width) * scale, y0 = b.y * scale, y1 = (b.y + b.height) * scale;
            within.x0 = cut.clipped ? std::max(cut.x0, x0) : x0, within.x1 = cut.clipped ? std::min(cut.x1, x1) : x1;
            within.y0 = cut.clipped ? std::max(cut.y0, y0) : y0, within.y1 = cut.clipped ? std::min(cut.y1, y1) : y1;
            within.clipped = true;
            within.radius = 0.f;
            Cut(out, first, within);
            drawn.inner = { x0, y0, x1 - x0, y1 - y0 };
            for (float stop : stops)
                drawn.stops.push_back((inner.x - scroll + stop) * scale);
            out.fields.push_back(std::move(drawn));
        }
    }

    bool UiProject(const UiWorldView& view, const donut::math::float3& place, float aspect, float& u, float& v, float& depth)
    {
        using namespace donut::math;
        const float3 to = place - view.position;
        depth = dot(to, view.forward);
        const float x = dot(to, view.right), y = dot(to, view.up);
        const float tanY = std::max(view.tanHalfFovY, 1e-4f), tanX = tanY * std::max(aspect, 1e-4f);
        if (depth > 1e-4f)
        {
            u = 0.5f + 0.5f * x / (depth * tanX);
            v = 0.5f - 0.5f * y / (depth * tanY);
            return true;
        }
        // Behind (or beside) the camera: far out of the picture on the side to turn towards (straight
        // behind: below), so a marker kept at the edge waits on that side.
        const float length = std::sqrt(x * x + y * y);
        const float dx = length > 1e-4f ? x / length : 0.f, dy = length > 1e-4f ? y / length : -1.f;
        u = 0.5f + 1.0e4f * dx;
        v = 0.5f - 1.0e4f * dy;
        return false;
    }

    void CollectUi(const SceneDocument& document, SceneWorld& world, float pixelsWide, float pixelsTall, const UiTextureSize& textureSize,
        UiDrawList& out, const UiTextContext& text, const UiWorldView& worldView, const std::string* onTexture)
    {
        out = {};
        if (text.fonts)
            text.fonts->BeginFrame();
        if (!(pixelsWide > 0.f) || !(pixelsTall > 0.f))
            return;
        // The Screens that show: on, in this stage, by Order then where they are in the Hierarchy.
        struct Shown
        {
            flecs::entity entity;
            int order;
            uint32_t line;
            uint32_t part;
        };
        std::vector<Shown> screens;
        uint32_t found = 0;
        world.World().each([&](flecs::entity entity, const Screen& screen) {
            if (!screen.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            // (U6c) Only the ones that show where this list is drawn.
            if (onTexture && (screen.showsOn == 1 ? screen.texture : std::string()) != *onTexture)
                return;
            if (onTexture && onTexture->empty() && screen.showsOn == 1)
                return;   // (a Screen for a texture with none chosen: nowhere)
            const flecs::entity owner = SceneDocument::OwnerOf(entity);
            const InstanceInfo* info = owner ? owner.try_get<InstanceInfo>() : nullptr;
            screens.push_back({ entity, screen.order, info ? info->order : 0u, found++ });
        });
        std::sort(screens.begin(), screens.end(), [](const Shown& a, const Shown& b) {
            return a.order != b.order ? a.order < b.order : a.line != b.line ? a.line < b.line : a.part < b.part;
        });

        const float scale = pixelsTall / kUiScreenHeight;   // pixels a point
        out.pixelsPerPoint = scale;
        const float widthPoints = pixelsWide / scale;
        for (const Shown& shown : screens)
        {
            Tree tree;
            tree.elements.emplace_back();   // the Screen: the whole screen
            tree.entities.push_back(shown.entity);
            AddChildren(document, shown.entity, 0, tree, textureSize, text, 0);
            std::vector<UiBox> boxes;
            LayoutUi(tree.elements, 0, widthPoints, kUiScreenHeight, boxes);
            out.elements += uint32_t(tree.elements.size() - 1);

            // Each element's placing (a pressed Button's smaller size, a faded one's opacity), passed
            // down to everything under it.
            std::vector<Placing> placings(tree.elements.size());
            std::vector<uint32_t> parents(tree.elements.size(), 0);
            for (uint32_t e = 0; e < tree.elements.size(); ++e)
                for (uint32_t c : tree.elements[e].children)
                    parents[c] = e;

            // Scroll Views (U5a): everything under one is moved by how far it is scrolled, whole pixels,
            // and cut to its box. Parents come before their children in the tree, so one pass passes
            // both down. `ends[i]`: one past the last element under i.
            const size_t count = tree.elements.size();
            std::vector<Scrolled> scrolled(count);
            std::vector<uint32_t> ends(count, 0);
            for (size_t i = count; i-- > 0;)
            {
                ends[i] = std::max(ends[i], uint32_t(i + 1));
                if (i > 0)
                    ends[parents[i]] = std::max(ends[parents[i]], ends[i]);
            }
            std::vector<int> areaOf(count, -1);   // an element's own Scroll View, in out.scrolls
            for (size_t i = 1; i < count; ++i)
            {
                Scrolled mine = scrolled[i];   // (what its parent gave it)
                const flecs::entity entity = tree.entities[i];
                // U6a: an element that follows a place in the world is moved, with all under it, to
                // where that place shows (as a Scroll View moves its contents), or hidden.
                if (const UiFollow* follow = entity.try_get<UiFollow>(); follow && follow->present && worldView.valid && !mine.hidden)
                {
                    using namespace donut::math;
                    float3 place = follow->position;
                    bool known = true;
                    if (!follow->target.empty())
                    {
                        const flecs::entity target = document.Referenced(entity, follow->target);
                        const WorldTransform* at = target && target.is_alive() ? target.try_get<WorldTransform>() : nullptr;
                        known = at != nullptr;   // (its object gone: hidden)
                        if (at)
                            place = at->value.m_translation;
                    }
                    place += follow->offset;
                    float u = 0.f, v = 0.f, depth = 0.f;
                    const bool inFront = UiProject(worldView, place, pixelsWide / pixelsTall, u, v, depth);
                    const float away = length(place - worldView.position);
                    float opacity = 1.f;
                    if (follow->maxDistance > 0.f)
                        opacity = follow->fadeDistance > 0.f ? std::clamp((follow->maxDistance - away) / follow->fadeDistance, 0.f, 1.f)
                                                             : (away <= follow->maxDistance ? 1.f : 0.f);
                    float px = u * pixelsWide, py = v * pixelsTall;
                    const bool inPicture = inFront && px >= 0.f && px <= pixelsWide && py >= 0.f && py <= pixelsTall;
                    if (!known || !(opacity > 0.f) || !std::isfinite(px + py) || (!inPicture && follow->offScreen == 0))
                        mine.hidden = true;
                    else
                    {
                        const UiBox& b = boxes[i];
                        const float w = std::round(b.width * scale), h = std::round(b.height * scale);
                        if (!inPicture)
                        {
                            // Kept at the edge: along the line from the picture's middle towards the
                            // place, as far as its margin (its whole box inside the picture).
                            const float margin = std::max(follow->edgeMargin, 0.f) * scale;
                            const float cx = pixelsWide * 0.5f, cy = pixelsTall * 0.5f;
                            const float roomX = std::max(cx - margin - w * 0.5f, 1.f), roomY = std::max(cy - margin - h * 0.5f, 1.f);
                            const float dx = px - cx, dy = py - cy;
                            const float reach = std::max(std::abs(dx) / roomX, std::abs(dy) / roomY);
                            px = cx + (reach > 0.f ? dx / reach : 0.f);
                            py = cy + (reach > 0.f ? dy / reach : roomY);
                            // (There its middle sits on the spot, whatever its pivot.)
                            mine.shiftX = std::round(b.x * scale) - std::round(px - w * 0.5f);
                            mine.shiftY = std::round(b.y * scale) - std::round(py - h * 0.5f);
                        }
                        else
                        {
                            const float top = follow->pivot == 0 ? py - h : follow->pivot == 1 ? py - h * 0.5f : py;
                            mine.shiftX = std::round(b.x * scale) - std::round(px - w * 0.5f);
                            mine.shiftY = std::round(b.y * scale) - std::round(top);
                        }
                        mine.opacity *= opacity;
                    }
                    scrolled[i] = mine;
                }
                const ScrollView* view = entity.try_get<ScrollView>();
                if (!view || !view->present)
                {
                    for (uint32_t c : tree.elements[i].children)
                        scrolled[c] = mine;
                    continue;
                }
                const UiBox& b = boxes[i];
                // Its contents: as far as its children reach, with its padding after the last.
                float right = b.width, bottom = b.height;
                for (uint32_t c : tree.elements[i].children)
                {
                    right = std::max(right, boxes[c].x + boxes[c].width - b.x + std::max(tree.elements[i].paddingX, 0.f));
                    bottom = std::max(bottom, boxes[c].y + boxes[c].height - b.y + std::max(tree.elements[i].paddingY, 0.f));
                }
                // A List (U5b): room for all its items, though only the rows in view exist.
                if (const UiList* list = entity.try_get<UiList>(); list && list->present && list->count > 0 && view->direction != 1)
                    bottom = std::max(bottom, UiListLength(list->count, list->rowHeight, list->gap) + 2.f * std::max(tree.elements[i].paddingY, 0.f));
                const Panel* panel = entity.try_get<Panel>();
                const float border = panel && panel->present ? std::max(panel->borderWidth, 0.f) : 0.f;
                UiScrollArea area;
                area.entity = entity.id();
                area.down = view->direction != 1;
                area.across = view->direction != 0;
                const float x0 = std::round(b.x * scale) - mine.shiftX, y0 = std::round(b.y * scale) - mine.shiftY;
                const float x1 = std::round((b.x + b.width) * scale) - mine.shiftX, y1 = std::round((b.y + b.height) * scale) - mine.shiftY;
                const float edge = std::round(border * scale);
                area.view = { x0 + edge, y0 + edge, std::max(x1 - x0 - 2.f * edge, 0.f), std::max(y1 - y0 - 2.f * edge, 0.f) };
                area.contentWidth = std::max(right * scale - 2.f * edge, area.view.width);
                area.contentHeight = std::max(bottom * scale - 2.f * edge, area.view.height);
                // How far it is scrolled: eased while playing (ui/UiInteraction), its position otherwise.
                const float mostX = area.across ? UiScrollMost(area.contentWidth, area.view.width) : 0.f;
                const float mostY = area.down ? UiScrollMost(area.contentHeight, area.view.height) : 0.f;
                const UiScrollState* state = entity.try_get<UiScrollState>();
                float shownX = (state && state->eased ? state->shownX : view->positionX) * scale;
                float shownY = (state && state->eased ? state->shownY : view->positionY) * scale;
                shownX = std::clamp(std::isfinite(shownX) ? shownX : 0.f, 0.f, mostX) + (state && state->eased && mostX > 0.f ? state->stretchX * scale : 0.f);
                shownY = std::clamp(std::isfinite(shownY) ? shownY : 0.f, 0.f, mostY) + (state && state->eased && mostY > 0.f ? state->stretchY * scale : 0.f);
                area.shownX = std::round(shownX);
                area.shownY = std::round(shownY);
                area.clipped = mine.clipped;
                area.clip = { mine.x0, mine.y0, mine.x1 - mine.x0, mine.y1 - mine.y0 };
                // Its bars, by its Scrollbar: always, when the contents don't fit, while scrolling (shown
                // while editing, where nothing scrolls), never.
                const float quiet = state && state->eased ? state->quiet : 0.f;
                const float fade = view->scrollbar == 2 ? std::clamp(1.f - (quiet - kUiScrollBarStays) / kUiScrollBarFades, 0.f, 1.f) : 1.f;
                const bool barDown = area.down && view->scrollbar != 3 && (view->scrollbar == 0 || mostY > 0.f) && fade > 0.f;
                const bool barAcross = area.across && view->scrollbar != 3 && (view->scrollbar == 0 || mostX > 0.f) && fade > 0.f;
                area.bars = UiScrollBarsFor(area.view, area.contentWidth, area.contentHeight, area.shownX, area.shownY, barDown, barAcross,
                    std::round(std::max(view->barThickness, 0.f) * scale), scale);
                areaOf[i] = int(out.scrolls.size());
                out.scrolls.push_back(area);

                Scrolled below = mine;
                below.shiftX += area.shownX;
                below.shiftY += area.shownY;
                const float vx1 = area.view.x + area.view.width, vy1 = area.view.y + area.view.height;
                below.x0 = mine.clipped ? std::max(mine.x0, area.view.x) : area.view.x;
                below.y0 = mine.clipped ? std::max(mine.y0, area.view.y) : area.view.y;
                below.x1 = mine.clipped ? std::min(mine.x1, vx1) : vx1;
                below.y1 = mine.clipped ? std::min(mine.y1, vy1) : vy1;
                below.clipped = true;
                below.radius = std::max((panel && panel->present ? panel->cornerRadius * scale : 0.f) - edge, 0.f);
                for (uint32_t c : tree.elements[i].children)
                    scrolled[c] = below;
            }
            // A Scroll View's bars go over its contents: drawn once everything under it has been.
            std::vector<uint32_t> barsWaiting;
            auto drawBars = [&](size_t before) {
                while (!barsWaiting.empty() && ends[barsWaiting.back()] <= before)
                {
                    const uint32_t at = barsWaiting.back();
                    barsWaiting.pop_back();
                    const UiScrollArea& area = out.scrolls[size_t(areaOf[at])];
                    const flecs::entity entity = tree.entities[at];
                    const ScrollView* view = entity.try_get<ScrollView>();
                    if (!view)
                        continue;
                    const UiScrollState* state = entity.try_get<UiScrollState>();
                    const float quiet = state && state->eased ? state->quiet : 0.f;
                    const float fade = view->scrollbar == 2 ? std::clamp(1.f - (quiet - kUiScrollBarStays) / kUiScrollBarFades, 0.f, 1.f) : 1.f;
                    const size_t first = out.quads.size();
                    for (const UiScrollBar* bar : { &area.bars.down, &area.bars.across })
                    {
                        if (!bar->shown)
                            continue;
                        const float round = std::min(bar->track.width, bar->track.height) * 0.5f;
                        out.quads.push_back(Filled(bar->track.x, bar->track.y, bar->track.x + bar->track.width, bar->track.y + bar->track.height,
                            view->barColour, 0.6f * fade, round, entity.id()));
                        out.quads.push_back(Filled(bar->handle.x, bar->handle.y, bar->handle.x + bar->handle.width,
                            bar->handle.y + bar->handle.height, view->handleColour, fade, round, entity.id()));
                    }
                    Cut(out, first, scrolled[at]);
                    Place(out, first, placings[at]);
                }
            };

            // Front to back is the Hierarchy's order read top to bottom, parents under their children:
            // the order the tree was made in.
            for (size_t i = 1; i < tree.elements.size(); ++i)
            {
                drawBars(i);
                const flecs::entity entity = tree.entities[i];
                const Scrolled& cut = scrolled[i];
                // Edges on whole pixels, so a 1-point border stays sharp.
                UiBox b = boxes[i];
                const float x0 = std::round(b.x * scale) - cut.shiftX, y0 = std::round(b.y * scale) - cut.shiftY;
                const float x1 = std::round((b.x + b.width) * scale) - cut.shiftX, y1 = std::round((b.y + b.height) * scale) - cut.shiftY;
                b.x -= cut.shiftX / scale, b.y -= cut.shiftY / scale;   // (its text is placed from the box in points)
                out.boxes.push_back({ entity.id(), UiBox{ x0, y0, x1 - x0, y1 - y0 } });
                out.clips.push_back(cut.clipped ? UiBox{ cut.x0, cut.y0, std::max(cut.x1 - cut.x0, 0.f), std::max(cut.y1 - cut.y0, 0.f) }
                                                : UiBox{ 0.f, 0.f, -1.f, -1.f });
                if (cut.hidden)
                    out.clips.back() = UiBox{ 0.f, 0.f, 0.f, 0.f };   // (nothing of it for the pointer to reach)
                if (areaOf[i] >= 0 && !cut.hidden)
                    barsWaiting.push_back(uint32_t(i));
                const ControlLook look = LookOf(entity);
                Placing& placing = placings[i];
                placing = placings[parents[i]];
                placing.opacity *= look.opacity;
                if (look.scale != 1.f)
                {
                    // About its centre, inside what's above it: x -> s x + c (1 - s), then the parent's.
                    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
                    placing.offsetX += placing.scale * cx * (1.f - look.scale);
                    placing.offsetY += placing.scale * cy * (1.f - look.scale);
                    placing.scale *= look.scale;
                }
                const size_t first = out.quads.size();
                if (x1 <= x0 || y1 <= y0 || cut.hidden)
                    continue;
                // Wholly outside the Scroll View it is in: nothing of it made (a long list draws, and
                // lays out its words for, only the rows that show). Its shadow may reach back in.
                if (cut.clipped)
                {
                    const Panel* p = entity.try_get<Panel>();
                    const float reach = (p && p->present && p->shadowOpacity > 0.f ? (std::max(p->shadowSize, 0.f) + std::abs(p->shadowOffset)) * scale : 0.f)
                        + 4.f * scale;
                    if (x1 + reach <= cut.x0 || x0 - reach >= cut.x1 || y1 + reach <= cut.y0 || y0 - reach >= cut.y1)
                        continue;
                }
                const Panel* shownPanel = entity.try_get<Panel>();
                const float radius = shownPanel && shownPanel->present ? std::max(shownPanel->cornerRadius * scale, 0.f) : 0.f;
                if (look.ring > 0.f && look.opacity > 0.f)
                {
                    // Focused (U3b): a light ring just outside it, behind it (fading in and out: U4a).
                    const float grow = std::max(3.f * scale, 1.f);
                    UiDrawQuad ring = Filled(x0 - grow, y0 - grow, x1 + grow, y1 + grow, donut::math::float3(0.92f, 0.94f, 1.f), 0.9f * look.ring,
                        radius + grow, entity.id());
                    out.quads.push_back(ring);
                }
                if (const Panel* panel = entity.try_get<Panel>(); panel && panel->present && panel->opacity > 0.f)
                {
                    UiDrawQuad q;
                    q.x0 = x0, q.y0 = y0, q.x1 = x1, q.y1 = y1;
                    SetColour(q.colour, panel->colour, panel->opacity);
                    q.radius = std::max(panel->cornerRadius * scale, 0.f);
                    q.border = std::max(panel->borderWidth * scale, 0.f);
                    SetColour(q.borderColour, panel->borderColour, panel->opacity);
                    q.shadowSize = std::max(panel->shadowSize * scale, 0.f);
                    q.shadowOffset = panel->shadowOffset * scale;
                    q.shadowOpacity = std::clamp(panel->shadowOpacity * panel->opacity, 0.f, 1.f);
                    q.entity = entity.id();
                    Shade(q.colour, look);
                    Shade(q.borderColour, look);
                    out.quads.push_back(q);
                }
                AddFills(out, entity, x0, y0, x1, y1, radius, scale, look);
                if (const UiImage* image = entity.try_get<UiImage>(); image && image->present && !image->texture.empty() && image->opacity > 0.f)
                {
                    UiDrawQuad q;
                    q.x0 = x0, q.y0 = y0, q.x1 = x1, q.y1 = y1;
                    uint32_t w = 0, h = 0;
                    if (image->keepAspect && textureSize && textureSize(image->texture, w, h) && w > 0 && h > 0)
                    {
                        // As big as fits at the picture's shape, centred.
                        const float fit = std::min((x1 - x0) / float(w), (y1 - y0) / float(h));
                        const float iw = float(w) * fit, ih = float(h) * fit;
                        q.x0 = std::round(x0 + ((x1 - x0) - iw) * 0.5f);
                        q.y0 = std::round(y0 + ((y1 - y0) - ih) * 0.5f);
                        q.x1 = q.x0 + std::round(iw);
                        q.y1 = q.y0 + std::round(ih);
                    }
                    SetColour(q.colour, image->tint, image->opacity);
                    Shade(q.colour, look);
                    q.texture = TextureIndex(out, image->texture);
                    q.entity = entity.id();
                    out.quads.push_back(q);
                }
                AddMarks(out, entity, x0, y0, x1, y1, radius, scale, look);
                const UiTextField* field = entity.try_get<UiTextField>();
                const Label* label = entity.try_get<Label>();
                const size_t afterField = out.quads.size();
                if (field && field->present && label && label->present)
                    AddField(out, text, entity, *label, *field, b, std::max(tree.elements[i].paddingX, 0.f), scale, cut);
                else if (label && label->present && label->opacity > 0.f && !label->text.empty())
                    AddText(out, text, *label, b, scale, entity.id());
                // (A Text Field's own drawing is cut already, tighter: only what came before it here.)
                {
                    const std::vector<UiDrawQuad> fieldQuads(out.quads.begin() + std::ptrdiff_t(afterField), out.quads.end());
                    const bool isField = field && field->present && label && label->present;
                    if (isField)
                        out.quads.resize(afterField);
                    Cut(out, first, cut);
                    if (isField)
                        out.quads.insert(out.quads.end(), fieldQuads.begin(), fieldQuads.end());
                }
                if (cut.opacity < 1.f)   // (following a place nearly too far away: faded)
                    for (size_t q = first; q < out.quads.size(); ++q)
                        out.quads[q].colour[3] *= cut.opacity, out.quads[q].borderColour[3] *= cut.opacity, out.quads[q].shadowOpacity *= cut.opacity;
                Place(out, first, placing);
            }
            drawBars(tree.elements.size());
        }
    }
}
