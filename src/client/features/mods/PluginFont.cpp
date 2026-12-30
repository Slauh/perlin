#include "client/features/mods/PluginFont.hpp"

#include "client/systems/text/McFont.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>

namespace perlin::mods {
    struct PluginFont::Impl {
        std::vector<uint8_t> bytes;
        stbtt_fontinfo info{};
        float scale = 0;
    };

    PluginFont::PluginFont() = default;
    PluginFont::~PluginFont() = default;

    std::shared_ptr<PluginFont> PluginFont::Load(std::vector<uint8_t> bytes, float size) {
        if (bytes.size() < 12)
            return nullptr;
        std::shared_ptr<PluginFont> font(new PluginFont);
        font->impl = std::make_unique<Impl>();
        auto& impl = *font->impl;
        impl.bytes = std::move(bytes);
        const int offset = stbtt_GetFontOffsetForIndex(impl.bytes.data(), 0);
        if (offset < 0 || !stbtt_InitFont(&impl.info, impl.bytes.data(), offset))
            return nullptr;
        // Drawn larger than the size, so that it stays sharp at a GUI scale of four.
        const float pixels = std::clamp(size * 4.0f, 16.0f, 96.0f);
        impl.scale = stbtt_ScaleForMappingEmToPixels(&impl.info, pixels);
        int up = 0, down = 0, gap = 0;
        stbtt_GetFontVMetrics(&impl.info, &up, &down, &gap);
        font->size = size;
        font->perPixel = size / pixels;
        font->ascent = static_cast<float>(up) * impl.scale * font->perPixel;
        font->lineHeight = static_cast<float>(up - down + gap) * impl.scale * font->perPixel;
        if (!std::isfinite(font->lineHeight) || font->lineHeight <= 0)
            return nullptr;
        return font;
    }

    const PluginFont::Glyph& PluginFont::Get(uint32_t codepoint) {
        if (const auto found = glyphs.find(codepoint); found != glyphs.end())
            return found->second;
        Glyph& glyph = glyphs[codepoint];
        auto& info = impl->info;
        const int index = stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint));
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
        glyph.advance = static_cast<float>(advance) * impl->scale * perPixel;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBox(&info, index, impl->scale, impl->scale, &x0, &y0, &x1, &y1);
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0 || w >= kPageSide - 1 || h >= kPageSide - 1)
            return glyph;
        if (penX + w + 1 > kPageSide) {
            penX = 0;
            penY += rowHeight + 1;
            rowHeight = 0;
        }
        if (pages.empty() || penY + h + 1 > kPageSide) {
            if (pages.size() >= kMaxPages)
                return glyph;
            // White everywhere, so that filtering at the edge keeps the colour of the text.
            auto& page = pages.emplace_back();
            page.rgba.assign(static_cast<size_t>(kPageSide) * kPageSide * 4, 255);
            for (size_t i = 3; i < page.rgba.size(); i += 4)
                page.rgba[i] = 0;
            penX = penY = rowHeight = 0;
        }
        std::vector<uint8_t> coverage(static_cast<size_t>(w) * static_cast<size_t>(h));
        stbtt_MakeGlyphBitmap(&info, coverage.data(), w, h, w, impl->scale, impl->scale, index);
        auto& page = pages.back();
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                page.rgba[(static_cast<size_t>(penY + y) * kPageSide + static_cast<size_t>(penX + x)) * 4 +
                          3] =
                    coverage[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        ++page.version;
        constexpr float side = kPageSide;
        glyph.u0 = static_cast<float>(penX) / side;
        glyph.v0 = static_cast<float>(penY) / side;
        glyph.u1 = static_cast<float>(penX + w) / side;
        glyph.v1 = static_cast<float>(penY + h) / side;
        glyph.width = static_cast<float>(w) * perPixel;
        glyph.height = static_cast<float>(h) * perPixel;
        glyph.left = static_cast<float>(x0) * perPixel;
        glyph.top = ascent + static_cast<float>(y0) * perPixel;
        glyph.page = static_cast<int>(pages.size()) - 1;
        penX += w + 1;
        rowHeight = std::max(rowHeight, h);
        return glyph;
    }

    float PluginFont::Width(std::string_view text) {
        float widest = 0, width = 0;
        size_t at = 0;
        uint32_t codepoint = 0;
        while (ui::McFont::Next(text, at, codepoint)) {
            if (codepoint == '\n')
                width = 0;
            else
                width += Get(codepoint).advance;
            widest = std::max(widest, width);
        }
        return widest;
    }
}
