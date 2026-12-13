// RayEngine - the game UI's Text Field (U6b): the typing itself (ui/UiTextEdit), and a field clicked,
// typed into, ended with Enter or Esc, read by code (ui/UiInteraction).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiInteraction.h"
#include "ui/UiScene.h"
#include "ui/UiTextEdit.h"

#include "ui/UiText.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>

using namespace ray;

TEST_CASE("Typing: characters go in at the caret and over a selection; Backspace, Delete, the arrows, words, whole characters")
{
    UiTextEdit e;
    CHECK(e.Insert("Hello"));
    CHECK(e.text == "Hello");
    CHECK(e.caret == 5);
    e.MoveLeft(false);
    e.MoveLeft(false);
    CHECK(e.Insert("p"));
    CHECK(e.text == "Helplo");
    CHECK(e.caret == 4);
    CHECK(e.EraseBack());
    CHECK(e.text == "Hello");
    CHECK(e.EraseForward());
    CHECK(e.text == "Helo");
    // A selection, grown with Shift: typed over.
    e.MoveTo(0, false);
    e.MoveRight(true);
    e.MoveRight(true);
    CHECK(e.Selected() == "He");
    CHECK(e.Insert("Ha"));
    CHECK(e.text == "Halo");
    CHECK_FALSE(e.HasSelection());
    // An arrow without Shift collapses a selection to that end.
    e.SelectAll();
    e.MoveLeft(false);
    CHECK(e.caret == 0);
    e.SelectAll();
    e.MoveRight(false);
    CHECK(e.caret == 4);
    // Nothing to erase at the ends.
    CHECK_FALSE(e.EraseForward());
    e.MoveTo(0, false);
    CHECK_FALSE(e.EraseBack());

    // Whole characters: é is two bytes, a place is never inside it.
    UiTextEdit accented;
    accented.Insert("caf\xC3\xA9s");
    CHECK(accented.caret == 6);
    accented.MoveLeft(false);
    accented.MoveLeft(false);
    CHECK(accented.caret == 3);
    CHECK(accented.EraseForward());
    CHECK(accented.text == "cafs");
    accented.text = "caf\xC3\xA9", accented.caret = accented.anchor = 4;   // (set from elsewhere, inside the é)
    accented.Clamp();
    CHECK(accented.caret == 3);

    // Words.
    UiTextEdit words;
    words.Insert("one two  three");
    words.MoveLeft(false, true);
    CHECK(words.caret == 9);
    words.MoveLeft(false, true);
    CHECK(words.caret == 4);
    words.MoveRight(false, true);
    CHECK(words.caret == 9);
    CHECK(words.EraseBack(true));
    CHECK(words.text == "one three");

    CHECK(UiUtf8(0x41) == "A");
    CHECK(UiUtf8(0xE9) == "\xC3\xA9");
    CHECK(UiUtf8(0x20AC) == "\xE2\x82\xAC");
    CHECK(UiUtf8(0x1F600).size() == 4);
    CHECK(UiUtf8(0xD800).empty());
}

TEST_CASE("Typing: no line breaks or control characters; the most it takes; numbers only")
{
    UiTextEdit e;
    CHECK(e.Insert("a\nb\tc\x7F"));
    CHECK(e.text == "abc");
    // At most 5 bytes: what fits of a paste goes in, and never half a character.
    UiTextEdit full;
    CHECK(full.Insert("abcdefgh", UiTextContent::Anything, 5));
    CHECK(full.text == "abcde");
    CHECK_FALSE(full.Insert("x", UiTextContent::Anything, 5));
    UiTextEdit accent;
    accent.Insert("abcd", UiTextContent::Anything, 5);
    CHECK_FALSE(accent.Insert("\xC3\xA9", UiTextContent::Anything, 5));   // two bytes: no room
    CHECK(accent.text == "abcd");
    // Over a selection, the room the selection gives back counts.
    full.SelectAll();
    CHECK(full.Insert("xyz", UiTextContent::Anything, 5));
    CHECK(full.text == "xyz");

    UiTextEdit whole;
    CHECK(whole.Insert("-12a.5", UiTextContent::WholeNumber));
    CHECK(whole.text == "-125");
    CHECK_FALSE(whole.Insert("-", UiTextContent::WholeNumber));   // a minus only first
    whole.MoveTo(0, false);
    CHECK_FALSE(whole.Insert("-", UiTextContent::WholeNumber));   // and only one
    UiTextEdit number;
    CHECK(number.Insert("3.14.15", UiTextContent::Number));
    CHECK(number.text == "3.1415");
}

