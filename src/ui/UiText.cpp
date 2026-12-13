// RayEngine - game UI's text: see UiText.h.
// Copyright (c) 2026 RayEngine contributors.

#include "ui/UiText.h"

#include <cstdlib>
#include <cstring>

#include <cctype>

#include <array>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include <hb.h>

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        // One FreeType library for the program (the UI is laid out on one thread).
        FT_Library Library()
        {
            static FT_Library library = [] {
                FT_Library made = nullptr;
                if (FT_Init_FreeType(&made) != 0)
                    return static_cast<FT_Library>(nullptr);
                return made;
            }();
            return library;
        }

        // The squared distance along a row or column to the nearest seed (Felzenszwalb and
        // Huttenlocher's linear-time transform: the lower envelope of parabolas), in place over `n`
        // values `stride` apart. `f`, `v`, `z` are scratch space at least n (z n + 1) long.
        void DistanceLine(float* grid, int offset, int stride, int n, float* f, int* v, float* z)
        {
            constexpr float kFar = 1e20f;
            for (int q = 0; q < n; ++q)
                f[q] = grid[offset + q * stride];
            int k = 0;
            v[0] = 0;
            z[0] = -kFar;
            z[1] = kFar;
            for (int q = 1; q < n; ++q)
            {
                float s;
                do
                {
                    const int r = v[k];
                    s = (f[q] - f[r] + float(q * q - r * r)) / float(2 * (q - r));
                } while (s <= z[k] && --k > -1);
                ++k;
                v[k] = q;
                z[k] = s;
                z[k + 1] = kFar;
            }
            k = 0;
            for (int q = 0; q < n; ++q)
            {
                while (z[k + 1] < float(q))
                    ++k;
                const int r = v[k];
                grid[offset + q * stride] = f[r] + float((q - r) * (q - r));
            }
        }

        void DistanceGrid(std::vector<float>& grid, int width, int height)
        {
            const int n = std::max(width, height);
            std::vector<float> f(static_cast<size_t>(n)), z(static_cast<size_t>(n) + 1);
            std::vector<int> v(static_cast<size_t>(n));
            for (int x = 0; x < width; ++x)
                DistanceLine(grid.data(), x, width, height, f.data(), v.data(), z.data());
            for (int y = 0; y < height; ++y)
                DistanceLine(grid.data(), y * width, 1, width, f.data(), v.data(), z.data());
        }

        bool IsBreakSpace(char c) { return c == ' ' || c == '\t'; }
    }

    struct UiFont::Impl
    {
        std::vector<uint8_t> bytes;   // (FreeType and HarfBuzz read from it while the font lives)
        FT_Face face = nullptr;
        hb_blob_t* blob = nullptr;
        hb_face_t* hbFace = nullptr;
        hb_font_t* hbFont = nullptr;
        float unitsPerEm = 1000.f;
        float ascender = 0.f, descender = 0.f, lineGap = 0.f;   // font units; descender negative
    };

    std::shared_ptr<UiFont> UiFont::Load(std::vector<uint8_t> bytes, std::string& error)
    {
        if (!Library())
        {
            error = "FreeType couldn't start";
            return nullptr;
        }
        if (bytes.empty())
        {
            error = "the file is empty";
            return nullptr;
        }
        std::shared_ptr<UiFont> font(new UiFont());
        font->m_impl = std::make_unique<Impl>();
        Impl& f = *font->m_impl;
        f.bytes = std::move(bytes);
        if (FT_New_Memory_Face(Library(), f.bytes.data(), FT_Long(f.bytes.size()), 0, &f.face) != 0 || !f.face)
        {
            error = "not a font FreeType can read";
            return nullptr;
        }
        if (!FT_IS_SCALABLE(f.face))
        {
            error = "a bitmap font (only outline fonts, .ttf and .otf, are drawn sharp at any size)";
            return nullptr;
        }
        f.blob = hb_blob_create(reinterpret_cast<const char*>(f.bytes.data()), unsigned(f.bytes.size()), HB_MEMORY_MODE_READONLY, nullptr,
            nullptr);
        f.hbFace = hb_face_create(f.blob, 0);
        f.hbFont = hb_font_create(f.hbFace);
        f.unitsPerEm = float(std::max<unsigned>(hb_face_get_upem(f.hbFace), 1u));
        hb_font_set_scale(f.hbFont, int(f.unitsPerEm), int(f.unitsPerEm));   // (positions in font units)
        hb_font_extents_t extents{};
        if (hb_font_get_h_extents(f.hbFont, &extents))
        {
            f.ascender = float(extents.ascender);
            f.descender = float(extents.descender);
            f.lineGap = float(extents.line_gap);
        }
        else
        {
            f.ascender = float(f.face->ascender);
            f.descender = float(f.face->descender);
            f.lineGap = float(f.face->height - f.face->ascender + f.face->descender);
        }
        font->m_name = f.face->family_name ? f.face->family_name : "";
        return font;
    }

    UiFont::~UiFont()
    {
        if (!m_impl)
            return;
        if (m_impl->hbFont)
            hb_font_destroy(m_impl->hbFont);
        if (m_impl->hbFace)
            hb_face_destroy(m_impl->hbFace);
        if (m_impl->blob)
            hb_blob_destroy(m_impl->blob);
        if (m_impl->face)
            FT_Done_Face(m_impl->face);
    }

    namespace
    {
        int HexDigit(char c)
        {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        }

        // "#rgb", "#rgba", "#rrggbb" or "#rrggbbaa" into display-encoded (sRGB) colour and opacity.
        bool ParseHexColour(const std::string& text, float (&out)[4])
        {
            if (text.size() < 2 || text[0] != '#')
                return false;
            const std::string hex = text.substr(1);
            int digits[8] = {};
            for (size_t i = 0; i < hex.size(); ++i)
                if (i >= 8 || (digits[i] = HexDigit(hex[i])) < 0)
                    return false;
            if (hex.size() == 3 || hex.size() == 4)
            {
                for (int c = 0; c < 4; ++c)
                    out[c] = c < int(hex.size()) ? float(digits[c] * 17) / 255.f : 1.f;
                return true;
            }
            if (hex.size() != 6 && hex.size() != 8)
                return false;
            for (int c = 0; c < 4; ++c)
                out[c] = c < 3 || hex.size() == 8 ? float(digits[2 * c] * 16 + digits[2 * c + 1]) / 255.f : 1.f;
            return true;
        }

        std::string Lowered(std::string text)
        {
            for (char& c : text)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
            return text;
        }
    }

    UiMarkedText ParseUiTextMarks(const std::string& text)
    {
        UiMarkedText out;
        out.styles.push_back(UiTextStyle());
        out.plain.reserve(text.size());
        int bold = 0, italic = 0;
        std::vector<std::array<float, 4>> colours;
        std::vector<std::pair<float, float>> sizes;   // (points or 0, times)
        auto current = [&] {
            UiTextStyle style;
            style.bold = bold > 0;
            style.italic = italic > 0;
            if (!colours.empty())
            {
                style.coloured = true;
                std::copy(colours.back().begin(), colours.back().end(), style.colour);
            }
            if (!sizes.empty())
            {
                style.size = sizes.back().first;
                style.sizeScale = sizes.back().second;
            }
            for (size_t i = 0; i < out.styles.size(); ++i)
                if (out.styles[i] == style)
                    return uint16_t(i);
            out.styles.push_back(style);
            return uint16_t(out.styles.size() - 1);
        };
        uint16_t style = 0;
        auto emit = [&](const char* bytes, size_t count) {
            if (count == 0)
                return;
            if (out.runs.empty() || out.runs.back().style != style)
                out.runs.push_back({ uint32_t(out.plain.size()), uint32_t(out.plain.size()), style });
            out.plain.append(bytes, count);
            out.runs.back().end = uint32_t(out.plain.size());
        };
        for (size_t i = 0; i < text.size();)
        {
            if (text[i] == '<')
            {
                const size_t close = text.find('>', i + 1);
                if (close != std::string::npos && close - i <= 32)
                {
                    const std::string tag = Lowered(text.substr(i + 1, close - i - 1));
                    bool known = true;
                    if (tag == "b")
                        ++bold;
                    else if (tag == "/b")
                        bold = std::max(bold - 1, 0);
                    else if (tag == "i")
                        ++italic;
                    else if (tag == "/i")
                        italic = std::max(italic - 1, 0);
                    else if (tag == "br" || tag == "br/")
                        emit("\n", 1);
                    else if (tag.rfind("color=", 0) == 0 || tag.rfind("colour=", 0) == 0)
                    {
                        std::array<float, 4> colour{};
                        float parsed[4];
                        known = ParseHexColour(tag.substr(tag.find('=') + 1), parsed);
                        if (known)
                        {
                            std::copy(std::begin(parsed), std::end(parsed), colour.begin());
                            colours.push_back(colour);
                        }
                    }
                    else if (tag == "/color" || tag == "/colour")
                    {
                        if (!colours.empty())
                            colours.pop_back();
                    }
                    else if (tag.rfind("size=", 0) == 0)
                    {
                        const std::string value = tag.substr(5);
                        char* end = nullptr;
                        const float number = value.empty() ? 0.f : std::strtof(value.c_str(), &end);
                        const bool percent = end && *end == '%' && end[1] == '\0';
                        known = end && (percent || *end == '\0') && std::isfinite(number) && number > 0.f;
                        if (known)
                            sizes.push_back(percent ? std::make_pair(0.f, std::clamp(number / 100.f, 0.01f, 20.f))
                                                    : std::make_pair(std::clamp(number, 1.f, 1000.f), 1.f));
                    }
                    else if (tag == "/size")
                    {
                        if (!sizes.empty())
                            sizes.pop_back();
                    }
                    else
                        known = false;
                    if (known)
                    {
                        style = current();
                        i = close + 1;
                        continue;
                    }
                }
            }
            // An ordinary character (or a '<' that starts no mark): as written.
            emit(&text[i], 1);
            ++i;
        }
        return out;
    }

    UiTextLayout UiFont::Layout(const std::string& text, float size, float lineSpacing, float maxWidth) const
    {
        UiMarkedText plain;
        plain.plain = text;
        plain.styles.push_back(UiTextStyle());
        plain.runs.push_back({ 0u, uint32_t(text.size()), 0 });
        return Layout(plain, size, lineSpacing, maxWidth);
    }

    UiTextLayout UiFont::Layout(const UiMarkedText& marked, float size, float lineSpacing, float maxWidth) const
    {
        UiTextLayout out;
        const Impl& f = *m_impl;
        const std::string& text = marked.plain;
        const float baseSize = std::max(std::isfinite(size) ? size : 0.f, 0.f);
        const float spacing = std::isfinite(lineSpacing) ? std::max(lineSpacing, 0.f) : 1.f;
        const bool wrap = std::isfinite(maxWidth) && maxWidth > 0.f;
        auto sizeOf = [&](uint16_t style) {
            const UiTextStyle& s = style < marked.styles.size() ? marked.styles[style] : marked.styles.front();
            return s.size > 0.f ? s.size : baseSize * s.sizeScale;
        };
        auto boldOf = [&](uint16_t style) { return style < marked.styles.size() && marked.styles[style].bold; };

        // Beside each placed glyph: how far it advances the pen, and whether it's a space (a line's
        // width leaves out the spaces at its end).
        std::vector<float> advances, leads;   // (lead: how far its letter sits past the pen: shaping's offset, bold's)
        std::vector<uint8_t> spaces;
        auto startLine = [&] {
            UiTextLine line;
            line.first = uint32_t(out.glyphs.size());
            out.lines.push_back(line);
        };
        startLine();
        hb_buffer_t* buffer = hb_buffer_create();
        size_t run = 0;   // (the run the letters are in: they come in order within a paragraph)
        // Each paragraph (between '\n's) shaped whole, then broken into lines at spaces.
        for (size_t start = 0; start <= text.size();)
        {
            size_t end = text.find('\n', start);
            if (end == std::string::npos)
                end = text.size();
            if (start != 0)
                startLine();
            if (end > start)
            {
                hb_buffer_reset(buffer);
                hb_buffer_add_utf8(buffer, text.data() + start, int(end - start), 0, int(end - start));
                hb_buffer_guess_segment_properties(buffer);
                hb_shape(f.hbFont, buffer, nullptr, 0);
                unsigned count = 0;
                const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
                const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buffer, &count);
                float pen = 0.f;          // along the line, points
                int breakAt = -1;         // the first letter after the last run of spaces on this line
                bool afterSpace = false;
                for (unsigned i = 0; i < count; ++i)
                {
                    const size_t at = start + info[i].cluster;
                    // (A right-to-left paragraph's letters come backwards: look from the start then.)
                    if (run < marked.runs.size() && at < marked.runs[run].start)
                        run = 0;
                    while (run + 1 < marked.runs.size() && at >= marked.runs[run].end)
                        ++run;
                    const uint16_t style = run < marked.runs.size() ? marked.runs[run].style : 0;
                    const float glyphSize = sizeOf(style);
                    const float scale = glyphSize / f.unitsPerEm;   // points a font unit
                    const bool space = IsBreakSpace(text[at]);
                    const float advance = float(pos[i].x_advance) * scale + (boldOf(style) ? 2.f * kUiBoldEm * glyphSize : 0.f);
                    if (!space && afterSpace)
                        breakAt = int(out.glyphs.size());
                    afterSpace = space;
                    UiTextLine& line = out.lines.back();
                    if (wrap && !space && pen + advance > maxWidth + 0.001f && out.glyphs.size() > line.first)
                    {
                        // Too long: carry on from the last space, else (one word longer than the line) here.
                        const uint32_t from = breakAt > int(line.first) ? uint32_t(breakAt) : uint32_t(out.glyphs.size());
                        const float shift = from < out.glyphs.size() ? out.glyphs[from].x - leads[from] : pen;   // (its pen, not its letter)
                        startLine();
                        out.lines.back().first = from;
                        for (uint32_t g = from; g < out.glyphs.size(); ++g)
                            out.glyphs[g].x -= shift;
                        pen -= shift;
                        breakAt = -1;
                    }
                    UiGlyphPlacement g;
                    g.glyph = info[i].codepoint;
                    const float lead = float(pos[i].x_offset) * scale + (boldOf(style) ? kUiBoldEm * glyphSize : 0.f);
                    g.x = pen + lead;
                    g.y = -float(pos[i].y_offset) * scale;   // (the baseline added below)
                    g.size = glyphSize;
                    g.style = style;
                    g.at = uint32_t(at);
                    g.lead = lead;
                    g.advance = advance;
                    out.glyphs.push_back(g);
                    advances.push_back(advance);
                    leads.push_back(lead);
                    spaces.push_back(space ? 1 : 0);
                    pen += advance;
                }
            }
            start = end + 1;
        }
        hb_buffer_destroy(buffer);

        // Each line's count and width (to the end of its last letter that isn't a space), and its
        // baseline: each line as tall as its biggest letters (the text's own size on an empty line).
        float top = 0.f, lastAdvance = 0.f, lastHeight = 0.f;
        for (size_t l = 0; l < out.lines.size(); ++l)
        {
            UiTextLine& line = out.lines[l];
            const uint32_t next = l + 1 < out.lines.size() ? out.lines[l + 1].first : uint32_t(out.glyphs.size());
            line.count = next - line.first;
            line.width = 0.f;
            float biggest = 0.f;
            for (uint32_t i = line.first; i < next; ++i)
            {
                biggest = std::max(biggest, out.glyphs[i].size);
                if (!spaces[i])
                    line.width = std::max(line.width, out.glyphs[i].x - leads[i] + advances[i]);
            }
            if (line.count == 0)
                biggest = baseSize;
            const float scale = biggest / f.unitsPerEm;
            if (l > 0)
                top += lastAdvance;
            for (uint32_t i = line.first; i < next; ++i)
                out.glyphs[i].y += top + f.ascender * scale;
            lastAdvance = (f.ascender - f.descender + f.lineGap) * scale * spacing;
            lastHeight = (f.ascender - f.descender) * scale;
            out.width = std::max(out.width, line.width);
        }
        out.height = top + lastHeight;
        return out;
    }

    bool UiFont::GlyphSdf(uint32_t glyph, UiGlyphBitmap& out) const
    {
        out = {};
        FT_Face face = m_impl->face;
        // Drawn plainly (coverage), then the distance to its edge worked out here: FreeType's own
        // distance makers took 1 to 2 ms a letter (Linux build machine), this about 0.065 ms. The edge
        // is placed inside a partly covered pixel by how much it's covered (as Mapbox's TinySDF does):
        // near the edge within 0.15 of a sheet pixel of FreeType's exact distances on average, 0.66 at
        // worst (corners). kFine 2 draws it twice as big and averages down: half the error, 5 times the
        // cost (0.31 ms), if very big titles ever show wobbly edges.
        constexpr int kFine = 1;
        if (FT_Set_Pixel_Sizes(face, 0, kUiGlyphPixels * kFine) != 0)
            return false;
        if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0)
            return false;
        if (face->glyph->format != FT_GLYPH_FORMAT_OUTLINE || face->glyph->outline.n_points == 0)
            return true;   // (no shape: a space)
        if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0)
            return false;
        const FT_Bitmap& bitmap = face->glyph->bitmap;
        if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
            return false;
        // The sheet's box (its pixels, y up): the letter's, widened to whole sheet pixels, and the spread.
        auto floorDiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
        const int fineLeft = face->glyph->bitmap_left, fineTop = face->glyph->bitmap_top;
        const int left = floorDiv(fineLeft, kFine) - kUiGlyphSpread;
        const int right = -floorDiv(-(fineLeft + int(bitmap.width)), kFine) + kUiGlyphSpread;
        const int top = -floorDiv(-fineTop, kFine) + kUiGlyphSpread;
        const int bottom = floorDiv(fineTop - int(bitmap.rows), kFine) - kUiGlyphSpread;
        const int w = right - left, h = top - bottom;
        const int fw = w * kFine, fh = h * kFine;
        const int offsetX = fineLeft - left * kFine, offsetY = top * kFine - fineTop;
        constexpr float kFar = 1e20f;
        std::vector<float> outside(size_t(fw) * size_t(fh), kFar), inside(size_t(fw) * size_t(fh), 0.f);
        for (int y = 0; y < int(bitmap.rows); ++y)
            for (int x = 0; x < int(bitmap.width); ++x)
            {
                const float a = float(bitmap.buffer[y * bitmap.pitch + x]) / 255.f;
                const size_t i = size_t(y + offsetY) * size_t(fw) + size_t(x + offsetX);
                if (a >= 1.f)
                {
                    outside[i] = 0.f;
                    inside[i] = kFar;
                }
                else if (a > 0.f)
                {
                    const float d = 0.5f - a;
                    outside[i] = d > 0.f ? d * d : 0.f;
                    inside[i] = d < 0.f ? d * d : 0.f;
                }
            }
        DistanceGrid(outside, fw, fh);
        DistanceGrid(inside, fw, fh);
        out.width = w;
        out.height = h;
        out.left = left;
        out.top = top;
        out.pixels.resize(size_t(w) * size_t(h));
        const float toByte = 128.f / float(kUiGlyphSpread * kFine * kFine * kFine);   // (summed, fine pixels)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                float distance = 0.f;   // (fine pixels, more outside, summed over the sheet pixel's)
                for (int sy = 0; sy < kFine; ++sy)
                    for (int sx = 0; sx < kFine; ++sx)
                    {
                        const size_t i = size_t(y * kFine + sy) * size_t(fw) + size_t(x * kFine + sx);
                        distance += std::sqrt(outside[i]) - std::sqrt(inside[i]);
                    }
                out.pixels[size_t(y) * size_t(w) + size_t(x)] = uint8_t(std::clamp(std::lround(128.f - distance * toByte), 0l, 255l));
            }
        return true;
    }

    const UiFontAtlas::Entry* UiFontAtlas::Find(uint32_t fontId, const UiFont& font, uint32_t glyph)
    {
        const uint64_t key = (uint64_t(fontId) << 32) | glyph;
        if (const auto found = m_entries.find(key); found != m_entries.end())
            return &found->second;
        if (m_full)
            return nullptr;
        UiGlyphBitmap bitmap;
        Entry entry;
        if (!font.GlyphSdf(glyph, bitmap) || bitmap.width == 0 || bitmap.height == 0)
            return &m_entries.emplace(key, entry).first->second;   // (nothing to draw)
        const uint32_t w = uint32_t(bitmap.width), h = uint32_t(bitmap.height);
        if (w + 2 > kSize || h + 2 > kSize)
            return &m_entries.emplace(key, entry).first->second;
        // On this shelf, else the next; one pixel between letters so they don't bleed into each other.
        if (m_shelfX + w + 1 > kSize)
        {
            m_shelfX = 0;
            m_shelfY += m_shelfHeight + 1;
            m_shelfHeight = 0;
        }
        if (m_shelfY + h + 1 > kSize)
        {
            m_full = true;
            return nullptr;
        }
        for (uint32_t y = 0; y < h; ++y)
            std::copy_n(bitmap.pixels.data() + size_t(y) * w, w, m_pixels.data() + size_t(m_shelfY + y) * kSize + m_shelfX);
        entry.u0 = float(m_shelfX) / float(kSize);
        entry.v0 = float(m_shelfY) / float(kSize);
        entry.u1 = float(m_shelfX + w) / float(kSize);
        entry.v1 = float(m_shelfY + h) / float(kSize);
        entry.width = int(w);
        entry.height = int(h);
        entry.left = bitmap.left;
        entry.top = bitmap.top;
        entry.empty = false;
        m_shelfX += w + 1;
        m_shelfHeight = std::max(m_shelfHeight, h);
        m_dirty = true;
        return &m_entries.emplace(key, entry).first->second;
    }

    void UiFontAtlas::BeginFrame()
    {
        if (!m_full)
            return;
        m_entries.clear();
        std::fill(m_pixels.begin(), m_pixels.end(), uint8_t(0));
        m_shelfX = m_shelfY = m_shelfHeight = 0;
        m_full = false;
        m_dirty = true;
        ++m_resets;
    }

    const UiFont* UiFonts::Get(const std::string& key, uint32_t& id)
    {
        if (const auto found = m_fonts.find(key); found != m_fonts.end())
        {
            if (found->second.font)
            {
                id = found->second.id;
                return found->second.font.get();
            }
            return key.empty() ? nullptr : Get(std::string(), id);
        }
        Loaded loaded;
        std::vector<uint8_t> bytes;
        std::string error;
        if (m_read && m_read(key, bytes))
            loaded.font = UiFont::Load(std::move(bytes), error);
        else
            error = "couldn't read the file";
        if (loaded.font)
            loaded.id = m_nextId++;
        m_fonts[key] = loaded;   // (one that can't be read stays, empty, so it isn't read again)
        if (!loaded.font)
        {
            m_failures.push_back(key + ": " + error);
            return key.empty() ? nullptr : Get(std::string(), id);
        }
        id = loaded.id;
        return loaded.font.get();
    }
}

