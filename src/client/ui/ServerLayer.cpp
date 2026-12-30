#include "client/ui/ServerLayer.hpp"

#include "client/systems/text/FormatCodes.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/ui/SceneKit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>

namespace perlin::ui {
    namespace {
        // FontRenderer.getStringWidth: section codes take no space, bold adds 1 to each glyph,
        // and a colour code or reset ends bold.
        int VanillaWidth(std::string_view text) {
            const McFont& font = McFont::Instance();
            bool bold = false, code = false;
            float width = 0;
            size_t i = 0;
            uint32_t cp = 0;
            while (i < text.size() && McFont::Next(text, i, cp)) {
                if (code) {
                    code = false;
                    const uint32_t c = cp >= 'A' && cp <= 'Z' ? cp + 32 : cp;
                    if (c == 'l')
                        bold = true;
                    else if (c == 'r' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))
                        bold = false;
                    continue;
                }
                if (cp == 0xA7) {
                    code = true;
                    continue;
                }
                const float adv = font.Advance(cp);
                width += adv + (bold && adv > 0 ? 1.0f : 0.0f);
            }
            return static_cast<int>(width);
        }

        void Text(SceneBuilder& out, const std::string& t, float x, float y, float w, const char* cls,
                  const char* color = "#ffffff") {
            kit::Label(out, x, y, w, std::string("t ") + cls, kit::Formatted(t, color), "3");
        }
    }

    SceneDoc BuildServerLayer(const ServerLayerData& data, int guiW, int guiH) {
        SceneDoc doc;
        doc.scene.theme = Theme::Server;
        SceneBuilder out(doc.scene.nodes);
        float y = 12.0f;
        constexpr const char* colors[] = {"pink", "blue", "red", "green", "yellow", "purple", "white"};
        constexpr const char* overlays[] = {"", "notched_6", "notched_10", "notched_12", "notched_20"};
        for (const auto& bar : data.bars) {
            if (y + 5 > guiH)
                break;
            const float x = static_cast<float>(guiW / 2 - 91);
            const bool java = data.style == HudStyle::Java;
            const int color = !java && bar.color == 7 ? 0 : std::clamp(bar.color, 0, 6);
            const int filled = std::clamp(static_cast<int>(std::clamp(bar.progress, 0.f, 1.f) *
                                                           (java ? 183.f : 182.f)), 0, 182);
            const auto draw = [&](const char* kind, bool progress, const char* layer) {
                if (progress && !filled)
                    return;
                auto& sprite = kit::Image(out, x, y, 182, 5, std::string("textures/ui/boss_bar_") + kind +
                                          (progress ? "_progress" : "_background"), layer);
                if (progress && filled < 182)
                    sprite.clipDirection = "left " + std::to_string(filled / 182.f);
            };
            const bool notches = bar.overlay > 0 && bar.overlay <= 4;
            draw(colors[color], false, "1");
            if (notches)
                draw(overlays[bar.overlay], false, "2");
            draw(colors[color], true, "3");
            if (notches)
                draw(overlays[bar.overlay], true, "4");
            const int textW = VanillaWidth(bar.title);
            kit::Label(out, static_cast<float>(guiW / 2 - textW / 2), y - 10, static_cast<float>(textW + 2),
                       "t s", kit::Formatted(bar.title, "#ffffff"), "5");
            y += 19.0f;
        }
        if (data.scoreboard) {
            const McFont& font = McFont::Instance();
            float width = font.Width(StripFormatCodes(data.scoreboardTitle));
            for (const auto& row : data.rows)
                width = std::max(width, font.Width(StripFormatCodes(row.first)) + 10.0f +
                                            font.Width(std::to_string(row.second)));
            width += 6.0f;
            const float height = static_cast<float>((data.rows.size() + 1) * 9 + 2);
            const float x = static_cast<float>(guiW) - width - 2.0f;

            const float top = 4.0f;
            kit::Rect(out, x, top, width, height, "#00000066", "1");
            kit::Rect(out, x, top, width, 10, "#00000040", "1");
            Text(out, data.scoreboardTitle, x, top + 1, width, "c");
            float ry = top + 11.0f;
            for (const auto& row : data.rows) {
                Text(out, row.first, x + 3, ry, width - 6, "");
                Text(out, std::to_string(row.second), x + 3, ry, width - 6, "r", "#ff5555");
                ry += 9.0f;
            }
        }
        if (data.toast) {
            const McFont& font = McFont::Instance();
            const float w = std::max(font.Width(StripFormatCodes(data.toastTitle)),
                                     font.Width(StripFormatCodes(data.toastMessage))) +
                            16.0f;
            const float x = (static_cast<float>(guiW) - w) / 2.0f;
            kit::Rect(out, x, 4, w, 26, "#101010e6", "1");
            kit::Rect(out, x, 4, w, 1, "#ffffff80", "2");
            Text(out, data.toastTitle, x, 8, w, "c", "#ffff55");
            Text(out, data.toastMessage, x, 19, w, "c");
        }
        return doc;
    }

    std::string ServerLayerSignature(const ServerLayerData& data, int guiW, int guiH) {
        std::string s =
            std::to_string(guiW) + "x" + std::to_string(guiH) + (data.style == HudStyle::Java ? "|j|" : "|");
        for (const auto& b : data.bars)
            s += b.title + "," + std::to_string(static_cast<int>(b.progress * (data.style == HudStyle::Java ? 183.0f : 182.0f))) + "," +
                 std::to_string(b.color) + "," + std::to_string(b.overlay) + ";";
        if (data.scoreboard) {
            s += "|sb:" + data.scoreboardTitle;
            for (const auto& r : data.rows)
                s += "," + r.first + "=" + std::to_string(r.second);
        }
        if (data.toast)
            s += "|toast:" + data.toastTitle + data.toastMessage;
        return s;
    }
}
