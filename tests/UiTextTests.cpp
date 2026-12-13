// RayEngine tests - game UI's text (ui/UiText): fonts read, letters placed and broken into lines,
// their distance sheets made and packed, with the engine's own font (assets/fonts/Inter-Regular.ttf).
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiText.h"

#include <doctest/doctest.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

using namespace ray;

namespace
{
    std::vector<uint8_t> ReadInter()
    {
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/assets/fonts/Inter-Regular.ttf", std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
    }

    std::shared_ptr<UiFont> Inter()
    {
        std::string error;
        std::shared_ptr<UiFont> font = UiFont::Load(ReadInter(), error);
        REQUIRE_MESSAGE(font, error);
        return font;
    }
}

TEST_CASE("A font file is read; anything else is refused with a reason")
{
    CHECK(Inter()->Name() == "Inter");
    std::string error;
    CHECK(!UiFont::Load({ 1, 2, 3, 4 }, error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!UiFont::Load({}, error));
    CHECK(!error.empty());
}

TEST_CASE("Text is laid out on one line, as long as its letters, scaled with its size")
{
    const auto font = Inter();
    const UiTextLayout small = font->Layout("Hello", 20.f, 1.f, 0.f);
    const UiTextLayout big = font->Layout("Hello", 40.f, 1.f, 0.f);
    REQUIRE(small.lines.size() == 1);
    CHECK(small.glyphs.size() == 5);
    CHECK(small.width > 30.f);
    CHECK(small.width < 80.f);
    CHECK(big.width == doctest::Approx(small.width * 2.f).epsilon(0.01));
    CHECK(big.height == doctest::Approx(small.height * 2.f).epsilon(0.01));
    // Letters left to right on one baseline, inside the text's height.
    for (size_t i = 1; i < small.glyphs.size(); ++i)
    {
        CHECK(small.glyphs[i].x > small.glyphs[i - 1].x);
        CHECK(small.glyphs[i].y == doctest::Approx(small.glyphs[0].y));
    }
    CHECK(small.glyphs[0].y > 0.f);
    CHECK(small.glyphs[0].y < small.height);
}

TEST_CASE("Kerning: pairs the font tightens come out narrower than their letters apart")
{
    const auto font = Inter();
    const float together = font->Layout("AV", 100.f, 1.f, 0.f).width;
    const float apart = font->Layout("A", 100.f, 1.f, 0.f).width + font->Layout("V", 100.f, 1.f, 0.f).width;
    CHECK(together < apart - 1.f);
}

TEST_CASE("Wrapping breaks at spaces to fit, a long word between its letters; new lines where asked")
{
    const auto font = Inter();
    const UiTextLayout one = font->Layout("one two three four", 20.f, 1.f, 0.f);
    CHECK(one.lines.size() == 1);
    const UiTextLayout wrapped = font->Layout("one two three four", 20.f, 1.f, one.width * 0.55f);
    CHECK(wrapped.lines.size() == 2);
    for (const UiTextLine& line : wrapped.lines)
        CHECK(line.width <= one.width * 0.55f + 0.01f);
    // Each line starts at 0; the second is lower.
    CHECK(wrapped.glyphs[wrapped.lines[1].first].x == doctest::Approx(0.f).epsilon(0.5));
    CHECK(wrapped.glyphs[wrapped.lines[1].first].y > wrapped.glyphs[0].y);
    CHECK(wrapped.height > one.height);

    const UiTextLayout longWord = font->Layout("abcdefghijklmnop", 20.f, 1.f, 40.f);
    CHECK(longWord.lines.size() > 2);
    for (const UiTextLine& line : longWord.lines)
        CHECK(line.width <= 40.01f);

    const UiTextLayout lines = font->Layout("a\nb\n\nc", 20.f, 1.f, 0.f);
    CHECK(lines.lines.size() == 4);
    CHECK(lines.lines[2].count == 0);
    // Line Spacing spreads them.
    CHECK(font->Layout("a\nb", 20.f, 2.f, 0.f).height > font->Layout("a\nb", 20.f, 1.f, 0.f).height + 10.f);
}

TEST_CASE("Spaces at a line's end don't count in its width; empty text is a line tall")
{
    const auto font = Inter();
    CHECK(font->Layout("word   ", 20.f, 1.f, 0.f).width == doctest::Approx(font->Layout("word", 20.f, 1.f, 0.f).width));
    const UiTextLayout empty = font->Layout("", 20.f, 1.f, 0.f);
    CHECK(empty.glyphs.empty());
    CHECK(empty.width == 0.f);
    CHECK(empty.height > 15.f);
}

TEST_CASE("A letter's distance sheet: inside above 128, outside below; a space has none")
{
    const auto font = Inter();
    const UiTextLayout layout = font->Layout("O ", 20.f, 1.f, 0.f);
    REQUIRE(layout.glyphs.size() == 2);
    UiGlyphBitmap o;
    REQUIRE(font->GlyphSdf(layout.glyphs[0].glyph, o));
    CHECK(o.width > kUiGlyphPixels / 2);
    CHECK(o.height > kUiGlyphPixels / 2);
    CHECK(o.pixels[0] < 128);   // (a corner of the sheet: outside the O)
    uint8_t most = 0;
    for (uint8_t p : o.pixels)
        most = std::max(most, p);
    CHECK(most > 128);
    UiGlyphBitmap space;
    REQUIRE(font->GlyphSdf(layout.glyphs[1].glyph, space));
    CHECK(space.width == 0);
}

TEST_CASE("The sheet packs letters once each, and empties itself when full")
{
    const auto font = Inter();
    UiFontAtlas atlas;
    const UiTextLayout layout = font->Layout("ab", 20.f, 1.f, 0.f);
    const UiFontAtlas::Entry* a = atlas.Find(1, *font, layout.glyphs[0].glyph);
    const UiFontAtlas::Entry* b = atlas.Find(1, *font, layout.glyphs[1].glyph);
    REQUIRE(a);
    REQUIRE(b);
    CHECK(!a->empty);
    CHECK(a->u1 <= b->u0);   // (side by side on a shelf)
    CHECK(atlas.Find(1, *font, layout.glyphs[0].glyph) == a);
    CHECK(atlas.GlyphCount() == 2);
    // Thousands of glyphs (all of Inter's) overflow it: missing until the next frame empties it.
    bool filled = false;
    for (uint32_t g = 1; g < 3000 && !filled; ++g)
        filled = atlas.Find(1, *font, g) == nullptr;
    CHECK(filled);
    atlas.BeginFrame();
    CHECK(atlas.Resets() == 1);
    CHECK(atlas.GlyphCount() == 0);
    CHECK(atlas.Find(1, *font, layout.glyphs[0].glyph));
}

TEST_CASE("Fonts are read once each; one that can't be read falls back to the engine's own")
{
    int reads = 0;
    UiFonts fonts([&](const std::string& key, std::vector<uint8_t>& bytes) {
        ++reads;
        if (key.empty())
            bytes = ReadInter();
        else if (key == "broken")
            bytes = { 1, 2, 3 };
        else
            return false;
        return true;
    });
    uint32_t id = 0, again = 0, broken = 0;
    REQUIRE(fonts.Get("", id));
    REQUIRE(fonts.Get("", again));
    CHECK(id == again);
    CHECK(reads == 1);
    REQUIRE(fonts.Get("broken", broken));
    CHECK(broken == id);
    CHECK(fonts.TakeFailures().size() == 1);
    fonts.Get("broken", broken);
    CHECK(fonts.TakeFailures().empty());   // (said once)
}

TEST_CASE("UI text: letters' distances close to FreeType's exact ones from the outline, in the same box")
{
    // The sheet is made from the drawn letter (fast), not from its outline (FreeType's SDF renderer,
    // exact but 20 to 30 times slower): near the edge, where it draws, it must stay within a fraction
    // of a sheet pixel of the exact one. (Measured when written: mean 0.15, worst 0.66, at corners.)
    const std::vector<uint8_t> bytes = ReadInter();
    std::shared_ptr<UiFont> font = Inter();
    FT_Library library = nullptr;
    REQUIRE(FT_Init_FreeType(&library) == 0);
    FT_Int spread = kUiGlyphSpread;
    FT_Property_Set(library, "sdf", "spread", &spread);
    FT_Face face = nullptr;
    REQUIRE(FT_New_Memory_Face(library, bytes.data(), FT_Long(bytes.size()), 0, &face) == 0);
    FT_Set_Pixel_Sizes(face, 0, kUiGlyphPixels);
    double worst = 0.0, sum = 0.0;
    int count = 0;
    for (char c : std::string("aWgeS@&Q0i"))
    {
        const FT_UInt glyph = FT_Get_Char_Index(face, FT_ULong(c));
        UiGlyphBitmap ours;
        REQUIRE(font->GlyphSdf(glyph, ours));
        REQUIRE(FT_Load_Glyph(face, glyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0);
        REQUIRE(FT_Render_Glyph(face->glyph, FT_RENDER_MODE_SDF) == 0);
        const FT_Bitmap& exact = face->glyph->bitmap;
        CHECK(ours.left == face->glyph->bitmap_left);
        CHECK(ours.top == face->glyph->bitmap_top);
        REQUIRE(ours.width == int(exact.width));
        REQUIRE(ours.height == int(exact.rows));
        for (int y = 0; y < ours.height; ++y)
            for (int x = 0; x < ours.width; ++x)
            {
                auto pixels = [](int value) { return (value - 128.0) / 128.0 * kUiGlyphSpread; };
                const double theirs = pixels(exact.buffer[y * exact.pitch + x]);
                if (std::abs(theirs) > 2.0)
                    continue;   // (only near the edge: what's drawn)
                const double error = std::abs(theirs - pixels(ours.pixels[size_t(y) * size_t(ours.width) + size_t(x)]));
                worst = std::max(worst, error);
                sum += error;
                ++count;
            }
    }
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    REQUIRE(count > 1000);
    CHECK(sum / count < 0.25);
    CHECK(worst < 1.0);
}

TEST_CASE("Text marks: bold, italic, colour, size and a new line read out of the words; anything else in angle brackets kept")
{
    const UiMarkedText m = ParseUiTextMarks("Hi <b>there <i>you</i></b> <color=#ff8000>gold</color><br><size=150%>big</size> a < b <x>");
    CHECK(m.plain == "Hi there you gold\nbig a < b <x>");
    auto styleAt = [&](const std::string& word) -> const UiTextStyle& {
        const uint32_t at = uint32_t(m.plain.find(word));
        for (const UiTextRun& r : m.runs)
            if (at >= r.start && at < r.end)
                return m.styles[r.style];
        return m.styles[0];
    };
    CHECK_FALSE(styleAt("Hi").bold);
    CHECK(styleAt("there").bold);
    CHECK_FALSE(styleAt("there").italic);
    CHECK(styleAt("you").bold);
    CHECK(styleAt("you").italic);
    CHECK(styleAt("gold").coloured);
    CHECK(styleAt("gold").colour[0] == doctest::Approx(1.f));
    CHECK(styleAt("gold").colour[1] == doctest::Approx(128.f / 255.f));
    CHECK(styleAt("gold").colour[2] == doctest::Approx(0.f));
    CHECK(styleAt("big").sizeScale == doctest::Approx(1.5f));
    CHECK(styleAt("big").size == 0.f);
    CHECK(styleAt("a <").sizeScale == 1.f);
    // Every byte in one run, in order.
    uint32_t next = 0;
    for (const UiTextRun& r : m.runs)
    {
        CHECK(r.start == next);
        next = r.end;
    }
    CHECK(next == m.plain.size());

    // Points, short and long colours, the British spelling, nesting, a stray closing mark.
    const UiMarkedText n = ParseUiTextMarks("<size=48>a<colour=#0f08>b<color=#11223344>c</color>d</colour></size></b>e");
    CHECK(n.plain == "abcde");
    CHECK(n.styles[n.runs[0].style].size == 48.f);
    const UiTextStyle& b = n.styles[n.runs[1].style];
    CHECK(b.coloured);
    CHECK(b.colour[1] == doctest::Approx(1.f));
    CHECK(b.colour[3] == doctest::Approx(136.f / 255.f));
    CHECK(n.styles[n.runs[2].style].colour[0] == doctest::Approx(17.f / 255.f));
    CHECK(n.styles[n.runs[3].style].colour[1] == doctest::Approx(1.f));   // (back to the outer colour)
    CHECK(n.styles[n.runs.back().style] == UiTextStyle());
    // Not marks: a bad colour or size, an unclosed bracket.
    CHECK(ParseUiTextMarks("<color=red>x").plain == "<color=red>x");
    CHECK(ParseUiTextMarks("<size=big>x").plain == "<size=big>x");
    CHECK(ParseUiTextMarks("3 <4").plain == "3 <4");
    CHECK(ParseUiTextMarks("<B>X</B>").styles.size() == 2);   // (marks in capitals too)
}

TEST_CASE("Text marks laid out: bold a little wider, a bigger size makes its line taller, each line as tall as its biggest letters")
{
    std::shared_ptr<UiFont> font = Inter();
    REQUIRE(font);
    const UiTextLayout plain = font->Layout(ParseUiTextMarks("Hello"), 32.f, 1.f, 0.f);
    const UiTextLayout bold = font->Layout(ParseUiTextMarks("<b>Hello</b>"), 32.f, 1.f, 0.f);
    CHECK(bold.width == doctest::Approx(plain.width + 5.f * 2.f * kUiBoldEm * 32.f).epsilon(0.01));
    CHECK(bold.height == doctest::Approx(plain.height));
    // The same as the plain Layout without marks.
    CHECK(plain.width == doctest::Approx(font->Layout("Hello", 32.f, 1.f, 0.f).width));
    CHECK(plain.height == doctest::Approx(font->Layout("Hello", 32.f, 1.f, 0.f).height));

    const UiTextLayout big = font->Layout(ParseUiTextMarks("Hi <size=64>BIG</size>\nsmall"), 32.f, 1.f, 0.f);
    const UiTextLayout even = font->Layout(ParseUiTextMarks("Hi BIG\nsmall"), 32.f, 1.f, 0.f);
    REQUIRE(big.lines.size() == 2);
    CHECK(big.glyphs[3].size == 64.f);
    CHECK(big.glyphs[0].size == 32.f);
    // The first line's baseline lower (its big letters' ascent), the second line further down.
    CHECK(big.glyphs[0].y > even.glyphs[0].y + 10.f);
    CHECK(big.glyphs[0].y == doctest::Approx(big.glyphs[3].y));   // (one baseline a line)
    const float secondBig = big.glyphs[big.lines[1].first].y, secondEven = even.glyphs[even.lines[1].first].y;
    CHECK(secondBig - big.glyphs[0].y > secondEven - even.glyphs[0].y);
    CHECK(big.height > even.height);
    // Percent sizes follow the Text's own size.
    CHECK(font->Layout(ParseUiTextMarks("<size=200%>W</size>"), 20.f, 1.f, 0.f).glyphs[0].size == 40.f);
}

TEST_CASE("Text layouts are remembered: laid out again only when something about them changes, let go when unused")
{
    UiFonts fonts([](const std::string&, std::vector<uint8_t>& bytes) {
        bytes = ReadInter();
        return !bytes.empty();
    });
    uint32_t id = 0;
    const UiFont* font = fonts.Get("", id);
    REQUIRE(font);
    const UiFonts::Laid& a = fonts.Layout(id, *font, "Score: <b>10</b>", 32.f, 1.f, 0.f);
    CHECK(a.marked.plain == "Score: 10");
    CHECK(fonts.LayoutsMade() == 1);
    for (int frame = 0; frame < 10; ++frame)
    {
        fonts.BeginFrame();
        fonts.Layout(id, *font, "Score: <b>10</b>", 32.f, 1.f, 0.f);
    }
    CHECK(fonts.LayoutsMade() == 1);   // (the same each frame: laid out once)
    fonts.Layout(id, *font, "Score: <b>11</b>", 32.f, 1.f, 0.f);
    fonts.Layout(id, *font, "Score: <b>10</b>", 33.f, 1.f, 0.f);
    fonts.Layout(id, *font, "Score: <b>10</b>", 32.f, 1.f, 200.f);
    CHECK(fonts.LayoutsMade() == 4);
    CHECK(fonts.LayoutsKept() == 4);
    for (int frame = 0; frame < 400; ++frame)
    {
        fonts.BeginFrame();
        fonts.Layout(id, *font, "Score: <b>11</b>", 32.f, 1.f, 0.f);
    }
    CHECK(fonts.LayoutsKept() == 1);   // (the others unused for hundreds of frames)
}
