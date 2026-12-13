// RayEngine - game UI's components: see UiComponents.h.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/UiComponents.h"

#include <algorithm>
#include <cstring>

namespace ray
{
    namespace
    {
        donut::math::float3 Colour(const ValueType& type, const Json::Value& fields, const char* name)
        {
            const Json::Value* v = fields.isObject() ? fields.find(name, name + std::strlen(name)) : nullptr;
            std::string error;
            if (v && CheckValueField(type, name, *v, error))
                return { (*v)[0].asFloat(), (*v)[1].asFloat(), (*v)[2].asFloat() };
            const ValueField* field = FindValueField(type, name);
            return field ? donut::math::float3(field->defaults[0], field->defaults[1], field->defaults[2]) : donut::math::float3(0.f);
        }

        constexpr const char* kStacking = "stack=Row|Column";

        void SetScreen(flecs::entity entity, const Json::Value& fields, bool present)
        {
            Screen screen;
            const ValueType& t = ScreenType();
            screen.order = WholeField(t, fields, "order");
            screen.showsOn = uint8_t(ChoiceField(t, fields, "showsOn"));
            screen.texture = TextField(fields, "texture");
            screen.textureWidth = WholeField(t, fields, "textureWidth");
            screen.textureHeight = WholeField(t, fields, "textureHeight");
            screen.redraw = uint8_t(ChoiceField(t, fields, "redraw"));
            screen.redrawRate = NumberField(t, fields, "redrawRate");
            screen.background = Colour(t, fields, "background");
            screen.present = present;
            entity.set<Screen>(screen);
        }

        void SetUiRect(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = UiRectType();
            UiRect r;
            r.widthSize = uint8_t(ChoiceField(t, fields, "widthSize"));
            r.width = NumberField(t, fields, "width");
            r.heightSize = uint8_t(ChoiceField(t, fields, "heightSize"));
            r.height = NumberField(t, fields, "height");
            r.fillWeight = NumberField(t, fields, "fillWeight");
            r.pinX = uint8_t(ChoiceField(t, fields, "pinX"));
            r.x = NumberField(t, fields, "x");
            r.right = NumberField(t, fields, "right");
            r.pinY = uint8_t(ChoiceField(t, fields, "pinY"));
            r.y = NumberField(t, fields, "y");
            r.bottom = NumberField(t, fields, "bottom");
            r.stack = uint8_t(ChoiceField(t, fields, "stack"));
            r.gap = NumberField(t, fields, "gap");
            r.paddingX = NumberField(t, fields, "paddingX");
            r.paddingY = NumberField(t, fields, "paddingY");
            r.align = uint8_t(ChoiceField(t, fields, "align"));
            r.cross = uint8_t(ChoiceField(t, fields, "cross"));
            r.wrap = ToggleField(t, fields, "wrap");
            r.ignoreStack = ToggleField(t, fields, "ignoreStack");
            r.present = present;
            entity.set<UiRect>(r);
        }

        void SetPanel(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = PanelType();
            Panel p;
            p.colour = Colour(t, fields, "colour");
            p.opacity = NumberField(t, fields, "opacity");
            p.cornerRadius = NumberField(t, fields, "cornerRadius");
            p.borderWidth = NumberField(t, fields, "borderWidth");
            p.borderColour = Colour(t, fields, "borderColour");
            p.shadowSize = NumberField(t, fields, "shadowSize");
            p.shadowOffset = NumberField(t, fields, "shadowOffset");
            p.shadowOpacity = NumberField(t, fields, "shadowOpacity");
            p.present = present;
            entity.set<Panel>(p);
        }

        void SetButton(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = ButtonType();
            Button b;
            b.interactable = ToggleField(t, fields, "interactable");
            b.hoverLighten = NumberField(t, fields, "hoverLighten");
            b.pressDarken = NumberField(t, fields, "pressDarken");
            b.pressScale = NumberField(t, fields, "pressScale");
            b.disabledOpacity = NumberField(t, fields, "disabledOpacity");
            b.present = present;
            entity.set<Button>(b);
        }

        void SetToggle(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = ToggleType();
            Toggle toggle;
            toggle.on = ToggleField(t, fields, "on");
            toggle.interactable = ToggleField(t, fields, "interactable");
            toggle.markColour = Colour(t, fields, "markColour");
            toggle.present = present;
            entity.set<Toggle>(toggle);
        }

        void SetSlider(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = SliderType();
            Slider s;
            s.value = NumberField(t, fields, "value");
            s.minimum = NumberField(t, fields, "minimum");
            s.maximum = NumberField(t, fields, "maximum");
            s.wholeNumbers = ToggleField(t, fields, "wholeNumbers");
            s.interactable = ToggleField(t, fields, "interactable");
            s.trackColour = Colour(t, fields, "trackColour");
            s.trackThickness = NumberField(t, fields, "trackThickness");
            s.fillColour = Colour(t, fields, "fillColour");
            s.handleColour = Colour(t, fields, "handleColour");
            s.handleSize = NumberField(t, fields, "handleSize");
            s.present = present;
            entity.set<Slider>(s);
        }