namespace
{
    // A Screen (a point a pixel) with a Text Field 300 x 40 at (100, 100), 10 of padding, holding
    // `text`, and a Button below it.
    struct Form
    {
        SceneWorld world;
        SceneDocument document{ world };
        UiDrawList drawn;
        UiInteraction ui;
        explicit Form(const std::string& text, Json::Value more = Json::Value(Json::objectValue))
        {
            auto entity = [](const char* id, const char* parent, std::vector<ComponentData> components) {
                PrefabEntityData e;
                e.id = id, e.name = id, e.parent = parent, e.components = std::move(components);
                return e;
            };
            ComponentData rect{ "UiRect#r1" };
            rect.fields["x"] = 100.0, rect.fields["y"] = 100.0, rect.fields["width"] = 300.0, rect.fields["height"] = 40.0;
            rect.fields["paddingX"] = 10.0;
            ComponentData field{ "TextField#f1" };
            field.fields = more;
            field.fields["text"] = text;
            ComponentData below{ "UiRect#r2" };
            below.fields["x"] = 100.0, below.fields["y"] = 200.0, below.fields["width"] = 300.0, below.fields["height"] = 40.0;
            PrefabFileData prefab;
            prefab.entities.push_back(entity("s0000000", "", { ComponentData{ "Screen#s1" } }));
            prefab.entities.push_back(entity("field000", "s0000000", { rect, ComponentData{ "Panel#p1" }, ComponentData{ "Label#l1" }, field }));
            prefab.entities.push_back(entity("button00", "s0000000", { below, ComponentData{ "Panel#p2" }, ComponentData{ "Button#b1" } }));
            const Guid guid = Guid::Generate();
            document.SetPrefab(guid, "Form.prefab", prefab);
            document.AddInstance(guid, donut::math::float3(0.f));
            Draw();
        }
        UiFonts* fonts = nullptr;   // (set: drawn with the engine's own font, so the caret has real places)
        void Draw()
        {
            UiTextContext text;
            text.fonts = fonts;
            CollectUi(document, world, 1920.f, 1080.f, nullptr, drawn, text);
        }
        flecs::entity Field() { return flecs::entity(world.World(), drawn.boxes.at(0).first); }
        flecs::entity Button() { return flecs::entity(world.World(), drawn.boxes.at(1).first); }
        std::string Text() { return Field().get<UiTextField>().text; }
        const UiControlState* State() { return Field().try_get<UiControlState>(); }
        void Frame(UiPointer pointer, const UiTyping& typing = {}, UiNavigation navigation = {})
        {
            ui.Update(world.World(), drawn, pointer, navigation, 1.f / 60.f, typing);
            Draw();
        }
        static UiPointer At(float x, float y, bool pressed = false, bool held = false)
        {
            UiPointer p;
            p.over = true, p.x = x, p.y = y, p.pressed = pressed, p.held = held || pressed;
            return p;
        }
        static UiTyping Typed(const char32_t* text)
        {
            UiTyping t;
            t.typed = text;
            return t;
        }
    };
}

TEST_CASE("Text Field: clicked, it is typed into; Enter ends it and is Submitted; code sees it Changed")
{
    Form f("");
    f.Frame(Form::At(200, 120, true));
    CHECK(f.ui.Editing() == f.Field().id());
    REQUIRE(f.State());
    CHECK(f.State()->editing);
    f.Frame(Form::At(200, 120), Form::Typed(U"Ada"));
    CHECK(f.Text() == "Ada");
    CHECK(f.State()->changed);
    f.Frame(Form::At(200, 120));
    CHECK_FALSE(f.State()->changed);   // for the one frame
    UiTyping back;
    back.backspace = true;
    f.Frame(Form::At(200, 120), back);
    CHECK(f.Text() == "Ad");
    // Left, then a letter: goes in before the last one.
    UiTyping left;
    left.left = true;
    f.Frame(Form::At(200, 120), left);
    f.Frame(Form::At(200, 120), Form::Typed(U"n"));
    CHECK(f.Text() == "And");
    UiTyping enter;
    enter.enter = true;
    f.Frame(Form::At(200, 120), enter);
    CHECK(f.ui.Editing() == 0);
    CHECK(f.State()->submitted);
    CHECK_FALSE(f.State()->editing);
    CHECK(f.Text() == "And");
    f.Frame(Form::At(200, 120));
    CHECK_FALSE(f.State()->submitted);
    // Not typed into: typing does nothing.
    f.Frame(Form::At(200, 120), Form::Typed(U"zzz"));
    CHECK(f.Text() == "And");
}

