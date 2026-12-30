#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::mods {
    // A TrueType or OpenType file of a plugin. Lengths are in the unit of its size.
    class PluginFont {
    public:
        struct Glyph {
            float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
            float width = 0, height = 0;
            float left = 0, top = 0; // from the pen and from the top of the line
            float advance = 0;
            int page = -1; // none for a blank one
        };
        struct Page {
            std::vector<uint8_t> rgba;
            uint32_t version = 0;
        };
        static constexpr int kPageSide = 1024;
        static constexpr size_t kMaxPages = 4;

        // Null when the bytes are not a font.
        static std::shared_ptr<PluginFont> Load(std::vector<uint8_t> bytes, float size);
        ~PluginFont();

        const Glyph& Get(uint32_t codepoint);
        // Without format codes. The widest line counts.
        float Width(std::string_view text);
        float LineHeight() const {
            return lineHeight;
        }
        const std::vector<Page>& Pages() const {
            return pages;
        }

    private:
        PluginFont();
        struct Impl;
        std::unique_ptr<Impl> impl;
        float size = 0, lineHeight = 0, ascent = 0, perPixel = 0;
        std::map<uint32_t, Glyph> glyphs;
        std::vector<Page> pages;
        int penX = 0, penY = 0, rowHeight = 0;
    };
}