        void SetScrollView(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = ScrollViewType();
            ScrollView s;
            s.direction = uint8_t(ChoiceField(t, fields, "direction"));
            s.positionX = NumberField(t, fields, "positionX");
            s.positionY = NumberField(t, fields, "positionY");
            s.movement = uint8_t(ChoiceField(t, fields, "movement"));
            s.ends = uint8_t(ChoiceField(t, fields, "ends"));
            s.wheelSpeed = NumberField(t, fields, "wheelSpeed");
            s.scrollbar = uint8_t(ChoiceField(t, fields, "scrollbar"));
            s.barThickness = NumberField(t, fields, "barThickness");
            s.barColour = Colour(t, fields, "barColour");
            s.handleColour = Colour(t, fields, "handleColour");
            s.present = present;
            entity.set<ScrollView>(s);
        }

        // (One line: a line break in a file's text becomes a space.)
        std::string OneLine(std::string text)
        {
            for (char& c : text)
                if (c == '\n' || c == '\r' || c == '\t')
                    c = ' ';
            return text;
        }

        void SetTextField(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = TextFieldType();
            UiTextField f;
            f.text = OneLine(TextField(fields, "text"));
            f.placeholder = OneLine(TextField(fields, "placeholder"));
            f.maxLength = WholeField(t, fields, "maxLength");
            f.content = uint8_t(ChoiceField(t, fields, "content"));
            f.interactable = ToggleField(t, fields, "interactable");
            f.selectionColour = Colour(t, fields, "selectionColour");
            f.present = present;
            entity.set<UiTextField>(f);
        }

        donut::math::float3 Vec3Field(const Json::Value& fields, const char* name)
        {
            const Json::Value& v = fields[name];
            donut::math::float3 out(0.f);
            if (v.isArray() && v.size() == 3)
                for (int i = 0; i < 3; ++i)
                    out[i] = v[i].isNumeric() && std::isfinite(v[i].asFloat()) ? v[i].asFloat() : 0.f;
            return out;
        }

        void SetUiFollow(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = UiFollowType();
            UiFollow f;
            f.target = TextField(fields, "target");
            f.position = Vec3Field(fields, "position");
            f.offset = Vec3Field(fields, "offset");
            f.pivot = uint8_t(ChoiceField(t, fields, "pivot"));
            f.offScreen = uint8_t(ChoiceField(t, fields, "offScreen"));
            f.edgeMargin = NumberField(t, fields, "edgeMargin");
            f.maxDistance = NumberField(t, fields, "maxDistance");
            f.fadeDistance = NumberField(t, fields, "fadeDistance");
            f.present = present;
            entity.set<UiFollow>(f);
        }

        void SetUiList(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = UiListType();
            UiList l;
            l.rowPrefab = TextField(fields, "rowPrefab");
            l.count = std::max(WholeField(t, fields, "count"), 0);
            l.rowHeight = NumberField(t, fields, "rowHeight");
            l.gap = NumberField(t, fields, "gap");
            l.present = present;
            entity.set<UiList>(l);
        }

        void SetListRow(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = ListRowType();
            ListRow r;
            r.index = WholeField(t, fields, "index");
            r.fresh = ToggleField(t, fields, "fresh");
            r.present = present;
            entity.set<ListRow>(r);
        }

        void SetGameCredits(flecs::entity entity, const Json::Value&, bool present)
        {
            GameCredits c;
            c.present = present;
            entity.set<GameCredits>(c);
        }

        void SetProgressBar(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = ProgressBarType();
            ProgressBar bar;
            bar.value = NumberField(t, fields, "value");
            bar.fillColour = Colour(t, fields, "fillColour");
            bar.direction = uint8_t(ChoiceField(t, fields, "direction"));
            bar.present = present;
            entity.set<ProgressBar>(bar);
        }

        void SetUiImage(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = UiImageType();
            UiImage image;
            image.texture = TextField(fields, "texture");
            image.tint = Colour(t, fields, "tint");
            image.opacity = NumberField(t, fields, "opacity");
            image.keepAspect = ToggleField(t, fields, "keepAspect");
            image.present = present;
            entity.set<UiImage>(image);
        }

        void SetLabel(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = LabelType();
            Label label;
            label.text = fields.isObject() && fields["text"].isString() ? fields["text"].asString() : std::string("Text");
            label.font = TextField(fields, "font");
            label.size = NumberField(t, fields, "size");
            label.colour = Colour(t, fields, "colour");
            label.opacity = NumberField(t, fields, "opacity");
            label.align = uint8_t(ChoiceField(t, fields, "align"));
            label.alignDown = uint8_t(ChoiceField(t, fields, "alignDown"));
            label.wrap = ToggleField(t, fields, "wrap");
            label.lineSpacing = NumberField(t, fields, "lineSpacing");
            label.shrinkToFit = ToggleField(t, fields, "shrinkToFit");
            label.minSize = NumberField(t, fields, "minSize");
            label.outline = NumberField(t, fields, "outline");
            label.outlineColour = Colour(t, fields, "outlineColour");
            label.shadow = ToggleField(t, fields, "shadow");
            label.shadowColour = Colour(t, fields, "shadowColour");
            label.shadowOpacity = NumberField(t, fields, "shadowOpacity");
            label.shadowAcross = NumberField(t, fields, "shadowAcross");
            label.shadowDown = NumberField(t, fields, "shadowDown");
            label.shadowSoftness = NumberField(t, fields, "shadowSoftness");
            label.present = present;
            entity.set<Label>(label);
        }
    }

