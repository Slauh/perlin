#include "client/systems/text/TrueTypeFile.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace perlin::text {
    namespace {
        constexpr int kDeepest = 6;     // glyphs made of glyphs
        constexpr int kMostParts = 256; // of one glyph, at all depths
        constexpr size_t kMostPoints = 1u << 16;

        constexpr uint32_t tag(const char (&name)[5]) {
            return static_cast<uint32_t>(static_cast<uint8_t>(name[0])) << 24 |
                   static_cast<uint32_t>(static_cast<uint8_t>(name[1])) << 16 |
                   static_cast<uint32_t>(static_cast<uint8_t>(name[2])) << 8 | static_cast<uint8_t>(name[3]);
        }

        short unit(float value) {
            constexpr float edge = 32767;
            return static_cast<short>(std::lround(std::clamp(value, -edge, edge)));
        }
    }

    uint32_t TrueTypeFile::Number(const Table& table, uint64_t at, int bytes) const {
        const auto size = static_cast<uint64_t>(bytes);
        if (at > table.length || table.length - at < size)
            return 0;
        uint32_t value = 0;
        for (uint64_t i = 0; i < size; ++i)
            value = value << 8 | data[static_cast<size_t>(table.offset + at + i)];
        return value;
    }

    int TrueTypeFile::Signed(const Table& table, uint64_t at) const {
        return static_cast<int16_t>(Number(table, at, 2));
    }

    std::optional<TrueTypeFile> TrueTypeFile::Read(std::vector<uint8_t> bytes) {
        TrueTypeFile file;
        file.data = std::move(bytes);
        const Table all{0, file.data.size()};
        uint64_t start = 0;
        if (file.Number(all, 0, 4) == tag("ttcf"))
            start = file.Number(all, 12, 4); // the first font of a collection
        const uint32_t kind = file.Number(all, start, 4);
        if (kind != 0x00010000 && kind != tag("true"))
            return std::nullopt;

        Table head, hhea, maxp;
        const std::pair<uint32_t, Table*> wanted[] = {{tag("head"), &head},      {tag("hhea"), &hhea},
                                                      {tag("maxp"), &maxp},      {tag("cmap"), &file.cmap},
                                                      {tag("glyf"), &file.glyf}, {tag("loca"), &file.loca},
                                                      {tag("hmtx"), &file.hmtx}};
        const uint32_t count = file.Number(all, start + 4, 2);
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t entry = start + 12 + uint64_t{16} * i;
            const uint32_t name = file.Number(all, entry, 4);
            const uint64_t offset = file.Number(all, entry + 8, 4);
            if (offset >= all.length)
                continue;
            for (const auto& [known, table] : wanted)
                if (known == name && table->length == 0)
                    *table = {offset,
                              std::min<uint64_t>(file.Number(all, entry + 12, 4), all.length - offset)};
        }
        for (const auto& [name, table] : wanted)
            if (table->length == 0)
                return std::nullopt;

        file.unitsPerEm = static_cast<int>(file.Number(head, 18, 2));
        file.longOffsets = file.Number(head, 50, 2) != 0;
        file.ascent = file.Signed(hhea, 4);
        file.descent = file.Signed(hhea, 6);
        file.lineGap = file.Signed(hhea, 8);
        file.advances = static_cast<int>(file.Number(hhea, 34, 2));
        file.glyphs = static_cast<int>(file.Number(maxp, 4, 2));
        if (file.unitsPerEm <= 0 || file.advances <= 0 || file.glyphs <= 0)
            return std::nullopt;
        return file;
    }

    int TrueTypeFile::Glyph(uint32_t codepoint) const {
        // The table with the most characters wins.
        const auto worth = [](uint32_t platform, uint32_t encoding) {
            if (platform == 3)
                return encoding == 10 ? 4 : encoding == 1 ? 2 : 0;
            return platform == 0 ? (encoding >= 4 && encoding != 5 ? 3 : 1) : 0;
        };
        Table map;
        int best = 0;
        const uint32_t count = Number(cmap, 2, 2);
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t entry = 4 + uint64_t{8} * i;
            const uint64_t offset = Number(cmap, entry + 4, 4);
            const int value = worth(Number(cmap, entry, 2), Number(cmap, entry + 2, 2));
            if (value > best && offset < cmap.length) {
                best = value;
                map = {cmap.offset + offset, cmap.length - offset};
            }
        }
        if (!best)
            return 0;

        const auto known = [this](uint32_t glyph) {
            return glyph < static_cast<uint32_t>(glyphs) ? static_cast<int>(glyph) : 0;
        };
        switch (Number(map, 0, 2)) {
        case 0:
            return codepoint < 256 ? known(Number(map, 6 + codepoint, 1)) : 0;
        case 4: {
            if (codepoint > 0xFFFF)
                return 0;
            const uint32_t segments = Number(map, 6, 2) / 2;
            uint32_t low = 0, high = segments;
            while (low < high) {
                const uint32_t middle = (low + high) / 2;
                if (Number(map, 14 + uint64_t{2} * middle, 2) < codepoint)
                    low = middle + 1;
                else
                    high = middle;
            }
            if (low == segments)
                return 0;
            const uint64_t starts = 16 + uint64_t{2} * segments;
            const uint64_t deltas = starts + uint64_t{2} * segments, ranges = deltas + uint64_t{2} * segments;
            const uint32_t first = Number(map, starts + uint64_t{2} * low, 2);
            const uint32_t delta = Number(map, deltas + uint64_t{2} * low, 2);
            const uint64_t range = ranges + uint64_t{2} * low;
            const uint32_t offset = Number(map, range, 2);
            if (codepoint < first)
                return 0;
            if (offset == 0)
                return known((codepoint + delta) & 0xFFFF);
            const uint32_t glyph = Number(map, range + offset + uint64_t{2} * (codepoint - first), 2);
            return glyph ? known((glyph + delta) & 0xFFFF) : 0;
        }
        case 6: {
            const uint32_t first = Number(map, 6, 2), length = Number(map, 8, 2);
            return codepoint >= first && codepoint - first < length
                       ? known(Number(map, 10 + uint64_t{2} * (codepoint - first), 2))
                       : 0;
        }
        case 12:
        case 13: {
            uint32_t low = 0, high = Number(map, 12, 4);
            while (low < high) {
                const uint32_t middle = low + (high - low) / 2;
                const uint64_t group = 16 + uint64_t{12} * middle;
                const uint32_t first = Number(map, group, 4), last = Number(map, group + 4, 4);
                if (codepoint < first)
                    high = middle;
                else if (codepoint > last)
                    low = middle + 1;
                else
                    return known(Number(map, group + 8, 4) +
                                 (Number(map, 0, 2) == 12 ? codepoint - first : 0));
            }
            return 0;
        }
        default:
            return 0;
        }
    }

    int TrueTypeFile::Advance(int glyph) const {
        return static_cast<int>(
            Number(hmtx, uint64_t{4} * static_cast<uint64_t>(std::clamp(glyph, 0, advances - 1)), 2));
    }

    TrueTypeFile::Table TrueTypeFile::Glyf(int glyph) const {
        if (glyph < 0 || glyph >= glyphs)
            return {};
        const auto offset = [this](uint64_t index) {
            return longOffsets ? uint64_t{Number(loca, index * 4, 4)}
                               : uint64_t{Number(loca, index * 2, 2)} * 2;
        };
        const uint64_t from = offset(static_cast<uint64_t>(glyph));
        const uint64_t to = std::min(offset(static_cast<uint64_t>(glyph) + 1), glyf.length);
        return from < to ? Table{glyf.offset + from, to - from} : Table{};
    }

    void TrueTypeFile::Contours(const Table& source, int count, std::vector<Point>& out) const {
        const auto ends = static_cast<uint64_t>(count) * 2;
        const size_t points = size_t{Number(source, 10 + ends - 2, 2)} + 1;
        if (out.size() + points > kMostPoints)
            return;
        uint64_t at = 10 + ends + 2 + Number(source, 10 + ends, 2);
        std::vector<uint8_t> flags;
        flags.reserve(points);
        while (flags.size() < points) {
            if (at >= source.length)
                return;
            const auto flag = static_cast<uint8_t>(Number(source, at++, 1));
            const uint32_t repeats = flag & 8 ? Number(source, at++, 1) : 0;
            flags.insert(flags.end(), std::min<size_t>(size_t{repeats} + 1, points - flags.size()), flag);
        }
        const size_t first = out.size();
        out.resize(first + points);
        const auto axis = [&](float Point::* place, uint8_t isByte, uint8_t sameOrPositive) {
            int value = 0;
            for (size_t i = 0; i < points; ++i) {
                if (flags[i] & isByte) {
                    const int step = static_cast<int>(Number(source, at++, 1));
                    value += flags[i] & sameOrPositive ? step : -step;
                } else if (!(flags[i] & sameOrPositive)) {
                    value += Signed(source, at);
                    at += 2;
                }
                out[first + i].*place = static_cast<float>(value);
            }
        };
        axis(&Point::x, 2, 16);
        axis(&Point::y, 4, 32);
        for (size_t i = 0; i < points; ++i)
            out[first + i].on = flags[i] & 1;
        for (int i = 0; i < count; ++i)
            if (const size_t end = Number(source, 10 + static_cast<uint64_t>(i) * 2, 2); end < points)
                out[first + end].last = true;
        out.back().last = true;
    }

    void TrueTypeFile::Outline(int glyph, int depth, int& budget, std::vector<Point>& out) const {
        const Table source = Glyf(glyph);
        if (source.length < 10 || depth > kDeepest || --budget < 0)
            return;
        if (const int contours = Signed(source, 0); contours >= 0) {
            if (contours > 0)
                Contours(source, contours, out);
            return;
        }
        enum : uint32_t { words = 1, offsets = 2, scaled = 8, more = 32, twoScales = 64, matrix = 128 };
        const auto fraction = [&](uint64_t at) {
            return static_cast<float>(Signed(source, at)) / 16384.0f;
        };
        uint64_t at = 10;
        uint32_t flags = more;
        while (flags & more) {
            if (at >= source.length)
                return;
            flags = Number(source, at, 2);
            const auto part = static_cast<int>(Number(source, at + 2, 2));
            at += 4;
            float dx = 0, dy = 0;
            if (flags & offsets) {
                dx = static_cast<float>(flags & words ? Signed(source, at)
                                                      : static_cast<int8_t>(Number(source, at, 1)));
                dy = static_cast<float>(flags & words ? Signed(source, at + 2)
                                                      : static_cast<int8_t>(Number(source, at + 1, 1)));
            }
            at += flags & words ? 4 : 2;
            float xx = 1, xy = 0, yx = 0, yy = 1;
            if (flags & scaled) {
                xx = yy = fraction(at);
                at += 2;
            } else if (flags & twoScales) {
                xx = fraction(at);
                yy = fraction(at + 2);
                at += 4;
            } else if (flags & matrix) {
                xx = fraction(at);
                xy = fraction(at + 2);
                yx = fraction(at + 4);
                yy = fraction(at + 6);
                at += 8;
            }
            const size_t first = out.size();
            Outline(part, depth + 1, budget, out);
            for (size_t i = first; i < out.size(); ++i) {
                const auto [x, y, on, last] = out[i];
                out[i] = {xx * x + yx * y + dx, xy * x + yy * y + dy, on, last};
            }
            if (budget < 0)
                return;
        }
    }

    TrueTypeFile::Bitmap TrueTypeFile::Draw(int glyph, float scale, int limit) const {
        std::vector<Point> points;
        int budget = kMostParts;
        Outline(glyph, 0, budget, points);
        if (points.empty() || !std::isfinite(scale) || scale <= 0)
            return {};

        std::vector<stbtt_vertex> shape;
        shape.reserve(points.size() * 2);
        int lowX = std::numeric_limits<int>::max(), lowY = lowX, highX = std::numeric_limits<int>::min(),
            highY = highX;
        const auto add = [&](uint8_t type, const Point& to, const Point& control) {
            stbtt_vertex v{};
            v.type = type;
            v.x = unit(to.x);
            v.y = unit(to.y);
            v.cx = unit(control.x);
            v.cy = unit(control.y);
            lowX = std::min({lowX, int{v.x}, int{v.cx}});
            highX = std::max({highX, int{v.x}, int{v.cx}});
            lowY = std::min({lowY, int{v.y}, int{v.cy}});
            highY = std::max({highY, int{v.y}, int{v.cy}});
            shape.push_back(v);
        };
        const auto between = [](const Point& a, const Point& b) {
            return Point{(a.x + b.x) / 2, (a.y + b.y) / 2, true};
        };
        for (size_t first = 0; first < points.size();) {
            size_t end = first;
            while (!points[end].last)
                ++end; // the last point of every glyph ends a contour
            const size_t length = end - first + 1;
            // A contour may begin between two curves.
            const bool onCurve = points[first].on;
            const Point begin = onCurve          ? points[first]
                                : points[end].on ? points[end]
                                                 : between(points[first], points[end]);
            add(STBTT_vmove, begin, begin);
            std::optional<Point> control;
            for (size_t i = onCurve ? 1 : 0; i < length; ++i) {
                const Point& point = points[first + i];
                if (point.on) {
                    add(control ? STBTT_vcurve : STBTT_vline, point, control.value_or(point));
                    control.reset();
                } else {
                    if (control)
                        add(STBTT_vcurve, between(*control, point), *control);
                    control = point;
                }
            }
            add(control ? STBTT_vcurve : STBTT_vline, begin, control.value_or(begin));
            first = end + 1;
        }

        Bitmap out;
        out.left = static_cast<int>(std::floor(static_cast<float>(lowX) * scale));
        out.top = static_cast<int>(std::floor(static_cast<float>(-highY) * scale));
        const int width = static_cast<int>(std::ceil(static_cast<float>(highX) * scale)) - out.left;
        const int height = static_cast<int>(std::ceil(static_cast<float>(-lowY) * scale)) - out.top;
        if (width <= 0 || height <= 0 || width > limit || height > limit)
            return {};
        out.width = width;
        out.height = height;
        out.coverage.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
        stbtt__bitmap target{width, height, width, out.coverage.data()};
        stbtt_Rasterize(&target, 0.35f, shape.data(), static_cast<int>(shape.size()), scale, scale, 0, 0,
                        out.left, out.top, 1, nullptr);
        return out;
    }
}