namespace ray
{
    const UiFonts::Laid& UiFonts::Layout(uint32_t fontId, const UiFont& font, const std::string& text, float size, float lineSpacing,
        float maxWidth, bool plain)
    {
        std::string key(sizeof(uint32_t) + 3 * sizeof(float) + 1, plain ? 'p' : 'm');
        std::memcpy(key.data(), &fontId, sizeof(uint32_t));
        std::memcpy(key.data() + 4, &size, sizeof(float));
        std::memcpy(key.data() + 8, &lineSpacing, sizeof(float));
        std::memcpy(key.data() + 12, &maxWidth, sizeof(float));
        key += text;
        auto [it, added] = m_layouts.try_emplace(std::move(key));
        Laid& laid = it->second;
        if (added)
        {
            if (plain)
            {
                laid.marked.plain = text;
                laid.marked.styles = { UiTextStyle() };
                laid.marked.runs = { UiTextRun{ 0, uint32_t(text.size()), 0 } };
            }
            else
                laid.marked = ParseUiTextMarks(text);
            laid.layout = font.Layout(laid.marked, size, lineSpacing, maxWidth);
            ++m_layoutsMade;
        }
        laid.used = m_frame;
        return laid;
    }

    void UiFonts::BeginFrame()
    {
        m_atlas.BeginFrame();
        ++m_frame;
        // (Looked over now and then: a few hundred frames unused, let go.)
        constexpr uint64_t kKept = 240;
        if (m_frame % 60 == 0)
            for (auto it = m_layouts.begin(); it != m_layouts.end();)
                it = m_frame - it->second.used > kKept ? m_layouts.erase(it) : std::next(it);
    }
}
