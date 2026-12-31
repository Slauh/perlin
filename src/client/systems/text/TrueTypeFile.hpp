#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace perlin::text {
    // Reads TrueType files of mods and servers. The font library trusts every offset in a file, so a
    // broken one would read and write memory of the game. Here nothing outside of the file is read: a
    // missing value counts as zero.
    class TrueTypeFile {
    public:
        struct Bitmap {
            std::vector<uint8_t> coverage;
            int left = 0, top = 0; // from the pen on the baseline, y down
            int width = 0, height = 0;
        };

        // Empty for files without TrueType outlines, such as OpenType files with PostScript outlines.
        static std::optional<TrueTypeFile> Read(std::vector<uint8_t> bytes);

        // 0 when the font does not have the character.
        int Glyph(uint32_t codepoint) const;
        int Advance(int glyph) const;
        // Empty for a blank glyph and for one with a side of more pixels than the limit.
        Bitmap Draw(int glyph, float scale, int limit) const;

        int unitsPerEm = 0;
        int ascent = 0, descent = 0, lineGap = 0;

    private:
        struct Table {
            uint64_t offset = 0, length = 0;
        };
        struct Point {
            float x = 0, y = 0;
            bool on = false, last = false; // of its contour
        };

        uint32_t Number(const Table& table, uint64_t at, int bytes) const;
        int Signed(const Table& table, uint64_t at) const;
        Table Glyf(int glyph) const;
        void Outline(int glyph, int depth, int& budget, std::vector<Point>& out) const;
        void Contours(const Table& data, int count, std::vector<Point>& out) const;

        std::vector<uint8_t> data;
        Table cmap, glyf, loca, hmtx;
        int glyphs = 0, advances = 0;
        bool longOffsets = false;
    };
}
