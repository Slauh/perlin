#include "client/features/mods/PluginFont.hpp"

#include "client/systems/text/McFont.hpp"
#include "client/systems/text/TrueTypeFile.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::mods {
    struct PluginFont::Impl {
        text::TrueTypeFile file;
        float scale = 0;
    };

    PluginFont::PluginFont() = default;
    PluginFont::~PluginFont() = default;

    std::shared_ptr<PluginFont> PluginFont::Load(std::vector<uint8_t> bytes, float size) {
        auto file = text::TrueTypeFile::Read(std::move(bytes));
        if (!file)
            return nullptr;
        std::shared_ptr<PluginFont> font(new PluginFont);
        font->impl = std::make_unique<Impl>(std::move(*file));
        auto& impl = *font->impl;
        // Drawn larger than the size, so that it stays sharp at a GUI scale of four.
        const float pixels = std::clamp(size * 4.0f, 16.0f, 96.0f);
        impl.scale = pixels / static_cast<float>(impl.file.unitsPerEm);
        const int up = impl.file.ascent, down = impl.file.descent, gap = impl.file.lineGap;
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
        const int index = impl->file.Glyph(codepoint);
        glyph.advance = static_cast<float>(impl->file.Advance(index)) * impl->scale * perPixel;
        const auto drawn = impl->file.Draw(index, impl->scale, kPageSide - 2);
        const int w = drawn.width, h = drawn.height;
        if (w <= 0 || h <= 0)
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
        auto& page = pages.back();
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                page.rgba[(static_cast<size_t>(penY + y) * kPageSide + static_cast<size_t>(penX + x)) * 4 +
                          3] =
                    drawn.coverage[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        ++page.version;
        constexpr float side = kPageSide;
        glyph.u0 = static_cast<float>(penX) / side;
        glyph.v0 = static_cast<float>(penY) / side;
        glyph.u1 = static_cast<float>(penX + w) / side;
        glyph.v1 = static_cast<float>(penY + h) / side;
        glyph.width = static_cast<float>(w) * perPixel;
        glyph.height = static_cast<float>(h) * perPixel;
        glyph.left = static_cast<float>(drawn.left) * perPixel;
        glyph.top = ascent + static_cast<float>(drawn.top) * perPixel;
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
