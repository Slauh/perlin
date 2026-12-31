#include "client/ui/ReplayKit.hpp"
#include "util/TextMetrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace perlin::ui::studio {
    namespace {
        constexpr float kIconSide = 12.0f, kGlyphHeight = 8.0f;

        // Pictures take their tint as three fractions.
        std::string TintOf(const char* color) {
            const unsigned rgb = static_cast<unsigned>(std::strtoul(color + 1, nullptr, 16));
            char text[40];
            std::snprintf(text, sizeof text, "%.3f %.3f %.3f", static_cast<double>(rgb >> 16 & 255u) / 255.0,
                          static_cast<double>(rgb >> 8 & 255u) / 255.0,
                          static_cast<double>(rgb & 255u) / 255.0);
            return text;
        }
    }

    void Fill(SceneBuilder& d, float x, float y, float w, float h, const std::string& color, int z) {
        if (w > 0 && h > 0)
            kit::Rect(d, x, y, w, h, color, std::to_string(z));
    }

    void Panel(SceneBuilder& d, float x, float y, float w, float h, int z, bool seeThrough) {
        const std::string alpha = seeThrough ? "ee" : "ff";
        Fill(d, x, y, w, h, kEdgeColor + alpha, z);
        Fill(d, x + 1, y + 1, w - 2, h - 2, kLineColor + alpha, z);
        Fill(d, x + 2, y + 2, w - 4, h - 4, kPanelColor + alpha, z);
    }

    void Text(SceneBuilder& d, float x, float y, float w, const std::string& text, const char* color,
              const char* align, int z) {
        if (w > 1 && !text.empty())
            kit::Label(d, x, y, w, std::string("txt studio_text ") + align, kit::Plain(text, color),
                       std::to_string(z));
    }

    void Icon(SceneBuilder& d, float x, float y, const char* picture, const char* color, int z) {
        kit::Image(d, x, y, kIconSide, kIconSide, picture, std::to_string(z)).tint = TintOf(color);
    }

    SceneNode& Button(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
                      const std::string& label, const ButtonLook& look) {
        SceneNode& node = kit::Button(d, id, x, y, w, kit::Plain(look.icon ? "" : label), look.off);
        node.h = h;
        node.z = std::to_string(look.z);
        if (look.on)
            node.cls += " on";
        if (look.primary)
            node.cls += " primary";
        if (look.icon) {
            constexpr float gap = 2;
            const float textWidth = static_cast<float>(text::DefaultTextWidth(label));
            const float all = kIconSide + (label.empty() ? 0 : gap + textWidth);
            const float left = std::floor((w - all) / 2);
            const char* color = look.off ? "#6d7078" : look.on ? kLightGreen : kTextColor;
            SceneBuilder inside(node.children);
            Icon(inside, left, std::floor((h - kIconSide) / 2), look.icon, color, 3);
            if (!label.empty())
                Text(inside, left + kIconSide + gap, std::floor((h - kGlyphHeight) / 2), textWidth + 4, label,
                     color, "left", 3);
        }
        return node;
    }

    float ChoiceWidth(std::span<const Segment> segments) {
        float w = 1;
        for (const Segment& segment : segments)
            w += segment.w - 1;
        return w;
    }

    float Choice(SceneBuilder& d, const std::string& id, float x, float y, float h,
                 std::span<const Segment> segments, int chosen, int z) {
        for (size_t i = 0; i < segments.size(); ++i) {
            const int index = static_cast<int>(i);
            Button(d, id + ":" + std::to_string(index), x, y, segments[i].w, h, segments[i].label,
                   {.on = index == chosen, .z = z});
            x += segments[i].w - 1; // neighbours share their border
        }
        return x + 1;
    }

    void Checkbox(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                  bool on, int z) {
        constexpr float side = 12;
        Button(d, id, x, y, side, side, "", {.primary = on, .z = z});
        if (on)
            Icon(d, x, y - 1, icon::kCheck, kTextColor, z + 1);
        Text(d, x + side + 5, y + 2, w - side - 5, label, kTextColor, "left", z);
        kit::Box(d, x + side, y, w - side, side, "", id, std::to_string(z));
    }

    void Field(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
               const std::string& value, bool open, int z) {
        Button(d, id, x, y, w, h, "", {.on = open, .z = z});
        Text(d, x + 3, y + std::floor((h - kGlyphHeight) / 2), w - 15, Fit(value, w - 16),
             open ? kLightGreen : kTextColor, "center", z + 1);
        Icon(d, x + w - 14, y + std::floor((h - kIconSide) / 2), icon::kDown, kDimColor, z + 1);
    }

    void Slider(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                const std::string& value, float fraction, int z) {
        const float valueWidth = static_cast<float>(text::DefaultTextWidth(value)) + 2;
        const float filled = std::round(w * std::clamp(fraction, 0.0f, 1.0f));
        Text(d, x, y + 4, w - valueWidth - 3, label, kDimColor, "left", z);
        Text(d, x + w - valueWidth, y + 4, valueWidth, value, kTextColor, "right", z);
        Fill(d, x, y + 16, w, 3, kEdgeColor, z);
        Fill(d, x, y + 16, filled, 3, kGreen, z + 1);
        const float knob = std::clamp(x + filled - 2, x, x + w - 5);
        Fill(d, knob, y + 13, 5, 9, kEdgeColor, z + 2);
        Fill(d, knob + 1, y + 14, 3, 7, kTextColor, z + 3);
        kit::Box(d, x, y + 11, w, 13, "", id, std::to_string(z + 4));
    }

    std::string Fit(const std::string& text, float width) {
        const auto fits = [&](const std::string& part) {
            return static_cast<float>(text::DefaultTextWidth(part)) <= width;
        };
        if (fits(text))
            return text;
        std::string cut = text;
        while (!cut.empty() && !fits(cut + "...")) {
            while (cut.size() > 1 && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80)
                cut.pop_back();
            cut.pop_back();
        }
        return cut + "...";
    }

    int ChosenOf(const std::string& pressed, const std::string& id) {
        if (pressed.size() != id.size() + 2 || !pressed.starts_with(id) || pressed[id.size()] != ':')
            return -1;
        const int index = pressed.back() - '0';
        return index >= 0 && index <= 9 ? index : -1;
    }
}