    bool UiTextureDue(uint8_t redraw, float timesASecond, bool changed, double secondsSinceDrawn)
    {
        if (secondsSinceDrawn < 0.0)
            return true;
        if (redraw == 1)
            return true;
        if (redraw == 2)
            return changed && secondsSinceDrawn >= 1.0 / double(std::clamp(timesASecond, 0.1f, 240.f));
        return changed;
    }

    const ValueType& ScreenType()
    {
        static const ValueType type = [] {
            auto onTexture = [](ValueField field) {
                field.shownWhen = "showsOn=A Texture";
                return field;
            };
            ValueField rate = { "redrawRate", "Times a Second", ValueKind::Number, { 10.f }, 0.1f, 240.f, 0.1f, "%.1f",
                "The most times a second it is drawn again (a readout that ticks: 10 or fewer saves the drawing in between)." };
            rate.shownWhen = "redraw=So Many Times a Second";
            return ValueType{
                "Screen",
                "Screen",
                {
                    { "order", "Order", ValueKind::Whole, { 0.f }, -100.f, 100.f, 0.05f, "%d",
                        "Which Screen draws on top: higher over lower (a pause menu over the HUD). Everything under this object "
                        "with a Rect is laid out over the whole screen (1080 points tall, as wide as the screen's shape) and "
                        "drawn over the finished picture. Switch the object off to hide all of it." },
                    { "showsOn", "Shows On", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The Picture: over the finished picture (a HUD, a menu). A Texture: drawn into a texture, so any material "
                        "using that texture shows it on its surfaces, lit, reflected and seen through glass like anything else (a "
                        "TV, a sign, a terminal); as a material's Emission Map it glows and lights the room. The player can't "
                        "click it there.", "The Picture|A Texture" },
                    onTexture({ "texture", "Texture", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The texture it draws over: put the same texture in a material (its Base Color Map, or its Emission Map "
                        "to glow). The texture's own picture shows while this Screen is hidden or switched off (a TV that is "
                        "off). In a material slot for colour only (not a normal or roughness map)." }),
                    onTexture({ "textureWidth", "Width", ValueKind::Whole, { 1024.f }, 16.f, 4096.f, 1.f, "%d px",
                        "How many pixels wide it is drawn. Its shape (width to height) should be that of the surface showing it. "
                        "More is sharper from close up and costs memory (1024 x 576: about 3 MB)." }),
                    onTexture({ "textureHeight", "Height", ValueKind::Whole, { 576.f }, 16.f, 4096.f, 1.f, "%d px",
                        "How many pixels tall. The layout is still 1080 points tall, as on the picture: text sized for a HUD "
                        "is small on a 576-pixel texture." }),
                    onTexture({ "redraw", "Redraw", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "When It Changes: drawn again only on frames where what it shows changed (costs nothing while still). "
                        "Every Frame. So Many Times a Second: when it changed, but no more often than that.",
                        "When It Changes|Every Frame|So Many Times a Second" }),
                    rate,
                    onTexture({ "background", "Background", ValueKind::Colour, { 0.f, 0.f, 0.f }, 0.f, 1.f, 0.f, "",
                        "What is behind its elements: the texture is filled with this first (a texture has no see-through)." }),
                },
                &SetScreen,
                [](flecs::entity entity) { entity.remove<Screen>(); },
                [](flecs::entity entity) { return entity.owns<Screen>(); },
            };
        }();
        return type;
    }

    const ValueType& UiRectType()
    {
        static const ValueType type = {
            "UiRect",
            "Rect",
            {
                { "widthSize", "Width", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Fixed: Fixed Width points. Fit: as wide as what's in it (its children, or its picture). Fill: the room "
                    "its parent leaves (in a row, shared with the other Fill elements by Fill Weight).",
                    "Fixed|Fit|Fill" },
                { "width", "Fixed Width", ValueKind::Number, { 100.f }, 0.f, 20000.f, 0.5f, "%.0f pt",
                    "Points (a Screen is 1080 points tall, whatever the screen).", "", "widthSize=Fixed" },
                { "heightSize", "Height", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Fixed: Fixed Height points. Fit: as tall as what's in it. Fill: the room its parent leaves.",
                    "Fixed|Fit|Fill" },
                { "height", "Fixed Height", ValueKind::Number, { 100.f }, 0.f, 20000.f, 0.5f, "%.0f pt",
                    "Points (a Screen is 1080 points tall).", "", "heightSize=Fixed" },
                { "fillWeight", "Fill Weight", ValueKind::Number, { 1.f }, 0.f, 100.f, 0.01f, "%.2f",
                    "With Fill, its share of what's left in a row or column against the other Fill elements: 2 takes twice "
                    "what 1 takes." },
                { "pinX", "Pin Across", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where it sits across its parent when the parent doesn't stack its children (or Ignore Parent's Stack is "
                    "on): from the left edge, around the centre, from the right edge, or stretched between both.",
                    "Left|Centre|Right|Stretch" },
                { "x", "X", ValueKind::Number, { 0.f }, -20000.f, 20000.f, 0.5f, "%.0f pt",
                    "Points from where it's pinned, inward: from the left edge (Left), to the right of the centre (Centre), "
                    "from the right edge (Right); with Stretch, the gap at the left." },
                { "right", "Right", ValueKind::Number, { 0.f }, 0.f, 20000.f, 0.5f, "%.0f pt",
                    "Stretch: the gap at the right.", "", "pinX=Stretch" },
                { "pinY", "Pin Down", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where it sits down its parent when the parent doesn't stack: from the top, around the middle, from the "
                    "bottom, or stretched between both.",
                    "Top|Middle|Bottom|Stretch" },
                { "y", "Y", ValueKind::Number, { 0.f }, -20000.f, 20000.f, 0.5f, "%.0f pt",
                    "Points from where it's pinned, inward: down from the top (Top), below the middle (Middle), up from the "
                    "bottom (Bottom); with Stretch, the gap at the top." },
                { "bottom", "Bottom", ValueKind::Number, { 0.f }, 0.f, 20000.f, 0.5f, "%.0f pt",
                    "Stretch: the gap at the bottom.", "", "pinY=Stretch" },
                { "stack", "Stack Children", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "None: each child is placed by its own pins. Row: side by side, left to right, in the Hierarchy's order. "
                    "Column: one under another, top to bottom.",
                    "None|Row|Column" },
                { "gap", "Gap", ValueKind::Number, { 0.f }, 0.f, 2000.f, 0.25f, "%.0f pt",
                    "Points between stacked children (and between rows when they wrap).", "", kStacking },
                { "paddingX", "Padding Across", ValueKind::Number, { 0.f }, 0.f, 2000.f, 0.25f, "%.0f pt",
                    "Points kept clear inside its left and right edges: its children stay within." },
                { "paddingY", "Padding Down", ValueKind::Number, { 0.f }, 0.f, 2000.f, 0.25f, "%.0f pt",
                    "Points kept clear inside its top and bottom edges." },
                { "align", "Align", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where stacked children sit along the stack when there's room left: at its start, in the centre, at its "
                    "end, or Spread (the room shared out between them). (Fill children take the room instead.)",
                    "Start|Centre|End|Spread", kStacking },
                { "cross", "Align Across", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Where stacked children sit across the stack (up and down in a row): at its start, centred, at its end, "
                    "or Stretch (as tall as the row, unless their size is Fixed).",
                    "Start|Centre|End|Stretch", kStacking },
                { "wrap", "Wrap", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                    "When the stack is full, carry on in another row (or column): a grid of inventory slots.", "", kStacking },
                { "ignoreStack", "Ignore Parent's Stack", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Placed by its own pins even when its parent stacks its children: a badge on a button's corner." },
            },
            &SetUiRect,
            [](flecs::entity entity) { entity.remove<UiRect>(); },
            [](flecs::entity entity) { return entity.owns<UiRect>(); },
        };
        return type;
    }

    const ValueType& PanelType()
    {
        static const ValueType type = {
            "Panel",
            "Panel",
            {
                { "colour", "Colour", ValueKind::Colour, { 0.09f, 0.09f, 0.1f }, 0.f, 1.f, 0.f, "",
                    "Its fill, drawn at its Rect over the finished picture." },
                { "opacity", "Opacity", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f",
                    "1: solid; 0: invisible (its border and shadow too)." },
                { "cornerRadius", "Corner Radius", ValueKind::Number, { 0.f }, 0.f, 2000.f, 0.25f, "%.0f pt",
                    "Rounded corners, in points (half its height: a pill)." },
                { "borderWidth", "Border Width", ValueKind::Number, { 0.f }, 0.f, 200.f, 0.1f, "%.1f pt",
                    "An outline inside its edge, in points; 0: none." },
                { "borderColour", "Border Colour", ValueKind::Colour, { 0.4f, 0.4f, 0.42f }, 0.f, 1.f, 0.f, "", "" },
                { "shadowSize", "Shadow Size", ValueKind::Number, { 0.f }, 0.f, 200.f, 0.25f, "%.0f pt",
                    "A soft shadow behind it, spreading this many points; 0: none." },
                { "shadowOffset", "Shadow Offset", ValueKind::Number, { 4.f }, -200.f, 200.f, 0.25f, "%.0f pt",
                    "How far down the shadow falls, in points." },
                { "shadowOpacity", "Shadow Opacity", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f", "" },
            },
            &SetPanel,
            [](flecs::entity entity) { entity.remove<Panel>(); },
            [](flecs::entity entity) { return entity.owns<Panel>(); },
        };
        return type;
    }

    const ValueType& ButtonType()
    {
        static const ValueType type = {
            "Button",
            "Button",
            {
                { "interactable", "Interactable", ValueKind::Toggle, { 1.f }, 0.f, 0.f, 0.f, "",
                    "Off: it can't be pressed, and it and everything under it (its text too) fade to Disabled Opacity." },
                { "hoverLighten", "Hover Lighten", ValueKind::Number, { 0.12f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How much lighter its Panel and Image get while the pointer is over it (towards white)." },
                { "pressDarken", "Press Darken", ValueKind::Number, { 0.2f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How much darker while it's pressed (towards black)." },
                { "pressScale", "Press Scale", ValueKind::Number, { 0.96f }, 0.5f, 1.5f, 0.002f, "%.2f",
                    "Its size while pressed, about its centre, everything under it too (1: no change)." },
                { "disabledOpacity", "Disabled Opacity", ValueKind::Number, { 0.4f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How visible it and everything under it are while not Interactable." },
            },
            &SetButton,
            [](flecs::entity entity) { entity.remove<Button>(); },
            [](flecs::entity entity) { return entity.owns<Button>(); },
        };
        return type;
    }

    const ValueType& ToggleType()
    {
        static const ValueType type = {
            "Toggle",
            "Toggle",
            {
                { "on", "On", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Ticked: a filled square inside its box (its Panel). The player flips it by clicking it; code reads and sets it." },
                { "interactable", "Interactable", ValueKind::Toggle, { 1.f }, 0.f, 0.f, 0.f, "",
                    "Off: it can't be flipped by the player, and fades." },
                { "markColour", "Mark Colour", ValueKind::Colour, { 0.9f, 0.9f, 0.92f }, 0.f, 1.f, 0.f, "", "" },
            },
            &SetToggle,
            [](flecs::entity entity) { entity.remove<Toggle>(); },
            [](flecs::entity entity) { return entity.owns<Toggle>(); },
        };
        return type;
    }

    const ValueType& SliderType()
    {
        static const ValueType type = {
            "Slider",
            "Slider",
            {
                { "value", "Value", ValueKind::Number, { 0.5f }, -1.0e6f, 1.0e6f, 0.01f, "%.2f",
                    "Where its handle is, from Minimum (left) to Maximum (right). The player drags it; code reads and sets it." },
                { "minimum", "Minimum", ValueKind::Number, { 0.f }, -1.0e6f, 1.0e6f, 0.01f, "%.2f", "" },
                { "maximum", "Maximum", ValueKind::Number, { 1.f }, -1.0e6f, 1.0e6f, 0.01f, "%.2f", "" },
                { "wholeNumbers", "Whole Numbers", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Its value only ever a whole number (a count, a difficulty level)." },
                { "interactable", "Interactable", ValueKind::Toggle, { 1.f }, 0.f, 0.f, 0.f, "",
                    "Off: the player can't drag it, and it fades." },
                { "trackColour", "Track Colour", ValueKind::Colour, { 0.2f, 0.2f, 0.22f }, 0.f, 1.f, 0.f, "",
                    "The track across its middle (its Rect can be taller, to be easier to grab)." },
                { "trackThickness", "Track Thickness", ValueKind::Number, { 6.f }, 0.f, 500.f, 0.1f, "%.1f pt", "" },
                { "fillColour", "Fill Colour", ValueKind::Colour, { 0.25f, 0.5f, 0.85f }, 0.f, 1.f, 0.f, "",
                    "Its track filled from the left up to the handle." },
                { "handleColour", "Handle Colour", ValueKind::Colour, { 0.9f, 0.9f, 0.92f }, 0.f, 1.f, 0.f, "", "" },
                { "handleSize", "Handle Size", ValueKind::Number, { 20.f }, 0.f, 500.f, 0.25f, "%.0f pt",
                    "The round handle's size across, in points (0: no handle)." },
            },
            &SetSlider,
            [](flecs::entity entity) { entity.remove<Slider>(); },
            [](flecs::entity entity) { return entity.owns<Slider>(); },
        };
        return type;
    }

    const ValueType& ProgressBarType()
    {
        static const ValueType type = {
            "ProgressBar",
            "Progress Bar",
            {
                { "value", "Value", ValueKind::Number, { 0.5f }, 0.f, 1.f, 0.005f, "%.2f",
                    "How full: 0 empty, 1 full. Set from code (health, loading)." },
                { "fillColour", "Fill Colour", ValueKind::Colour, { 0.25f, 0.5f, 0.85f }, 0.f, 1.f, 0.f, "",
                    "The full part (the empty part is its Panel)." },
                { "direction", "Direction", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Which way it fills.", "Left to Right|Right to Left|Bottom to Top|Top to Bottom" },
            },
            &SetProgressBar,
            [](flecs::entity entity) { entity.remove<ProgressBar>(); },
            [](flecs::entity entity) { return entity.owns<ProgressBar>(); },
        };
        return type;
    }

    const ValueType& ScrollViewType()
    {
        static const ValueType type = [] {
            ValueField positionX = { "positionX", "Position Across", ValueKind::Number, { 0.f }, 0.f, 1.0e6f, 1.f, "%.0f pt",
                "How far it is scrolled from its contents' left edge, in points. Set from code to scroll it." };
            positionX.shownWhen = "direction=Left and Right|Both";
            ValueField positionY = { "positionY", "Position", ValueKind::Number, { 0.f }, 0.f, 1.0e6f, 1.f, "%.0f pt",
                "How far it is scrolled from the top of its contents, in points (0: the top). Set from code to scroll it; "
                "while editing, drag it to look through the contents." };
            positionY.shownWhen = "direction=Up and Down|Both";
            auto barField = [](ValueField field) {
                field.shownWhen = "scrollbar=Always|When Needed|While Scrolling";
                return field;
            };
            return ValueType{
                "ScrollView",
                "Scroll View",
                {
                    { "direction", "Direction", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Which way its contents scroll. Its children are its contents (stack them in its Rect); what is "
                        "outside its Rect isn't drawn.", "Up and Down|Left and Right|Both" },
                    positionY,
                    positionX,
                    { "movement", "Movement", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Glide: it eases to where the wheel sent it, in about a tenth of a second. Jump: it is there at once.",
                        "Glide|Jump" },
                    { "ends", "At Its Ends", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Spring: pushed past an end it stretches a little and springs back. Stop: it stops there.", "Spring|Stop" },
                    { "wheelSpeed", "Wheel Speed", ValueKind::Number, { 120.f }, 1.f, 5000.f, 1.f, "%.0f pt",
                        "How far a step of the mouse wheel scrolls it, in points (a Screen is 1080 tall)." },
                    { "scrollbar", "Scrollbar", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Always: its bar shows even when the contents fit. When Needed: only when they don't. While "
                        "Scrolling: it fades in as it scrolls and out a moment after. Never: no bar (the wheel still scrolls).",
                        "Always|When Needed|While Scrolling|Never" },
                    barField({ "barThickness", "Bar Thickness", ValueKind::Number, { 8.f }, 1.f, 200.f, 0.25f, "%.0f pt", "" }),
                    barField({ "barColour", "Bar Colour", ValueKind::Colour, { 0.2f, 0.2f, 0.22f }, 0.f, 1.f, 0.f, "",
                        "The bar's track, along its right edge (and its bottom edge, scrolling left and right)." }),
                    barField({ "handleColour", "Handle Colour", ValueKind::Colour, { 0.6f, 0.6f, 0.64f }, 0.f, 1.f, 0.f, "",
                        "The part of the bar that moves: as long, against the bar, as what shows is against the contents. "
                        "Drag it to scroll." }),
                },
                &SetScrollView,
                [](flecs::entity entity) { entity.remove<ScrollView>(); },
                [](flecs::entity entity) { return entity.owns<ScrollView>(); },
            };
        }();
        return type;
    }

    const ValueType& TextFieldType()
    {
        static const ValueType type = {
            "TextField",
            "Text Field",
            {
                { "text", "Text", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "",
                    "What it holds: one line, typed by the player while playing. Code reads it (field->text) and can set it. "
                    "Shown with the font, size and colour of the Text on the same object." },
                { "placeholder", "Placeholder", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Shown faint while it holds nothing, to say what goes here (Your name)." },
                { "maxLength", "Max Length", ValueKind::Whole, { 32.f }, 1.f, 63.f, 0.2f, "%d",
                    "The most it takes. Plain letters and digits count one each; accented letters two, and other scripts up to four." },
                { "content", "Takes", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                    "Anything: whatever is typed. Whole Number: digits, with a minus first. Number: those and one point.",
                    "Anything|Whole Number|Number" },
                { "interactable", "Interactable", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                    "Off: it can't be typed into, and is drawn faded." },
                { "selectionColour", "Selection Colour", ValueKind::Colour, { 0.25f, 0.5f, 1.f }, 0.f, 1.f, 0.f, "",
                    "Behind the letters that are selected (dragged over, or with Shift and the arrows)." },
            },
            &SetTextField,
            [](flecs::entity entity) { entity.remove<UiTextField>(); },
            [](flecs::entity entity) { return entity.owns<UiTextField>(); },
        };
        return type;
    }

    const ValueType& UiFollowType()
    {
        static const ValueType type = [] {
            ValueField margin = { "edgeMargin", "Edge Margin", ValueKind::Number, { 40.f }, 0.f, 500.f, 0.5f, "%.0f pt",
                "How far in from the picture's edge it is kept." };
            margin.shownWhen = "offScreen=Stay at the Edge";
            return ValueType{
                "UiFollow",
                "Follow in World",
                {
                    { "target", "Follows", ValueKind::Object, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The object this element stays over: each frame it is moved to where that object shows on screen. Empty: "
                        "it stays over Position. Flat UI over the picture: not lit, and not hidden by a wall in front of the object." },
                    { "position", "Position", ValueKind::Vector, { 0.f, 0.f, 0.f }, -1.0e6f, 1.0e6f, 0.01f, "%.2f m",
                        "A place in the world, used while Follows is empty. Code sets it (follow->position = enemy.WorldPosition();) "
                        "for elements made while playing." },
                    { "offset", "Offset", ValueKind::Vector, { 0.f, 0.f, 0.f }, -1000.f, 1000.f, 0.01f, "%.2f m",
                        "Added to the place, in metres along the world's axes: 0, 2, 0 is two metres above it (over a head)." },
                    { "pivot", "Sits On Its", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Which part of the element is put on the place. Bottom: it stands on it (a name over a head). Centre: a "
                        "marker on it. Top: it hangs under it.", "Bottom|Centre|Top" },
                    { "offScreen", "Out of the Picture", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "What it does while the place isn't in the picture. Hide: it isn't drawn. Stay at the Edge: it waits at "
                        "the picture's edge nearest the place, behind the camera too (a marker for where to go).",
                        "Hide|Stay at the Edge" },
                    margin,
                    { "maxDistance", "Hide Beyond", ValueKind::Number, { 0.f }, 0.f, 100000.f, 0.1f, "%.1f m",
                        "Hidden when the place is further than this from the camera. 0: shown at any distance." },
                    { "fadeDistance", "Fade Over", ValueKind::Number, { 5.f }, 0.f, 10000.f, 0.1f, "%.1f m",
                        "It fades out over this many metres before Hide Beyond." },
                },
                &SetUiFollow,
                [](flecs::entity entity) { entity.remove<UiFollow>(); },
                [](flecs::entity entity) { return entity.owns<UiFollow>(); },
            };
        }();
        return type;
    }

    const ValueType& UiListType()
    {
        static const ValueType type = {
            "UiList",
            "List",
            {
                { "rowPrefab", "Row Prefab", ValueKind::Prefab, { 0.f }, 0.f, 0.f, 0.f, "",
                    "What each row is: a prefab with a Rect at its top (a Panel, some Text, a Button). While playing, only the "
                    "rows in view are made, under this object, and reused as it scrolls; the game's code fills each one in "
                    "from its List Row's index." },
                { "count", "Count", ValueKind::Whole, { 0.f }, 0.f, 10000000.f, 0.2f, "%d",
                    "How many items the list has. Code sets it (list->count = saves.size();). A list of 10,000 costs what a "
                    "list of 15 does: only the rows in view exist." },
                { "rowHeight", "Row Height", ValueKind::Number, { 48.f }, 1.f, 2000.f, 0.25f, "%.0f pt",
                    "How tall every row is, in points: all one height, which is what lets the rows out of view not be made." },
                { "gap", "Gap", ValueKind::Number, { 0.f }, 0.f, 500.f, 0.25f, "%.0f pt", "The space between one row and the next." },
            },
            &SetUiList,
            [](flecs::entity entity) { entity.remove<UiList>(); },
            [](flecs::entity entity) { return entity.owns<UiList>(); },
        };
        return type;
    }

    const ValueType& ListRowType()
    {
        static const ValueType type = {
            "ListRow",
            "List Row",
            {
                { "index", "Index", ValueKind::Whole, { 0.f }, 0.f, 10000000.f, 0.2f, "%d",
                    "Which of its List's items this row shows now (0: the first). The List sets it while playing; code reads it." },
                { "fresh", "Fresh", ValueKind::Toggle, { 0.f }, 0.f, 1.f, 0.f, "",
                    "True on the frame this row was made or given another item to show: when its words need filling in. "
                    "The List sets it." },
            },
            &SetListRow,
            [](flecs::entity entity) { entity.remove<ListRow>(); },
            [](flecs::entity entity) { return entity.owns<ListRow>(); },
        };
        return type;
    }

    const ValueType& GameCreditsType()
    {
        static const ValueType type = {
            "GameCredits",
            "Credits",
            {},
            &SetGameCredits,
            [](flecs::entity entity) { entity.remove<GameCredits>(); },
            [](flecs::entity entity) { return entity.owns<GameCredits>(); },
        };
        return type;
    }

    const ValueType& LabelType()
    {
        static const ValueType type = [] {
            ValueField text = { "text", "Text", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "multiline",
                "What it says (a new line starts a line). Marks inside it: <b>bold</b>, <i>italic</i>, "
                "<color=#ffcc00>a colour</color>, <size=48>points</size> or <size=150%>times its Size</size>, "
                "<br> a new line. Set from code too: label->text = \"Score: 10\"." };
            ValueField minSize = { "minSize", "Smallest Size", ValueKind::Number, { 12.f }, 1.f, 1000.f, 0.25f, "%.0f pt",
                "Shrink to Fit goes no smaller than this (past it, the text runs past its Rect)." };
            minSize.shownWhen = "shrinkToFit=On";
            auto shadowField = [](ValueField field) {
                field.shownWhen = "shadow=On";
                return field;
            };
            text.defaultText = "Text";
            return ValueType{
                "Label",
                "Text",
                {
                    text,
                    { "font", "Font", ValueKind::Font, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Any font file in the project (.ttf, .otf); None: Inter, the engine's own. Its letters are made the "
                        "first time each one shows, sharp at any size." },
                    { "size", "Size", ValueKind::Number, { 32.f }, 1.f, 1000.f, 0.25f, "%.0f pt",
                        "The font's height in points (a Screen is 1080 points tall, so it scales with the screen)." },
                    { "colour", "Colour", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "", "" },
                    { "opacity", "Opacity", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f", "" },
                    { "align", "Align", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Where each line sits across its Rect.", "Left|Centre|Right" },
                    { "alignDown", "Align Down", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Where the text sits down its Rect, when the Rect is taller than it.", "Top|Middle|Bottom" },
                    { "wrap", "Wrap", ValueKind::Toggle, { 1.f }, 0.f, 0.f, 0.f, "",
                        "On: broken into lines at spaces to fit its Rect's width (a word longer than a line, between "
                        "its letters). Off: one line for each line of its text, however long." },
                    { "lineSpacing", "Line Spacing", ValueKind::Number, { 1.f }, 0.f, 5.f, 0.01f, "%.2f",
                        "How far apart its lines are, times the font's own spacing." },
                    { "shrinkToFit", "Shrink to Fit", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                        "Smaller until it fits its Rect (with Wrap, broken into lines first), never bigger than Size. For a "
                        "Rect of a set size: at Fit, the Rect grows to the text instead." },
                    minSize,
                    { "outline", "Outline", ValueKind::Number, { 0.f }, 0.f, 100.f, 0.05f, "%.1f pt",
                        "A line round each letter, this many points wide (0: none). At most 8% of the text's size." },
                    { "outlineColour", "Outline Colour", ValueKind::Colour, { 0.f, 0.f, 0.f }, 0.f, 1.f, 0.f, "", "" },
                    { "shadow", "Shadow", ValueKind::Toggle, { 0.f }, 0.f, 0.f, 0.f, "",
                        "A soft copy of the text behind it, moved by Shadow Across and Down (its outline too)." },
                    shadowField({ "shadowColour", "Shadow Colour", ValueKind::Colour, { 0.f, 0.f, 0.f }, 0.f, 1.f, 0.f, "", "" }),
                    shadowField({ "shadowOpacity", "Shadow Opacity", ValueKind::Number, { 0.6f }, 0.f, 1.f, 0.005f, "%.2f", "" }),
                    shadowField({ "shadowAcross", "Shadow Across", ValueKind::Number, { 2.f }, -100.f, 100.f, 0.05f, "%.1f pt",
                        "Points to the right (negative: left)." }),
                    shadowField({ "shadowDown", "Shadow Down", ValueKind::Number, { 2.f }, -100.f, 100.f, 0.05f, "%.1f pt",
                        "Points down (negative: up)." }),
                    shadowField({ "shadowSoftness", "Shadow Softness", ValueKind::Number, { 2.f }, 0.f, 100.f, 0.05f, "%.1f pt",
                        "How far its edge spreads (0: sharp). Up to about a fifth of the text's size, less any outline." }),
                },
                &SetLabel,
                [](flecs::entity entity) { entity.remove<Label>(); },
                [](flecs::entity entity) { return entity.owns<Label>(); },
            };
        }();
        return type;
    }

    const ValueType& UiImageType()
    {
        static const ValueType type = {
            "UiImage",
            "Image",
            {
                { "texture", "Texture", ValueKind::Texture, { 0.f }, 0.f, 0.f, 0.f, "",
                    "The picture, drawn at its Rect (over a Panel on the same object). With the Rect's size at Fit, it's "
                    "as big as the picture, a point for each pixel." },
                { "tint", "Tint", ValueKind::Colour, { 1.f, 1.f, 1.f }, 0.f, 1.f, 0.f, "",
                    "Multiplies the picture's colours (white: as it is)." },
                { "opacity", "Opacity", ValueKind::Number, { 1.f }, 0.f, 1.f, 0.005f, "%.2f", "" },
                { "keepAspect", "Keep Shape", ValueKind::Toggle, { 1.f }, 0.f, 0.f, 0.f, "",
                    "On: as big as fits inside the Rect at the picture's own shape, centred. Off: stretched to the Rect." },
            },
            &SetUiImage,
            [](flecs::entity entity) { entity.remove<UiImage>(); },
            [](flecs::entity entity) { return entity.owns<UiImage>(); },
        };
        return type;
    }
}
