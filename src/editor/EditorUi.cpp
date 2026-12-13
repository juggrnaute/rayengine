// RayEngine - the editor's game UI tools (game UI U1, docs/plans/ui.md): Hierarchy > Create > UI, and
// the UI view: the Screens laid out for a chosen screen shape inside the Scene panel, where a click
// selects an element, a drag moves it (snapping to its parent's edges and centre and to its
// siblings'), and its handles resize it. Every change is an edit of its Rect's fields, as the
// Inspector's, so undo, prefabs and overrides work as for anything else.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/Editor.h"
#include "scene/Theme.h"

#include "editor/EditorTheme.h"
#include "Viewer.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "ui/UiEdit.h"
#include "ui/UiLayout.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace ray
{
    namespace
    {
        struct UiShape
        {
            const char* name;
            float aspect;   // width over height
        };
        constexpr UiShape kUiShapes[] = {
            { "16:9", 16.f / 9.f },
            { "16:10", 16.f / 10.f },
            { "21:9 (ultrawide)", 21.f / 9.f },
            { "32:9 (super ultrawide)", 32.f / 9.f },
            { "4:3", 4.f / 3.f },
        };
        constexpr int kUiShapeCount = int(sizeof(kUiShapes) / sizeof(kUiShapes[0]));

        bool HasUi(flecs::entity e) { return e && (e.has<UiRect>() || e.has<Screen>()); }
    }

    void Editor::SetUiView(bool on)
    {
        m_uiView = on;
        m_uiShape = std::clamp(m_uiShape, 0, kUiShapeCount - 1);
        m_viewer.SetUiView(on ? kUiShapes[m_uiShape].aspect : 0.f);
        m_uiDrag = UiDrag::None;
        if (on)
        {
            SetFlyTool(false);
            SetScatterTool(false);
            SetSculptTool(false);
        }
    }

    void Editor::DrawUiToolbar()
    {
        if (m_uiView)
            ImGui::PushStyleColor(ImGuiCol_Button, kEditorAccentDim);
        const bool pressed = ImGui::Button("UI");
        if (m_uiView)
            ImGui::PopStyleColor();
        ImGui::SetItemTooltip("UI view (U): the game's Screens laid out for a screen shape, to arrange them. Click an element to select "
                              "it, drag to move it (it snaps to its parent and its neighbours; hold Alt not to), drag its handles to "
                              "resize it (Shift keeps its shape). U again to go back to the scene.");
        if (pressed)
            SetUiView(!m_uiView);
        if (m_uiView)
        {
            ImGui::SameLine(0.f, 2.f * m_scale);
            ImGui::SetNextItemWidth(ImGui::CalcTextSize("21:9 (ultrawide)").x + 30.f * m_scale);
            if (ImGui::BeginCombo("##uiShape", kUiShapes[m_uiShape].name))
            {
                for (int i = 0; i < kUiShapeCount; ++i)
                    if (ImGui::Selectable(kUiShapes[i].name, i == m_uiShape))
                    {
                        m_uiShape = i;
                        SetUiView(true);
                    }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("The screen shape the UI is laid out for. Every shape is 1080 points tall: wider ones show more "
                                  "across, and what's pinned to an edge keeps to it.");
        }
        ImGui::SameLine(0.f, 2.f * m_scale);
    }

    void Editor::DrawUiCreateItems()
    {
        if (!ImGui::BeginMenu("UI"))
            return;
        if (ImGui::MenuItem("Screen"))
            CreateUiElement("Screen");
        ImGui::SetItemTooltip("The root of a UI (the HUD, a menu): what's under it with a Rect is laid out over the whole screen.");
        if (ImGui::MenuItem("Panel"))
            CreateUiElement("Panel");
        ImGui::SetItemTooltip("A rectangle (rounded, bordered, shadowed if you like), under the selected UI element or Screen.");
        if (ImGui::MenuItem("Image"))
            CreateUiElement("Image");
        ImGui::SetItemTooltip("A picture, under the selected UI element or Screen.");
        if (ImGui::MenuItem("Text"))
            CreateUiElement("Text");
        ImGui::SetItemTooltip("Words, in any font, under the selected UI element or Screen: as big as its text (its Rect's size "
                              "at Fit).");
        ImGui::Separator();
        if (ImGui::MenuItem("Button"))
            CreateUiElement("Button");
        ImGui::SetItemTooltip("A button with its words on it, ready to click while playing; code reads button->Clicked().");
        if (ImGui::MenuItem("Toggle"))
            CreateUiElement("Toggle");
        ImGui::SetItemTooltip("A tick box: clicking it flips its On; code reads toggle->on.");
        if (ImGui::MenuItem("Slider"))
            CreateUiElement("Slider");
        ImGui::SetItemTooltip("A value dragged along a track; code reads slider->value.");
        if (ImGui::MenuItem("Progress Bar"))
            CreateUiElement("ProgressBar");
        ImGui::SetItemTooltip("How full something is (health, loading): code sets bar->value, 0 to 1.");
        if (ImGui::MenuItem("Text Field"))
            CreateUiElement("TextField");
        ImGui::SetItemTooltip("A line the player types into (a name, a search): code reads field->text, and Submitted() when Enter was pressed.");
        if (ImGui::MenuItem("Scroll View"))
            CreateUiElement("ScrollView");
        ImGui::SetItemTooltip("A box whose contents scroll: put elements under it (it stacks them in a column); what doesn't fit is "
                              "reached with the wheel, its bar, the right stick or Page Up and Down.");
        if (ImGui::MenuItem("List"))
            CreateUiElement("UiList");
        ImGui::SetItemTooltip("A Scroll View for a long list: give it a Row Prefab; while playing only the rows in view are made, and "
                              "the game's code sets how many items there are and fills each row in.");
        ImGui::EndMenu();
    }

    void Editor::CreateUiElement(const std::string& type)
    {
        if (!m_scene)
            return;
        SceneDocument& document = m_scene->Document();
        if (type == "Screen")
        {
            CreateObject("Screen", "Screen");
            return;
        }
        // Under the selected element or Screen; else the scene's first Screen; else a new Screen first.
        std::string parent;
        if (!m_scene->Selection().empty())
            if (const flecs::entity selected = document.Find(m_scene->Selection().back()); HasUi(selected))
                parent = m_scene->Selection().back();
        if (parent.empty())
        {
            flecs::entity first;
            m_viewer.World().World().each([&](flecs::entity entity, const Screen& screen) {
                if (!first && screen.present && m_viewer.World().InCurrentStage(entity))
                    first = entity;
            });
            if (first)
                parent = document.AddressOf(first);
        }
        if (parent.empty())
        {
            CreateObject("Screen", "Screen");
            if (m_scene->Selection().empty())
                return;
            parent = m_scene->Selection().back();
        }
        const bool image = type == "Image";
        const bool text = type == "Text";
        Json::Value rect(Json::objectValue);
        rect["width"] = image ? 200.0 : 300.0;
        rect["height"] = 200.0;
        rect["pinX"] = "Centre";
        rect["pinY"] = "Middle";
        if (text)
        {
            // (As big as its words: they set its size.)
            rect["widthSize"] = "Fit";
            rect["heightSize"] = "Fit";
        }
        // The controls (U3a): one object each, ready to use: a Button its Panel, itself and its words
        // on it; a Toggle a small rounded box; a Slider wide and tall enough to grab (it draws its
        // own track); a Progress Bar an empty rounded bar.
        const bool button = type == "Button", toggle = type == "Toggle", slider = type == "Slider", bar = type == "ProgressBar";
        const bool list = type == "UiList";
        const bool field = type == "TextField";
        const bool scroll = type == "ScrollView" || list;
        // (Their Panels and a Button's words as the starter Theme has them: scene/Theme.)
        const Json::Value panel = UiCreatedPanel(button ? "Button" : toggle ? "Toggle" : bar ? "ProgressBar" : "");
        if (button)
            rect["width"] = 220.0, rect["height"] = 60.0;
        else if (toggle)
            rect["width"] = 32.0, rect["height"] = 32.0;
        else if (slider)
            rect["width"] = 300.0, rect["height"] = 28.0;
        else if (bar)
            rect["width"] = 300.0, rect["height"] = 16.0;
        else if (field)
            rect["width"] = 320.0, rect["height"] = 48.0, rect["paddingX"] = 12.0;
        else if (scroll)
        {
            // (A column of whatever is put under it, each as wide as its inside, with room for its bar.)
            rect["width"] = 400.0, rect["height"] = 300.0;
            rect["stack"] = "Column", rect["cross"] = "Stretch";
            rect["gap"] = 8.0, rect["paddingX"] = 16.0, rect["paddingY"] = 12.0;
        }
        const char* name = image ? "Image" : text ? "Text" : button ? "Button" : toggle ? "Toggle" : slider ? "Slider" : bar ? "Progress Bar" : field ? "Text Field" : list ? "List" : scroll ? "Scroll View" : "Panel";
        auto command = std::make_unique<CreateObjectCommand>(BuiltinPrefabGuid(kGroupPrefab), "UiRect", UniqueInstanceName(document, name),
            parent);
        command->SetFields(rect);
        if (button || toggle || slider || bar)
        {
            if (!slider)
                command->AlsoAdd("Panel", "Panel", panel);
            command->AlsoAdd(button ? "Button" : toggle ? "Toggle" : slider ? "Slider" : "ProgressBar", name);
            if (button)
                command->AlsoAdd("Label", "Text", UiCreatedButtonWords());
        }
        else if (field)
        {
            // Its box, its Text (the font, size and colour of what is typed; middle of the box, one line)
            // and the field itself.
            Json::Value panel(Json::objectValue);
            panel["cornerRadius"] = 6.0, panel["borderWidth"] = 1.0;
            command->AlsoAdd("Panel", "Panel", panel);
            Json::Value label(Json::objectValue);
            label["text"] = "", label["size"] = 24.0, label["alignDown"] = "Middle", label["wrap"] = false;
            command->AlsoAdd("Label", "Text", label);
            Json::Value fields(Json::objectValue);
            fields["placeholder"] = "Type here";
            command->AlsoAdd("TextField", "Text Field", fields);
        }
        else if (scroll)
        {
            command->AlsoAdd("Panel", "Panel");
            command->AlsoAdd("ScrollView", "Scroll View");
            if (list)
                command->AlsoAdd("UiList", "List");
        }
        else
            command->AlsoAdd(image ? "UiImage" : text ? "Label" : "Panel", image ? "Image" : text ? "Text" : "Panel");
        const CreateObjectCommand* created = command.get();
        const size_t before = m_history.UndoCount();
        Execute(std::move(command));
        if (m_history.UndoCount() > before)
        {
            if (InPrefabMode())
                BakePrefabEdits(true);
            m_expanded.insert(parent);
            m_hierarchyDirty = true;
            m_scrollHierarchyToActive = true;
            RevealInHierarchy(created->PlacedId());
        }
    }

    void Editor::SetUiRectFields(flecs::entity element, const Json::Value& fields, uint64_t gesture)
    {
        SceneDocument& document = m_scene->Document();
        const std::string address = document.AddressOf(element);
        std::vector<OverrideCommand::Change> changes;
        for (const std::string& field : fields.getMemberNames())
        {
            std::string componentId;
            Json::Value prefabValue;
            if (!FindField(element, "UiRect", field, componentId, prefabValue))
                continue;
            const Json::Value& value = fields[field];
            const bool added = SceneDocument::AddedComponents(element).count(componentId) != 0;
            changes.push_back({ address, componentId, field, added || value != prefabValue ? value : Json::Value() });
        }
        if (!changes.empty())
            Execute(std::make_unique<OverrideCommand>(std::move(changes), "Rect", gesture));
    }

    void Editor::DrawUiView(const ImVec2& origin, const ImVec2& size)
    {
        m_uiGuides.clear();
        if (!m_scene)
            return;
        SceneDocument& document = m_scene->Document();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 pixelScale = ImGui::GetIO().DisplayFramebufferScale;
        const PictureRect area = m_viewer.UiArea();
        if (area.width == 0 || area.height == 0)
            return;
        // The screen's frame in the panel, the rest dimmed.
        const ImVec2 a0(origin.x + float(area.x) / pixelScale.x, origin.y + float(area.y) / pixelScale.y);
        const ImVec2 a1(a0.x + float(area.width) / pixelScale.x, a0.y + float(area.height) / pixelScale.y);
        const ImVec2 p1(origin.x + size.x, origin.y + size.y);
        const ImU32 dim = IM_COL32(0, 0, 0, 140);
        draw->AddRectFilled(origin, ImVec2(p1.x, a0.y), dim);
        draw->AddRectFilled(ImVec2(origin.x, a1.y), p1, dim);
        draw->AddRectFilled(ImVec2(origin.x, a0.y), ImVec2(a0.x, a1.y), dim);
        draw->AddRectFilled(ImVec2(a1.x, a0.y), ImVec2(p1.x, a1.y), dim);
        draw->AddRect(ImVec2(a0.x - 1.f, a0.y - 1.f), ImVec2(a1.x + 1.f, a1.y + 1.f), IM_COL32(200, 200, 205, 200));
        const float pointsWide = kUiScreenHeight * float(area.width) / float(area.height);
        {
            char label[96];
            std::snprintf(label, sizeof label, "%s, %.0f x %.0f points", kUiShapes[m_uiShape].name, pointsWide, kUiScreenHeight);
            draw->AddText(ImVec2(a0.x, a0.y - ImGui::GetTextLineHeight() - 3.f * m_scale), IM_COL32(200, 200, 205, 220), label);
        }

        // Points to the panel's pixels and back.
        const float toScreen = (float(area.height) / pixelScale.y) / kUiScreenHeight;
        const float pxToPoints = kUiScreenHeight / float(area.height);   // texture pixels to points
        auto screenOf = [&](float px, float py) { return ImVec2(a0.x + px * toScreen, a0.y + py * toScreen); };
        const UiDrawList& list = m_viewer.UiList();
        auto boxOf = [&](flecs::entity_t entity, float (&out)[4]) {
            for (const auto& [e, b] : list.boxes)
                if (e == entity)
                {
                    out[0] = b.x * pxToPoints;
                    out[1] = b.y * pxToPoints;
                    out[2] = (b.x + b.width) * pxToPoints;
                    out[3] = (b.y + b.height) * pxToPoints;
                    return true;
                }
            return false;
        };
        // An element's parent's inside, points (the Screen's: the whole screen).
        auto innerOf = [&](flecs::entity element, float (&out)[4]) {
            const flecs::entity parent = SceneWorld::ParentOf(element);
            if (!parent || parent.has<Screen>() || !boxOf(parent.id(), out))
            {
                out[0] = 0.f, out[1] = 0.f, out[2] = pointsWide, out[3] = kUiScreenHeight;
                return;
            }
            if (const UiRect* r = parent.try_get<UiRect>())
            {
                out[0] += r->paddingX, out[2] -= r->paddingX;
                out[1] += r->paddingY, out[3] -= r->paddingY;
            }
        };
        auto stacked = [&](flecs::entity element) {
            const flecs::entity parent = SceneWorld::ParentOf(element);
            const UiRect* p = parent ? parent.try_get<UiRect>() : nullptr;
            const UiRect* r = element.try_get<UiRect>();
            return p && !parent.has<Screen>() && p->stack != 0 && r && !r->ignoreStack;
        };

        // What's under the mouse: the topmost box (the last drawn).
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        flecs::entity_t hovered = 0;
        for (size_t i = list.boxes.size(); i-- > 0;)
        {
            const UiBox& b = list.boxes[i].second;
            const ImVec2 s0 = screenOf(b.x * pxToPoints, b.y * pxToPoints);
            const ImVec2 s1 = screenOf((b.x + b.width) * pxToPoints, (b.y + b.height) * pxToPoints);
            if (mouse.x >= s0.x && mouse.x < s1.x && mouse.y >= s0.y && mouse.y < s1.y)
            {
                hovered = list.boxes[i].first;
                break;
            }
        }

        // The selection, its handles (one selected: drag them to resize).
        std::vector<flecs::entity> selected;
        for (const std::string& address : m_scene->Selection())
            if (const flecs::entity e = document.Find(address); e && e.has<UiRect>())
                selected.push_back(e);
        const float handle = 4.f * m_scale;
        int hoveredHandle = 0;
        for (const flecs::entity& e : selected)
        {
            float b[4];
            if (!boxOf(e.id(), b))
                continue;
            const ImVec2 s0 = screenOf(b[0], b[1]), s1 = screenOf(b[2], b[3]);
            draw->AddRect(s0, s1, kEditorAccent, 0.f, 1.5f * m_scale);
            if (selected.size() != 1)
                continue;
            const float xs[3] = { s0.x, (s0.x + s1.x) * 0.5f, s1.x };
            const float ys[3] = { s0.y, (s0.y + s1.y) * 0.5f, s1.y };
            const int xBits[3] = { 1, 0, 2 }, yBits[3] = { 4, 0, 8 };
            for (int yi = 0; yi < 3; ++yi)
                for (int xi = 0; xi < 3; ++xi)
                {
                    const int bits = xBits[xi] | yBits[yi];
                    if (bits == 0)
                        continue;
                    const ImVec2 c(xs[xi], ys[yi]);
                    const bool over = std::fabs(mouse.x - c.x) <= handle + 2.f && std::fabs(mouse.y - c.y) <= handle + 2.f;
                    if (over && m_viewportHovered)
                        hoveredHandle = bits;
                    draw->AddRectFilled(ImVec2(c.x - handle, c.y - handle), ImVec2(c.x + handle, c.y + handle), over ? kEditorAccent : IM_COL32(240, 240, 240, 255));
                    draw->AddRect(ImVec2(c.x - handle, c.y - handle), ImVec2(c.x + handle, c.y + handle), kEditorAccent);
                }
        }
        if (hovered && m_uiDrag == UiDrag::None && !hoveredHandle)
        {
            float b[4];
            if (boxOf(hovered, b) && std::none_of(selected.begin(), selected.end(), [&](flecs::entity e) { return e.id() == hovered; }))
                draw->AddRect(screenOf(b[0], b[1]), screenOf(b[2], b[3]), IM_COL32(120, 170, 230, 160), 0.f, 1.f * m_scale);
        }

        // Clicking: a handle starts a resize; an element selects it (Shift adds or takes away) and starts a
        // move; empty space selects nothing.
        if (m_uiDrag == UiDrag::None && m_viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !m_playing)
        {
            const bool shift = ImGui::GetIO().KeyShift;
            flecs::entity target;
            if (hoveredHandle && selected.size() == 1)
            {
                target = selected[0];
                m_uiDrag = UiDrag::Resize;
                m_uiHandle = hoveredHandle;
            }
            else if (hovered)
            {
                target = flecs::entity(m_viewer.World().World(), hovered);
                const std::string address = document.AddressOf(target);
                std::vector<std::string> ids = shift ? m_scene->Selection() : std::vector<std::string>{};
                const auto at = std::find(ids.begin(), ids.end(), address);
                if (shift && at != ids.end())
                    ids.erase(at);
                else if (at == ids.end())
                    ids.push_back(address);
                if (ids != m_scene->Selection())
                {
                    Execute(std::make_unique<SelectCommand>(ids));
                    RevealInHierarchy(address);
                }
                if (!shift)
                    m_uiDrag = UiDrag::Move;
            }
            else if (!shift && !m_scene->Selection().empty())
                Execute(std::make_unique<SelectCommand>(std::vector<std::string>{}));
            if (m_uiDrag != UiDrag::None && target)
            {
                m_uiDragEntity = target.id();
                m_uiDragStart = mouse;
                if (!boxOf(target.id(), m_uiDragBox))
                    m_uiDrag = UiDrag::None;
                innerOf(target, m_uiDragInner);
                ++m_gesture;
            }
        }

        // Dragging: the box moved or its edges, written back as the Rect's fields for its pins.
        if (m_uiDrag != UiDrag::None)
        {
            const flecs::entity e(m_viewer.World().World(), m_uiDragEntity);
            const UiRect* r = e.is_alive() ? e.try_get<UiRect>() : nullptr;
            if (!r || !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                m_uiDrag = UiDrag::None;
                m_history.EndGesture();
                return;
            }
            const float dx = (mouse.x - m_uiDragStart.x) / toScreen;
            const float dy = (mouse.y - m_uiDragStart.y) / toScreen;
            if (m_uiDrag == UiDrag::Move && std::fabs(mouse.x - m_uiDragStart.x) < 3.f && std::fabs(mouse.y - m_uiDragStart.y) < 3.f)
                return;   // (a click, not yet a drag)
            float box[4] = { m_uiDragBox[0], m_uiDragBox[1], m_uiDragBox[2], m_uiDragBox[3] };
            const bool moving = m_uiDrag == UiDrag::Move;
            if (moving && stacked(e))
            {
                ImGui::SetTooltip("Placed by its parent's stack: reorder it in the Hierarchy, or tick its Rect's Ignore Parent's Stack.");
                return;
            }
            if (moving)
            {
                float d[2] = { dx, dy };
                // Snapping: its edges and centre to its parent's inside and its siblings', within 6 pixels.
                if (!ImGui::GetIO().KeyAlt)
                {
                    const flecs::entity parent = SceneWorld::ParentOf(e);
                    std::vector<std::array<float, 4>> others = { { m_uiDragInner[0], m_uiDragInner[1], m_uiDragInner[2], m_uiDragInner[3] } };
                    for (const auto& [id, b] : list.boxes)
                        if (id != e.id() && SceneWorld::ParentOf(flecs::entity(m_viewer.World().World(), id)) == parent)
                        {
                            float o[4];
                            boxOf(id, o);
                            others.push_back({ o[0], o[1], o[2], o[3] });
                        }
                    const float reach = 6.f / toScreen;
                    for (int a = 0; a < 2; ++a)
                    {
                        const float mine[3] = { box[a] + d[a], (box[a] + box[a + 2]) * 0.5f + d[a], box[a + 2] + d[a] };
                        float best = reach, shift = 0.f, line = 0.f;
                        for (const auto& o : others)
                        {
                            const float theirs[3] = { o[a], (o[a] + o[a + 2]) * 0.5f, o[a + 2] };
                            for (float m : mine)
                                for (float t : theirs)
                                    if (std::fabs(t - m) < best)
                                    {
                                        best = std::fabs(t - m);
                                        shift = t - m;
                                        line = t;
                                    }
                        }
                        if (best < reach)
                        {
                            d[a] += shift;
                            if (a == 0)
                                m_uiGuides.push_back({ screenOf(line, m_uiDragInner[1]), screenOf(line, m_uiDragInner[3]) });
                            else
                                m_uiGuides.push_back({ screenOf(m_uiDragInner[0], line), screenOf(m_uiDragInner[2], line) });
                        }
                    }
                }
                box[0] += d[0], box[2] += d[0];
                box[1] += d[1], box[3] += d[1];
            }
            else
            {
                if (m_uiHandle & 1) box[0] = std::min(box[0] + dx, box[2] - 1.f);
                if (m_uiHandle & 2) box[2] = std::max(box[2] + dx, box[0] + 1.f);
                if (m_uiHandle & 4) box[1] = std::min(box[1] + dy, box[3] - 1.f);
                if (m_uiHandle & 8) box[3] = std::max(box[3] + dy, box[1] + 1.f);
                // Shift: its shape kept (2026-11-09), UiKeepShape.
                if (ImGui::GetIO().KeyShift)
                    UiKeepShape(m_uiDragBox, m_uiHandle, box);
            }
            for (float& v : box)
                v = std::round(v);
            // The fields that give that box, for each axis's pin.
            const bool shaped = !moving && ImGui::GetIO().KeyShift;   // (both ways change with the shape kept)
            const Json::Value fields = UiRectFieldsForBox(*r, box, m_uiDragInner, !moving && ((m_uiHandle & 3) != 0 || shaped),
                !moving && ((m_uiHandle & 12) != 0 || shaped), stacked(e));
            SetUiRectFields(e, fields, m_gesture);
        }
        for (const auto& [from, to] : m_uiGuides)
            draw->AddLine(from, to, IM_COL32(240, 90, 160, 230), 1.f * m_scale);
    }
}