TEST_CASE("Text Field: Esc puts back what it held; a click elsewhere keeps what was typed; its Max Length and what it Takes")
{
    Form f("Old");
    f.Frame(Form::At(200, 120, true));
    f.Frame(Form::At(200, 120), Form::Typed(U"er"));
    UiTyping esc;
    esc.escape = true;
    f.Frame(Form::At(200, 120), esc);
    CHECK(f.Text() == "Old");
    CHECK(f.ui.Editing() == 0);
    CHECK_FALSE(f.State()->submitted);

    f.Frame(Form::At(200, 120, true));
    UiTyping all;
    all.selectAll = true;
    f.Frame(Form::At(200, 120), all);
    f.Frame(Form::At(200, 120), Form::Typed(U"New"));
    CHECK(f.Text() == "New");
    f.Frame(Form::At(900, 900, true));   // a click on nothing
    CHECK(f.ui.Editing() == 0);
    CHECK(f.Text() == "New");

    Json::Value limits(Json::objectValue);
    limits["maxLength"] = 4, limits["content"] = "Whole Number";
    Form n("", limits);
    n.Frame(Form::At(200, 120, true));
    n.Frame(Form::At(200, 120), Form::Typed(U"12ab3456"));
    CHECK(n.Text() == "1234");
}

TEST_CASE("Text Field: copy, cut and paste; Shift and the arrows select")
{
    Form f("Hello");
    f.Frame(Form::At(200, 120, true));
    UiTyping all;
    all.selectAll = true, all.copy = true;
    f.Frame(Form::At(200, 120), all);
    std::string copied;
    REQUIRE(f.ui.TakeCopied(copied));
    CHECK(copied == "Hello");
    CHECK_FALSE(f.ui.TakeCopied(copied));
    // End, Shift + Left twice, cut: "lo" on the clipboard, "Hel" left.
    UiTyping end;
    end.end = true;
    f.Frame(Form::At(200, 120), end);
    UiTyping shiftLeft;
    shiftLeft.left = true, shiftLeft.shift = true;
    f.Frame(Form::At(200, 120), shiftLeft);
    f.Frame(Form::At(200, 120), shiftLeft);
    UiTyping cut;
    cut.cut = true;
    f.Frame(Form::At(200, 120), cut);
    CHECK(f.Text() == "Hel");
    REQUIRE(f.ui.TakeCopied(copied));
    CHECK(copied == "lo");
    UiTyping paste;
    paste.paste = true, paste.pasted = "p me\nout";
    f.Frame(Form::At(200, 120), paste);
    CHECK(f.Text() == "Help meout");   // (one line: the break dropped)
}

TEST_CASE("Text Field: Enter on the focused one starts typing with all selected; the arrows are its, not focus's, while typing")
{
    Form f("Name");
    UiNavigation down;
    down.y = 1;
    f.Frame(UiPointer(), {}, down);   // focus shown, on the field (the top one)
    CHECK(f.ui.Focused() == f.Field().id());
    CHECK(f.ui.Editing() == 0);
    UiNavigation press;
    press.press = true;
    f.Frame(UiPointer(), {}, press);
    CHECK(f.ui.Editing() == f.Field().id());
    // Down while typing: focus stays on the field.
    f.Frame(UiPointer(), {}, down);
    CHECK(f.ui.Focused() == f.Field().id());
    // Typing replaces what was there (it was all selected).
    f.Frame(UiPointer(), Form::Typed(U"Bo"));
    CHECK(f.Text() == "Bo");
    UiTyping enter;
    enter.enter = true;
    f.Frame(UiPointer(), enter);
    CHECK(f.ui.Editing() == 0);
    // Now down moves focus to the button.
    f.Frame(UiPointer(), {}, down);
    CHECK(f.ui.Focused() == f.Button().id());
}

