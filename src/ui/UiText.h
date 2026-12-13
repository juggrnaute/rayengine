// RayEngine - game UI's text (docs/plans/ui.md, U2): a font read from any font file (FreeType), its
// letters placed by HarfBuzz (kerning, ligatures, the font's own rules), broken into lines that fit,
// and each letter drawn from a distance sheet (drawn by FreeType, its distances worked out here) so it
// stays sharp at any size.
// The sheet is filled the first time each letter is drawn, not when the font imports: text changes
// while playing (a score, a name) and shaping can pick letter forms no import could guess.
// No GPU: render/UiPass uploads the sheet and draws the quads ui/UiScene makes from this.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ray
{
    // A letter's distance sheet is made at this many pixels to the font's height (its em), with this
    // many pixels of distance either side of the outline: big enough for text up to a few times this
    // size to stay sharp, small enough that a sheet holds a few hundred letters.
    inline constexpr int kUiGlyphPixels = 48;
    inline constexpr int kUiGlyphSpread = 6;

    enum class UiTextAlign : uint8_t { Start, Centre, End };

    // Bold made from any font (U2b): each letter's outline pushed out by this much of its size (and
    // its advance widened by twice that); italic: slanted by this much across for each up.
    inline constexpr float kUiBoldEm = 0.025f;
    inline constexpr float kUiItalicSlant = 0.2f;
    // How far past a letter's outline its sheet's distances go, times its size (kUiGlyphSpread of
    // kUiGlyphPixels, less a little): bold, the outline and half a shadow's softness fit inside it.
    // The outline is at most kUiOutlineMost of it.
    inline constexpr float kUiTextReach = 0.115f;
    inline constexpr float kUiOutlineMost = 0.08f;

    // A stretch of a text's letters in one style, from its marks (ParseUiTextMarks). `size`: points
    // (0: the Text's own Size); `sizeScale`: times the Text's Size (with `size` 0).
    struct UiTextStyle
    {
        bool bold = false, italic = false;
        bool coloured = false;
        float colour[4] = { 1.f, 1.f, 1.f, 1.f };   // display-encoded (sRGB) colour and opacity, as written
        float size = 0.f;
        float sizeScale = 1.f;
        bool operator==(const UiTextStyle&) const = default;
    };

    struct UiTextRun
    {
        uint32_t start = 0, end = 0;   // bytes of UiMarkedText::plain
        uint16_t style = 0;            // into UiMarkedText::styles
    };

    // A text with its marks read: the words without them, and the styles of its stretches (every byte
    // in one run; style 0 the plain one). Marks: <b>bold</b>, <i>italic</i>, <color=#ffcc00>colour</color>
    // (#rgb, #rgba, #rrggbb or #rrggbbaa; also spelt colour), <size=48>points</size> or <size=150%>times its
    // Size</size>, <br> a new line. They nest; a closing mark ends the latest of its kind; anything else
    // in angle brackets (a < b) is drawn as written.
    struct UiMarkedText
    {
        std::string plain;
        std::vector<UiTextStyle> styles;
        std::vector<UiTextRun> runs;
    };
    UiMarkedText ParseUiTextMarks(const std::string& text);

    // A letter placed: which of the font's glyphs, and where its pen sits (points, from the text's
    // top-left; y is the baseline).
    struct UiGlyphPlacement
    {
        uint32_t glyph = 0;
        float x = 0.f, y = 0.f;
        float size = 0.f;         // points: its font's size (its style's, or the text's)
        uint16_t style = 0;       // into the marked text's styles (0: plain)
        // (U6b, for a Text Field's caret:) the byte of the plain text it starts at, how far its letter
        // sits from its pen (x - lead is the pen), and how far the pen moves on after it. Points.
        uint32_t at = 0;
        float lead = 0.f, advance = 0.f;
    };

    struct UiTextLine
    {
        uint32_t first = 0, count = 0;   // its glyphs in UiTextLayout::glyphs
        float width = 0.f;               // points, without spaces at its end
    };

    // Text laid out in points: its letters, its lines (each starting at x 0: aligned when drawn, in the
    // box's width) and how big it is.
    struct UiTextLayout
    {
        std::vector<UiGlyphPlacement> glyphs;
        std::vector<UiTextLine> lines;
        float width = 0.f, height = 0.f;
    };

    // A letter's distance sheet: 8 bits, 128 on the outline, more inside (as FreeType's SDF), made at
    // kUiGlyphPixels to the em. `left` and `top`: where its top-left corner sits from the pen, pixels
    // at that size (y up from the baseline). Empty for a letter with no shape (a space).
    struct UiGlyphBitmap
    {
        int width = 0, height = 0;
        int left = 0, top = 0;
        std::vector<uint8_t> pixels;
    };

    class UiFont
    {
    public:
        // Reads a font file's bytes (.ttf, .otf; the first face of a collection). Null with `error` set
        // if FreeType or HarfBuzz can't read it.
        static std::shared_ptr<UiFont> Load(std::vector<uint8_t> bytes, std::string& error);
        ~UiFont();
        UiFont(const UiFont&) = delete;
        UiFont& operator=(const UiFont&) = delete;

        // Lays `text` (UTF-8; '\n' starts a new line) out at `size` points (the font's em), its lines
        // `lineSpacing` times the font's own spacing apart, broken at spaces to fit `maxWidth` points
        // (0 or less: never broken; a word longer than a line is broken between its letters).
        UiTextLayout Layout(const std::string& text, float size, float lineSpacing, float maxWidth) const;
        // The same for a marked text: each stretch at its style's size (bold a little wider), each line
        // as tall as its biggest letters.
        UiTextLayout Layout(const UiMarkedText& text, float size, float lineSpacing, float maxWidth) const;
        // The distance sheet of one of its glyphs.
        bool GlyphSdf(uint32_t glyph, UiGlyphBitmap& out) const;
        // Its family's name as the file gives it ("Inter"), for messages.
        [[nodiscard]] const std::string& Name() const { return m_name; }

    private:
        UiFont() = default;
        struct Impl;
        std::unique_ptr<Impl> m_impl;
        std::string m_name;
    };

    // The sheet the letters are drawn from: one 8-bit texture for every font, filled a letter at a time
    // as text needs it (shelves of letters, left to right). When full, it's emptied and filled again
    // from what's drawn next (a frame of missing letters, once).
    class UiFontAtlas
    {
    public:
        static constexpr uint32_t kSize = 1024;   // pixels each way (1 MB)

        struct Entry
        {
            float u0 = 0.f, v0 = 0.f, u1 = 0.f, v1 = 0.f;
            int width = 0, height = 0;   // pixels of the sheet
            int left = 0, top = 0;       // as UiGlyphBitmap's
            bool empty = true;           // nothing to draw (a space)
        };

        // Where `font`'s `glyph` is on the sheet, added now if it isn't; null when the sheet is full
        // (emptied at the next BeginFrame).
        const Entry* Find(uint32_t fontId, const UiFont& font, uint32_t glyph);
        // Empties the sheet if it filled up last frame.
        void BeginFrame();

        [[nodiscard]] const std::vector<uint8_t>& Pixels() const { return m_pixels; }
        // Changed since the renderer last uploaded it (it clears this).
        [[nodiscard]] bool Dirty() const { return m_dirty; }
        void ClearDirty() { m_dirty = false; }
        [[nodiscard]] uint32_t GlyphCount() const { return uint32_t(m_entries.size()); }
        // How many times it filled up and was emptied (tests, Stats).
        [[nodiscard]] uint32_t Resets() const { return m_resets; }

    private:
        std::unordered_map<uint64_t, Entry> m_entries;
        std::vector<uint8_t> m_pixels = std::vector<uint8_t>(size_t(kSize) * kSize, 0);
        uint32_t m_shelfX = 0, m_shelfY = 0, m_shelfHeight = 0;
        bool m_full = false;
        bool m_dirty = true;
        uint32_t m_resets = 0;
    };

    // The fonts in use, read once each: by a key (a font asset's GUID and content, "" the engine's own
    // font), through `read` (the file's bytes for a key; false: missing). A font that can't be read
    // is said once and drawn in the engine's own font instead.
    class UiFonts
    {
    public:
        using Reader = std::function<bool(const std::string& key, std::vector<uint8_t>& bytes)>;
        explicit UiFonts(Reader read) : m_read(std::move(read)) {}

        // The font for `key`, with an id for the atlas; the engine's own for one that can't be read (null
        // only if that can't be read either).
        const UiFont* Get(const std::string& key, uint32_t& id);
        UiFontAtlas& Atlas() { return m_atlas; }

        // A text laid out (its marks read), remembered: laid out again only when its words, font, size,
        // spacing or width change (a HUD that doesn't change costs a lookup a frame). Kept until a
        // couple of hundred frames pass without it.
        struct Laid
        {
            UiMarkedText marked;
            UiTextLayout layout;
            uint64_t used = 0;
        };
        // `plain`: its marks not read (a Text Field's typing: <b> is three letters).
        const Laid& Layout(uint32_t fontId, const UiFont& font, const std::string& text, float size, float lineSpacing, float maxWidth,
            bool plain = false);
        // A new frame: the sheet (UiFontAtlas::BeginFrame), and layouts long unused let go.
        void BeginFrame();
        [[nodiscard]] size_t LayoutsKept() const { return m_layouts.size(); }
        [[nodiscard]] uint64_t LayoutsMade() const { return m_layoutsMade; }
        // The fonts that couldn't be read since last asked ("key: why"), to say once each.
        std::vector<std::string> TakeFailures() { return std::exchange(m_failures, {}); }

    private:
        struct Loaded
        {
            std::shared_ptr<UiFont> font;
            uint32_t id = 0;
        };
        Reader m_read;
        std::unordered_map<std::string, Loaded> m_fonts;
        uint32_t m_nextId = 1;
        UiFontAtlas m_atlas;
        std::vector<std::string> m_failures;
        std::unordered_map<std::string, Laid> m_layouts;
        uint64_t m_frame = 0;
        uint64_t m_layoutsMade = 0;
    };
}
