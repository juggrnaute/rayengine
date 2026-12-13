// RayEngine - the game UI's controls while playing (ui/UiInteraction.h).
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiInteraction.h"

#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiScene.h"
#include "ui/UiScroll.h"
#include "ui/UiTextEdit.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ray
{
    namespace
    {
        // Whether something is drawn for it (a box the pointer can't see through): a Rect with only
        // children to place (a Stack) lets the pointer through to what's under it.
        bool Drawn(flecs::entity e)
        {
            auto shows = [](const auto* c) { return c && c->present; };
            return shows(e.try_get<Panel>()) || shows(e.try_get<UiImage>()) || shows(e.try_get<Label>()) || shows(e.try_get<Button>())
                || shows(e.try_get<Toggle>()) || shows(e.try_get<Slider>()) || shows(e.try_get<ProgressBar>());
        }

        // A control's field changed by the player (a Toggle's on, a Slider's value): through its type's
        // own description, as code and the Inspector change it, so the values code reads (the
        // recorded ones) change with the component the engine draws. (Set on the component alone,
        // the code kept reading the old value: 2026-11-12, "Toggle On never fires", "Slider
        // never shows any text output except Slider at 0.5".)
        void SetField(flecs::entity entity, const char* typeName, const char* field, const Json::Value& value)
        {
            const ValueType* type = FindValueType(typeName);
            if (!type)
                return;
            const Json::Value* current = CurrentValues(entity, *type);
            Json::Value fields = current ? *current : Json::Value(Json::objectValue);
            fields[field] = value;
            type->set(entity, fields, true);   // (this object's own: never the prefab's)
        }

        bool Inside(const UiBox& b, float x, float y) { return x >= b.x && y >= b.y && x < b.x + b.width && y < b.y + b.height; }

        // Whether the pointer reaches the box at `index`: not where a Scroll View it is in has cut it away.
        bool Reached(const UiDrawList& drawn, size_t index, float x, float y)
        {
            return index >= drawn.clips.size() || drawn.clips[index].width < 0.f || Inside(drawn.clips[index], x, y);
        }

        const UiBox* BoxOf(const UiDrawList& drawn, flecs::entity_t entity)
        {
            for (const auto& [e, box] : drawn.boxes)
                if (e == entity)
                    return &box;
            return nullptr;
        }

        // Where along a Slider's box the pointer at `x` is (0 to 1): between the handle's centre at
        // either end.
        float SliderShare(const Slider& slider, const UiBox& box, float x, float pixelsPerPoint)
        {
            const float handle = std::max(slider.handleSize, 0.f) * pixelsPerPoint;
            const float span = box.width - handle;
            if (!(span > 0.f))
                return x >= box.x + box.width * 0.5f ? 1.f : 0.f;
            return std::clamp((x - (box.x + handle * 0.5f)) / span, 0.f, 1.f);
        }
    }

    flecs::entity_t UiControlOf(flecs::entity entity)
    {
        for (flecs::entity e = entity; e && e.is_alive(); e = SceneWorld::ParentOf(e))
        {
            if (e.has<Screen>())
                return 0;
            const Button* b = e.try_get<Button>();
            const Toggle* t = e.try_get<Toggle>();
            const Slider* s = e.try_get<Slider>();
            const UiTextField* f = e.try_get<UiTextField>();
            if ((b && b->present) || (t && t->present) || (s && s->present) || (f && f->present))
                return e.id();
        }
        return 0;
    }

    bool UiInteractable(flecs::entity control)
    {
        if (const Button* b = control.try_get<Button>(); b && b->present)
            return b->interactable;
        if (const Toggle* t = control.try_get<Toggle>(); t && t->present)
            return t->interactable;
        if (const Slider* s = control.try_get<Slider>(); s && s->present)
            return s->interactable;
        if (const UiTextField* f = control.try_get<UiTextField>(); f && f->present)
            return f->interactable;
        return false;
    }

    namespace
    {
        // The Screen a control is under (0: none).
        flecs::entity_t ScreenOf(flecs::entity e)
        {
            for (; e && e.is_alive(); e = SceneWorld::ParentOf(e))
                if (e.has<Screen>())
                    return e.id();
            return 0;
        }

        struct Candidate
        {
            flecs::entity_t entity;
            float x, y;   // its box's centre
            UiBox box;
        };

        // The controls focus can go to: interactable ones drawn on the topmost Screen that has any (a
        // pause menu over the HUD keeps it).
        std::vector<Candidate> FocusCandidates(flecs::world& world, const UiDrawList& drawn)
        {
            std::vector<Candidate> all;
            std::vector<flecs::entity_t> screens;
            for (const auto& [id, box] : drawn.boxes)
            {
                const flecs::entity e(world, id);
                if (!e.is_alive() || box.width <= 0.f || box.height <= 0.f || UiControlOf(e) != id || !UiInteractable(e))
                    continue;
                all.push_back({ id, box.x + box.width * 0.5f, box.y + box.height * 0.5f, box });
                screens.push_back(ScreenOf(e));
            }
            if (all.empty())
                return all;
            const flecs::entity_t top = screens.back();   // (Screens are drawn bottom to top)
            std::vector<Candidate> shown;
            for (size_t i = 0; i < all.size(); ++i)
                if (screens[i] == top)
                    shown.push_back(all[i]);
            return shown;
        }
    }

    void UiInteraction::Navigate(flecs::world& world, const UiDrawList& drawn, const UiNavigation& navigation)
    {
        const std::vector<Candidate> candidates = FocusCandidates(world, drawn);
        const Candidate* now = nullptr;
        for (const Candidate& c : candidates)
            if (c.entity == m_focused)
                now = &c;
        if (!now)
            m_focused = 0;   // (gone, faded, or another Screen came on top)
        const bool asked = navigation.x != 0 || navigation.y != 0 || navigation.press;
        if (!asked || candidates.empty())
            return;
        m_focusShown = true;
        if (!now)
        {
            // The first press only shows focus, on the top-left control (reading order).
            const Candidate* first = &candidates.front();
            for (const Candidate& c : candidates)
                if (c.y < first->y - 1.f || (std::abs(c.y - first->y) <= 1.f && c.x < first->x))
                    first = &c;
            m_focused = first->entity;
            return;
        }
        const flecs::entity control(world, m_focused);
        auto changed = [&]() -> UiControlState& {
            if (!control.has<UiControlState>())
                control.set<UiControlState>({});
            return control.ensure<UiControlState>();
        };
        // A Slider takes left and right as its value: a tenth of its range a press (one, for whole numbers).
        if (navigation.x != 0)
            if (const Slider* slider = control.try_get<Slider>(); slider && slider->present)
            {
                const float lo = std::min(slider->minimum, slider->maximum), hi = std::max(slider->minimum, slider->maximum);
                const float step = slider->wholeNumbers ? 1.f : (hi - lo) * 0.1f;
                const float sign = slider->maximum >= slider->minimum ? 1.f : -1.f;
                float value = std::clamp(slider->value + float(navigation.x) * step * sign, lo, hi);
                if (slider->wholeNumbers)
                    value = std::round(value);
                if (value != slider->value)
                {
                    SetField(control, "Slider", "value", Json::Value(double(value)));
                    changed().changed = true;
                }
                return;
            }
        if (navigation.x != 0 || navigation.y != 0)
        {
            // The nearest that way, edge to edge, leaning towards the ones straight ahead (no lists to
            // fill in): how far ahead its near edge is, plus twice the gap to the side (none where
            // they overlap: a box right under another is straight below it, wherever its centre is).
            const Candidate* best = nullptr;
            float bestScore = 0.f;
            const UiBox& from = now->box;
            for (const Candidate& c : candidates)
            {
                if (c.entity == now->entity)
                    continue;
                const UiBox& to = c.box;
                const float centreAhead = navigation.x != 0 ? (c.x - now->x) * float(navigation.x) : (c.y - now->y) * float(navigation.y);
                if (centreAhead <= 1.f)
                    continue;   // (not that way)
                float ahead, aside;
                if (navigation.x != 0)
                {
                    ahead = navigation.x > 0 ? to.x - (from.x + from.width) : from.x - (to.x + to.width);
                    aside = std::max({ 0.f, to.y - (from.y + from.height), from.y - (to.y + to.height) });
                }
                else
                {
                    ahead = navigation.y > 0 ? to.y - (from.y + from.height) : from.y - (to.y + to.height);
                    aside = std::max({ 0.f, to.x - (from.x + from.width), from.x - (to.x + to.width) });
                }
                ahead = std::max(ahead, 0.f);
                if (aside > centreAhead * 2.f)
                    continue;   // (too far to the side: within about 63 degrees)
                const float score = ahead + aside * 2.f;
                if (!best || score < bestScore)
                    best = &c, bestScore = score;
            }
            if (best)
                m_focused = best->entity;
            return;
        }
        // Pressed: a Button clicked, a Toggle flipped. (The state fetched after the flip: setting the
        // Toggle can move the object's components, and a reference taken before would be stale.)
        bool flipped = false;
        if (const Toggle* toggle = control.try_get<Toggle>(); toggle && toggle->present)
        {
            SetField(control, "Toggle", "on", Json::Value(!toggle->on));
            flipped = true;
        }
        UiControlState& state = changed();
        state.clicked = true;
        m_keyPressedOn = m_focused;   // (looks pressed while the key is down: 2026-11-12)
        state.changed = state.changed || flipped;
    }

    void UiInteraction::Update(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, const UiNavigation& input,
        float seconds, const UiTyping& typing)
    {
        // While a Text Field is typed into, the arrows and Enter are its: focus stays, nothing else is pressed.
        if (m_editing && !flecs::entity(world, m_editing).is_alive())
            m_editing = 0;
        UiNavigation asked = input;
        if (m_editing)
            asked.x = asked.y = asked.heldX = asked.heldY = asked.page = 0, asked.press = asked.held = false;

        // A direction held steps again after a moment, then steadily: through a long list, or along a
        // Slider. (A fresh press is its own step and starts the wait over.)
        UiNavigation navigation = asked;
        if (asked.heldX != m_repeatX || asked.heldY != m_repeatY || asked.x != 0 || asked.y != 0)
        {
            m_repeatX = asked.heldX, m_repeatY = asked.heldY;
            m_repeatIn = kUiRepeatDelay;
        }
        else if (m_repeatX != 0 || m_repeatY != 0)
        {
            m_repeatIn -= std::max(seconds, 0.f);
            if (m_repeatIn <= 0.f)
            {
                navigation.x = m_repeatX, navigation.y = m_repeatY;
                m_repeatIn = std::max(m_repeatIn + kUiRepeatEvery, 0.f);   // (one step a frame at most)
            }
        }
        // What's under the pointer: the topmost thing drawn there (the last box, the order drawn), and
        // the control it's part of, if any (else nothing: a panel on top hides what's below it).
        // (Scroll Views first, U5a: a bar's handle held takes the pointer; and nothing is under the
        // pointer where the Scroll View it is in has cut it away.)
        const bool scrolling = Scroll(world, drawn, pointer, navigation, seconds);
        flecs::entity_t under = 0;
        if (pointer.over && !scrolling)
            for (size_t i = drawn.boxes.size(); i-- > 0;)
            {
                const flecs::entity e(world, drawn.boxes[i].first);
                if (!e.is_alive() || !Inside(drawn.boxes[i].second, pointer.x, pointer.y) || !Reached(drawn, i, pointer.x, pointer.y) || !Drawn(e))
                    continue;
                under = UiControlOf(e);
                break;
            }
        if (under && !UiInteractable(flecs::entity(world, under)))
            under = 0;   // (a faded control: as if not there to the pointer, but it still hides what's under it)
        if (m_pressedOn && !flecs::entity(world, m_pressedOn).is_alive())
            m_pressedOn = 0;

        // Every control's state from last frame let go (its eased looks kept), then this frame's set.
        world.each([](UiControlState& s) {
            UiControlState next;
            next.hoverAmount = s.hoverAmount, next.pressAmount = s.pressAmount, next.focusAmount = s.focusAmount;
            next.onAmount = s.onAmount, next.eased = s.eased;
            s = next;
        });
        auto state = [&](flecs::entity_t id) -> UiControlState& {
            const flecs::entity e(world, id);
            if (!e.has<UiControlState>())
                e.set<UiControlState>({});
            return e.ensure<UiControlState>();
        };

        if (pointer.pressed && under)
            m_pressedOn = under;
        if (m_pressedOn)
        {
            const flecs::entity control(world, m_pressedOn);
            if (const Slider* slider = control.try_get<Slider>(); slider && slider->present)
            {
                // Dragged while held, wherever the pointer goes.
                if (const UiBox* box = BoxOf(drawn, m_pressedOn); box && pointer.over)
                {
                    const float lo = std::min(slider->minimum, slider->maximum), hi = std::max(slider->minimum, slider->maximum);
                    float value = slider->minimum + (slider->maximum - slider->minimum) * SliderShare(*slider, *box, pointer.x, drawn.pixelsPerPoint);
                    if (slider->wholeNumbers)
                        value = std::round(value);
                    value = std::clamp(value, lo, hi);
                    if (value != slider->value)
                    {
                        SetField(control, "Slider", "value", Json::Value(double(value)));
                        state(m_pressedOn).changed = true;
                    }
                }
                state(m_pressedOn).held = pointer.held;
            }
            else
                state(m_pressedOn).held = pointer.held && under == m_pressedOn;
            if (!pointer.held)
            {
                // Let go: over the one pressed on, it's clicked (a Toggle flips).
                if (under == m_pressedOn)
                {
                    state(m_pressedOn).clicked = true;
                    if (const Toggle* toggle = control.try_get<Toggle>(); toggle && toggle->present)
                    {
                        SetField(control, "Toggle", "on", Json::Value(!toggle->on));
                        state(m_pressedOn).changed = true;
                    }
                }
                m_pressedOn = 0;
            }
        }
        // Hovered: under the pointer, and not while another one is held down.
        m_hovered = under && (!m_pressedOn || m_pressedOn == under) ? under : 0;
        if (m_hovered)
            state(m_hovered).hovered = true;

        // The keys and controllers (U3b): focus follows a click; the pointer moving hides its look
        // until they're used again.
        if (pointer.pressed && under)
            m_focused = under;
        if (pointer.moved)
            m_focusShown = false;
        const flecs::entity_t focusedBefore = m_focused;
        Navigate(world, drawn, navigation);
        if (m_focused && m_focused != focusedBefore && (navigation.x != 0 || navigation.y != 0 || navigation.press))
            BringIntoView(world, drawn, m_focused);   // (moved by the keys to one out of sight: scrolled to it)
        if (m_focused && m_focusShown && flecs::entity(world, m_focused).is_alive())
            state(m_focused).focused = true;
        // Pressed with Enter or A: held (darker, smaller, as under the pointer) until the key is let
        // go or focus moves on.
        if (!navigation.held || m_keyPressedOn != m_focused || !flecs::entity(world, m_keyPressedOn).is_alive())
            m_keyPressedOn = 0;
        if (m_keyPressedOn)
            state(m_keyPressedOn).held = true;

        // Text Fields (U6b), after the controls' states are set: this frame's typing.
        Type(world, drawn, pointer, under, input.press && !m_editing && m_focused != 0 && m_focusShown, typing, seconds);

        // The looks eased towards this frame's states (U4a); pressing at once, everything else over
        // kUiTransitionSeconds. (A Toggle's state is made here the first time, so its mark eases too.)
        std::vector<flecs::entity> toggles;   // (set after the walk: adding a component moves the object)
        world.each([&](flecs::entity e, const Toggle& toggle) {
            if (toggle.present && !e.has<UiControlState>())
                toggles.push_back(e);
        });
        for (flecs::entity e : toggles)
            e.set<UiControlState>({});
        const float step = seconds > 0.f ? seconds / kUiTransitionSeconds : 0.f;
        world.each([&](flecs::entity e, UiControlState& s) {
            const Toggle* toggle = e.try_get<Toggle>();
            const float hover = (s.hovered || s.focused) && !s.held ? 1.f : 0.f, press = s.held ? 1.f : 0.f;
            const float focus = s.focused ? 1.f : 0.f, on = toggle && toggle->present && toggle->on ? 1.f : 0.f;
            // (Before its state was made, a control looked plain: hover, press and focus ease from 0. Its
            // Toggle's mark showed as it was, so that one starts where it is.)
            auto ease = [&](float& amount, float target, bool atOnce, bool startThere = false) {
                if ((startThere && !s.eased) || step <= 0.f || (atOnce && target > amount))
                    amount = target;
                else
                    amount = amount < target ? std::min(amount + step, target) : std::max(amount - step, target);
            };
            ease(s.hoverAmount, hover, false);
            ease(s.pressAmount, press, true);
            ease(s.focusAmount, focus, false);
            ease(s.onAmount, on, false, true);
            s.eased = true;
        });
    }

    namespace
    {
        // A Scroll View's state, made if it has none yet.
        UiScrollState& ScrollState(flecs::entity e)
        {
            if (!e.has<UiScrollState>())
                e.set<UiScrollState>({});
            return e.ensure<UiScrollState>();
        }

        bool InArea(const UiScrollArea& area, float x, float y)
        {
            return Inside(area.view, x, y) && (!area.clipped || Inside(area.clip, x, y));
        }

        // A Scroll View moved by `dx`, `dy` points (the wheel, the stick, a page): its position, kept
        // inside its ends; past one, its spring stretched (if it has one, and `spring`).
        void Push(flecs::entity e, const UiScrollArea& area, float pixelsPerPoint, float dx, float dy, bool spring)
        {
            UiScrollState& state = ScrollState(e);   // (first: making it moves the object's components)
            const ScrollView* view = e.try_get<ScrollView>();
            if (!view)
                return;
            const float mostX = area.across ? UiScrollMost(area.contentWidth, area.view.width) / pixelsPerPoint : 0.f;
            const float mostY = area.down ? UiScrollMost(area.contentHeight, area.view.height) / pixelsPerPoint : 0.f;
            float x = view->positionX + dx, y = view->positionY + dy;
            const bool springs = spring && view->ends == 0;
            if (springs && mostX > 0.f && (x < 0.f || x > mostX))
                state.stretchSpeedX = UiScrollSpringKick(state.stretchSpeedX, x < 0.f ? x : x - mostX);
            if (springs && mostY > 0.f && (y < 0.f || y > mostY))
                state.stretchSpeedY = UiScrollSpringKick(state.stretchSpeedY, y < 0.f ? y : y - mostY);
            x = std::clamp(x, 0.f, mostX), y = std::clamp(y, 0.f, mostY);
            state.quiet = 0.f;
            const float wasX = view->positionX, wasY = view->positionY;
            if (x != wasX)
                SetField(e, "ScrollView", "positionX", Json::Value(double(x)));
            if (y != wasY)
                SetField(e, "ScrollView", "positionY", Json::Value(double(y)));
        }
    }

    bool UiInteraction::Scroll(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, const UiNavigation& navigation,
        float seconds)
    {
        const float scale = drawn.pixelsPerPoint > 0.f ? drawn.pixelsPerPoint : 1.f;
        auto areaOf = [&](flecs::entity_t id) -> const UiScrollArea* {
            for (const UiScrollArea& area : drawn.scrolls)
                if (area.entity == id)
                    return &area;
            return nullptr;
        };
        auto canScroll = [&](const UiScrollArea& area) {
            return (area.down && UiScrollMost(area.contentHeight, area.view.height) > 0.f)
                || (area.across && UiScrollMost(area.contentWidth, area.view.width) > 0.f);
        };
        // The innermost one under the pointer that has somewhere to scroll (inner ones come later).
        const UiScrollArea* pointed = nullptr;
        if (pointer.over)
            for (size_t i = drawn.scrolls.size(); i-- > 0 && !pointed;)
                if (InArea(drawn.scrolls[i], pointer.x, pointer.y) && canScroll(drawn.scrolls[i])
                    && flecs::entity(world, drawn.scrolls[i].entity).is_alive())
                    pointed = &drawn.scrolls[i];

        // A bar's handle: taken where it is pressed (pressed on the bar beside it, its middle comes to
        // the pointer), dragged while held.
        if (m_scrollHeld && (!pointer.held || !flecs::entity(world, m_scrollHeld).is_alive() || !areaOf(m_scrollHeld)))
            m_scrollHeld = 0;
        if (pointer.pressed && pointer.over && !m_scrollHeld)
            for (size_t i = drawn.scrolls.size(); i-- > 0 && !m_scrollHeld;)
            {
                const UiScrollArea& area = drawn.scrolls[i];
                if (!InArea(area, pointer.x, pointer.y) || !flecs::entity(world, area.entity).is_alive())
                    continue;
                for (int across = 0; across < 2 && !m_scrollHeld; ++across)
                {
                    const UiScrollBar& bar = across ? area.bars.across : area.bars.down;
                    if (!bar.shown || !Inside(bar.track, pointer.x, pointer.y))
                        continue;
                    m_scrollHeld = area.entity;
                    m_scrollHeldAcross = across != 0;
                    const float at = across ? pointer.x : pointer.y;
                    const float start = across ? bar.handle.x : bar.handle.y, length = across ? bar.handle.width : bar.handle.height;
                    m_scrollGrab = Inside(bar.handle, pointer.x, pointer.y) ? at - start : length * 0.5f;
                }
            }
        if (m_scrollHeld)
        {
            const UiScrollArea& area = *areaOf(m_scrollHeld);
            const flecs::entity e(world, m_scrollHeld);
            const UiScrollBar& bar = m_scrollHeldAcross ? area.bars.across : area.bars.down;
            if (bar.shown)
            {
                const float most = (m_scrollHeldAcross ? UiScrollMost(area.contentWidth, area.view.width)
                                                       : UiScrollMost(area.contentHeight, area.view.height)) / scale;
                const float to = m_scrollHeldAcross
                    ? UiScrollFromHandle(pointer.x - m_scrollGrab, bar.track.x, bar.track.width, bar.handle.width, most)
                    : UiScrollFromHandle(pointer.y - m_scrollGrab, bar.track.y, bar.track.height, bar.handle.height, most);
                UiScrollState& state = ScrollState(e);
                state.quiet = 0.f;
                if (const ScrollView* view = e.try_get<ScrollView>())
                {
                    // (Under the hand: there at once, no glide.)
                    if (m_scrollHeldAcross)
                    {
                        if (to != view->positionX)
                            SetField(e, "ScrollView", "positionX", Json::Value(double(to)));
                        ScrollState(e).shownX = to;
                    }
                    else
                    {
                        if (to != view->positionY)
                            SetField(e, "ScrollView", "positionY", Json::Value(double(to)));
                        ScrollState(e).shownY = to;
                    }
                }
            }
        }
        else
        {
            // The wheel, over the one under the pointer: up and down, or across where that is its only way.
            if (pointer.scroll != 0.f && pointed)
            {
                const flecs::entity e(world, pointed->entity);
                if (const ScrollView* view = e.try_get<ScrollView>())
                {
                    const float by = -pointer.scroll * std::max(view->wheelSpeed, 0.f);
                    const bool acrossOnly = pointed->across && !pointed->down;
                    Push(e, *pointed, scale, acrossOnly ? by : 0.f, acrossOnly ? 0.f : by, true);
                }
            }
            // The right stick and the page keys: the one under the pointer, else the one the focused
            // control is in, else the topmost with somewhere to scroll (a page of text, credits).
            if (navigation.scrollX != 0.f || navigation.scrollY != 0.f || navigation.page != 0)
            {
                const UiScrollArea* target = pointed;
                if (!target && m_focused && m_focusShown)
                    for (flecs::entity e = SceneWorld::ParentOf(flecs::entity(world, m_focused)); e && e.is_alive() && !target;
                         e = SceneWorld::ParentOf(e))
                        if (const UiScrollArea* area = areaOf(e.id()); area && canScroll(*area))
                            target = area;
                for (size_t i = drawn.scrolls.size(); i-- > 0 && !target;)
                    if (canScroll(drawn.scrolls[i]) && flecs::entity(world, drawn.scrolls[i].entity).is_alive())
                        target = &drawn.scrolls[i];
                if (target)
                {
                    const flecs::entity e(world, target->entity);
                    const float stick = kUiScrollStickSpeed * std::max(seconds, 0.f);
                    float dx = navigation.scrollX * stick, dy = navigation.scrollY * stick;
                    // A page: most of what shows (a line kept, to read on from). Home, End: all the way.
                    const bool acrossOnly = target->across && !target->down;
                    const float page = (acrossOnly ? target->view.width : target->view.height) / scale * 0.9f;
                    const float jump = std::abs(navigation.page) >= 2 ? 1.0e9f : page;
                    (acrossOnly ? dx : dy) += float(navigation.page > 0 ? 1 : navigation.page < 0 ? -1 : 0) * jump;
                    Push(e, *target, scale, dx, dy, std::abs(navigation.page) < 2);
                }
            }
        }

        // Every Scroll View shown: kept inside its ends (its contents may have shrunk), then drawn
        // gliding towards its position, its spring let go.
        for (const UiScrollArea& area : drawn.scrolls)
        {
            const flecs::entity e(world, area.entity);
            if (!e.is_alive() || !e.has<ScrollView>())
                continue;
            ScrollState(e);
            const ScrollView view = e.get<ScrollView>();
            const float mostX = area.across ? UiScrollMost(area.contentWidth, area.view.width) / scale : 0.f;
            const float mostY = area.down ? UiScrollMost(area.contentHeight, area.view.height) / scale : 0.f;
            const float x = std::clamp(std::isfinite(view.positionX) ? view.positionX : 0.f, 0.f, mostX);
            const float y = std::clamp(std::isfinite(view.positionY) ? view.positionY : 0.f, 0.f, mostY);
            if (x != view.positionX)
                SetField(e, "ScrollView", "positionX", Json::Value(double(x)));
            if (y != view.positionY)
                SetField(e, "ScrollView", "positionY", Json::Value(double(y)));
            UiScrollState& state = e.ensure<UiScrollState>();
            const bool atOnce = !state.eased || view.movement == 1 || !(seconds > 0.f) || area.entity == m_scrollHeld;
            const float wasX = state.shownX, wasY = state.shownY;
            state.shownX = atOnce ? x : UiScrollGlide(state.shownX, x, seconds);
            state.shownY = atOnce ? y : UiScrollGlide(state.shownY, y, seconds);
            if (view.ends == 0 && state.eased)
            {
                UiScrollSpring(state.stretchX, state.stretchSpeedX, seconds);
                UiScrollSpring(state.stretchY, state.stretchSpeedY, seconds);
            }
            else
                state.stretchX = state.stretchY = state.stretchSpeedX = state.stretchSpeedY = 0.f;
            // (A bar shown only while scrolling: it stays while it moves, or the pointer is on it.)
            const bool onBar = pointer.over && ((area.bars.down.shown && Inside(area.bars.down.track, pointer.x, pointer.y))
                || (area.bars.across.shown && Inside(area.bars.across.track, pointer.x, pointer.y)));
            const bool moving = state.eased && (state.shownX != wasX || state.shownY != wasY || state.stretchX != 0.f || state.stretchY != 0.f);
            state.quiet = !state.eased ? kUiScrollBarStays + kUiScrollBarFades : moving || onBar || area.entity == m_scrollHeld ? 0.f
                : std::min(state.quiet + std::max(seconds, 0.f), 100.f);
            state.eased = true;
        }
        return m_scrollHeld != 0;
    }

    void UiInteraction::BringIntoView(flecs::world& world, const UiDrawList& drawn, flecs::entity_t control)
    {
        const UiBox* box = BoxOf(drawn, control);
        if (!box)
            return;
        const float scale = drawn.pixelsPerPoint > 0.f ? drawn.pixelsPerPoint : 1.f;
        const float margin = 8.f * scale;
        // How far a view must move for the span a..b to be inside lo..hi (its start first, if too long).
        auto needed = [&](float a, float b, float lo, float hi) {
            if (a < lo + margin || b - a > hi - lo - 2.f * margin)
                return a - (lo + margin);
            return b > hi - margin ? b - (hi - margin) : 0.f;
        };
        for (flecs::entity e = SceneWorld::ParentOf(flecs::entity(world, control)); e && e.is_alive(); e = SceneWorld::ParentOf(e))
            for (const UiScrollArea& area : drawn.scrolls)
            {
                if (area.entity != e.id())
                    continue;
                const float dx = area.across ? needed(box->x, box->x + box->width, area.view.x, area.view.x + area.view.width) : 0.f;
                const float dy = area.down ? needed(box->y, box->y + box->height, area.view.y, area.view.y + area.view.height) : 0.f;
                if (dx == 0.f && dy == 0.f)
                    continue;
                // (From where it is drawn now, not where it is heading: the box was laid out there.)
                ScrollState(e);
                const ScrollView view = e.get<ScrollView>();
                const UiScrollState& state = e.get<UiScrollState>();
                const float fromX = state.eased ? state.shownX : view.positionX, fromY = state.eased ? state.shownY : view.positionY;
                Push(e, area, scale, fromX + dx / scale - view.positionX, fromY + dy / scale - view.positionY, false);
            }
    }

    bool UiInteraction::TakeCopied(std::string& text)
    {
        if (!m_hasCopied)
            return false;
        text = std::move(m_copied);
        m_copied.clear();
        m_hasCopied = false;
        return true;
    }

    void UiInteraction::StopEditing(flecs::world& world, bool putBack)
    {
        const flecs::entity e(world, m_editing);
        m_editing = 0;
        m_selecting = false;
        if (!e.is_alive() || !e.has<UiTextFieldState>())
            return;
        const std::string before = e.get<UiTextFieldState>().before;
        if (putBack && e.has<UiTextField>() && e.get<UiTextField>().text != before)
            SetField(e, "TextField", "text", Json::Value(before));
        UiTextFieldState& state = e.ensure<UiTextFieldState>();
        state.editing = false;
        state.scroll = 0.f;
    }

    void UiInteraction::Type(flecs::world& world, const UiDrawList& drawn, const UiPointer& pointer, flecs::entity_t under, bool pressFocused,
        const UiTyping& typing, float seconds)
    {
        auto fieldOf = [&](flecs::entity_t id) -> bool {
            const flecs::entity e(world, id);
            const UiTextField* field = id && e.is_alive() ? e.try_get<UiTextField>() : nullptr;
            return field && field->present && field->interactable;
        };
        auto drawnOf = [&](flecs::entity_t id) -> const UiTextFieldDrawn* {
            for (const UiTextFieldDrawn& d : drawn.fields)
                if (d.entity == id)
                    return &d;
            return nullptr;
        };
        // The place nearest the pointer: the stop it is closest to.
        auto placeAt = [&](flecs::entity_t id, float x) {
            const UiTextFieldDrawn* d = drawnOf(id);
            int place = 0;
            float nearest = 1.0e30f;
            if (d)
                for (size_t i = 0; i < d->places.size() && i < d->stops.size(); ++i)
                    if (const float away = std::abs(d->stops[i] - x); away < nearest)
                        nearest = away, place = d->places[i];
            return place;
        };
        // A control's state, made if it has none (first: making it moves the object's components).
        auto control = [&](flecs::entity e) -> UiControlState& {
            if (!e.has<UiControlState>())
                e.set<UiControlState>({});
            return e.ensure<UiControlState>();
        };
        auto begin = [&](flecs::entity_t id) {
            if (m_editing && m_editing != id)
                StopEditing(world, false);
            const flecs::entity e(world, id);
            if (!e.has<UiTextFieldState>())
                e.set<UiTextFieldState>({});
            const std::string text = e.get<UiTextField>().text;
            UiTextFieldState& state = e.ensure<UiTextFieldState>();
            if (!state.editing)
                state.before = text, state.scroll = 0.f;
            state.editing = true;
            state.blink = 0.f;
            m_editing = id;
            m_focused = id;
        };

        // Gone, hidden or switched off while typed into: over.
        if (m_editing && (!fieldOf(m_editing) || !drawnOf(m_editing)))
            StopEditing(world, false);

        // The pointer: a press on a field starts typing there (with Shift, selecting up to there); held,
        // it drags a selection; a press anywhere else ends the typing, keeping what was typed.
        bool moved = false;
        if (pointer.pressed && pointer.over)
        {
            if (fieldOf(under))
            {
                begin(under);
                UiTextFieldState& state = flecs::entity(world, under).ensure<UiTextFieldState>();
                state.caret = placeAt(under, pointer.x);
                if (!typing.shift)
                    state.anchor = state.caret;
                m_selecting = true;
                moved = true;
            }
            else if (m_editing)
                StopEditing(world, false);
        }
        else if (m_selecting && m_editing && pointer.held)
        {
            UiTextFieldState& state = flecs::entity(world, m_editing).ensure<UiTextFieldState>();
            const int place = placeAt(m_editing, pointer.x);
            moved = place != state.caret;
            state.caret = place;
        }
        if (!pointer.held)
            m_selecting = false;
        // Enter or A on the focused field: typing, all of it selected (typing replaces it).
        if (pressFocused && fieldOf(m_focused))
        {
            begin(m_focused);
            const int size = int(flecs::entity(world, m_focused).get<UiTextField>().text.size());
            UiTextFieldState& state = flecs::entity(world, m_focused).ensure<UiTextFieldState>();
            state.anchor = 0;
            state.caret = size;
            moved = true;
        }
        else if (m_editing)
        {
            // This frame's keys.
            const flecs::entity e(world, m_editing);
            const UiTextField field = e.get<UiTextField>();
            const UiTextFieldState was = e.get<UiTextFieldState>();
            UiTextEdit edit;
            edit.text = field.text, edit.caret = was.caret, edit.anchor = was.anchor;
            edit.Clamp();
            const UiTextContent content = UiTextContent(std::min<uint8_t>(field.content, 2));
            const int most = std::clamp(field.maxLength, 1, 63);
            if (typing.selectAll)
                edit.SelectAll();
            if ((typing.copy || typing.cut) && edit.HasSelection())
            {
                m_copied = edit.Selected();
                m_hasCopied = true;
                if (typing.cut)
                    edit.Insert("");
            }
            if (typing.paste && !typing.pasted.empty())
                edit.Insert(typing.pasted, content, most);
            if (typing.left)
                edit.MoveLeft(typing.shift, typing.word);
            if (typing.right)
                edit.MoveRight(typing.shift, typing.word);
            if (typing.home)
                edit.MoveTo(0, typing.shift);
            if (typing.end)
                edit.MoveTo(int(edit.text.size()), typing.shift);
            if (typing.backspace)
                edit.EraseBack(typing.word);
            if (typing.erase)
                edit.EraseForward(typing.word);
            std::string typed;
            for (char32_t c : typing.typed)
                typed += UiUtf8(uint32_t(c));
            if (!typed.empty())
                edit.Insert(typed, content, most);
            const bool changed = edit.text != field.text;
            moved = moved || changed || edit.caret != was.caret || edit.anchor != was.anchor;
            if (changed)
                SetField(e, "TextField", "text", Json::Value(edit.text));
            {
                UiTextFieldState& state = e.ensure<UiTextFieldState>();
                state.caret = edit.caret, state.anchor = edit.anchor;
            }
            control(e).changed = control(e).changed || changed;
            if (typing.enter)
            {
                control(e).submitted = true;
                StopEditing(world, false);
            }
            else if (typing.escape)
            {
                control(e).changed = control(e).changed || edit.text != was.before;
                StopEditing(world, true);
            }
        }
        if (m_editing)
        {
            const flecs::entity e(world, m_editing);
            UiControlState& state = control(e);
            state.editing = true;
            state.focused = true;
            UiTextFieldState& field = e.ensure<UiTextFieldState>();
            field.blink = moved ? 0.f : field.blink + std::max(seconds, 0.f);
        }
    }

    void UiInteraction::Reset(flecs::world& world)
    {
        m_editing = 0;
        m_selecting = false;
        world.each([](UiTextFieldState& s) { s = UiTextFieldState(); });
        m_hovered = m_pressedOn = m_focused = m_keyPressedOn = m_scrollHeld = 0;
        m_repeatX = m_repeatY = 0;
        m_focusShown = false;
        world.each([](UiScrollState& s) { s = UiScrollState(); });
        world.each([](UiControlState& s) { s = UiControlState(); });
    }
}