TEST_CASE("Text Field: not interactable, hidden or gone, it can't be typed into")
{
    Json::Value off(Json::objectValue);
    off["interactable"] = false;
    Form f("x", off);
    f.Frame(Form::At(200, 120, true));
    CHECK(f.ui.Editing() == 0);
    Form g("x");
    g.Frame(Form::At(200, 120, true));
    CHECK(g.ui.Editing() != 0);
    g.ui.Reset(g.world.World());
    CHECK(g.ui.Editing() == 0);
}

TEST_CASE("Text Field drawn with a font: a caret stop before each character, a click finds the nearest, marks are letters, long text scrolls")
{
    UiFonts fonts([](const std::string&, std::vector<uint8_t>& bytes) {
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/assets/fonts/Inter-Regular.ttf", std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        return !bytes.empty();
    });
    Form f("<b>Wide</b>");
    f.fonts = &fonts;
    f.Draw();
    REQUIRE(f.drawn.fields.size() == 1);
    const UiTextFieldDrawn drawn = f.drawn.fields[0];
    // Eleven letters as written (the marks aren't read): twelve stops, each further right, starting at
    // the box's inside edge (100 + 10 of padding).
    REQUIRE(drawn.places.size() == 12);
    CHECK(drawn.stops.front() == doctest::Approx(110.f));
    for (size_t i = 1; i < drawn.stops.size(); ++i)
        CHECK(drawn.stops[i] > drawn.stops[i - 1]);
    // Its letters are drawn (glyphs), cut to the inside of the box.
    size_t letters = 0;
    for (const UiDrawQuad& q : f.drawn.quads)
        if (q.glyph)
        {
            ++letters;
            CHECK(q.clipped);
            CHECK(q.clipX0 == doctest::Approx(110.f));
            CHECK(q.clipX1 == doctest::Approx(390.f));
        }
    CHECK(letters == 11);
    // A click just right of the fourth stop: the caret there; a letter typed goes in there.
    f.Frame(Form::At(drawn.stops[3] + 1.f, 120, true));
    CHECK(f.Field().get<UiTextFieldState>().caret == drawn.places[3]);
    f.Frame(Form::At(drawn.stops[3] + 1.f, 120), Form::Typed(U"_"));
    CHECK(f.Text() == "<b>_Wide</b>");
    // The caret is drawn (a thin rectangle of the field's, not a glyph), and the selection when there is one.
    auto plainQuads = [&]() {
        size_t n = 0;
        for (const UiDrawQuad& q : f.drawn.quads)
            n += q.entity == f.Field().id() && !q.glyph ? 1 : 0;
        return n;
    };
    CHECK(plainQuads() == 3);   // its Panel, its focus ring and the caret
    UiTyping all;
    all.selectAll = true;
    f.Frame(Form::At(200, 120), all);
    CHECK(plainQuads() == 4);   // and the selection behind the letters

    // A text much longer than the box: with the caret at its end, it is drawn moved left so the
    // caret stays inside; the first stop is then left of the box.
    Json::Value more(Json::objectValue);
    more["maxLength"] = 63;
    Form wide(std::string(60, 'W'), more);
    wide.fonts = &fonts;
    wide.Draw();
    wide.Frame(Form::At(380, 120, true));
    UiTyping end;
    end.end = true;
    wide.Frame(Form::At(380, 120), end);
    wide.Draw();
    REQUIRE(wide.drawn.fields.size() == 1);
    CHECK(wide.drawn.fields[0].stops.front() < 0.f);
    CHECK(wide.drawn.fields[0].stops.back() <= 390.f);
    CHECK(wide.drawn.fields[0].stops.back() > 300.f);
    // An empty field shows its placeholder, faint; no stops but the first.
    Json::Value hint(Json::objectValue);
    hint["placeholder"] = "Your name";
    Form empty("", hint);
    empty.fonts = &fonts;
    empty.Draw();
    size_t faint = 0;
    for (const UiDrawQuad& q : empty.drawn.quads)
        faint += q.glyph && q.colour[3] < 0.6f ? 1 : 0;
    CHECK(faint == 8);   // the letters of "Your name" (the space draws nothing)
    CHECK(empty.drawn.fields[0].places == std::vector<int>{ 0 });
}
