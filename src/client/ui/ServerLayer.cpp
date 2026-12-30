#include "client/ui/ServerLayer.hpp"

#include "client/systems/text/FormatCodes.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/ui/HudOverrides.hpp"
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

        std::string Hex(uint32_t argb) {
            char out[12];
            std::snprintf(out, sizeof(out), "#%06x%02x", argb & 0xFFFFFFu, argb >> 24);
            return out;
        }

        // Turns the nodes from `first` on into one control that plugins can change.
        void WrapControl(std::vector<SceneNode>& nodes, size_t first, const std::string& control,
                         const draw::Box& at, const std::string& text) {
            const HudOverrides* overrides = CurrentHudOverrides();
            const HudControlView* view = overrides ? overrides->Find(control, {}) : nullptr;
            if (overrides && overrides->record && nodes.size() > first)
                SeenServerControls().push_back({control,
                                                {},
                                                text,
                                                !(view && view->hidden),
                                                at.left,
                                                at.top,
                                                at.right - at.left,
                                                at.bottom - at.top});
            if (!view || nodes.size() <= first)
                return;
            const auto from = nodes.begin() + static_cast<std::ptrdiff_t>(first);
            std::vector<SceneNode> inside(std::make_move_iterator(from),
                                          std::make_move_iterator(nodes.end()));
            nodes.resize(first);
            if (view->hidden)
                return;
            SceneNode& box =
                kit::Container(nodes, "", 0, 0, 0, 0, std::to_string(5 + view->layer), std::move(inside));
            box.cls = "hud-view";
            box.key = control;
            if (view->tint != 0xFFFFFFFF)
                box.tint = HudTint(view->tint);
        }

        const HudBarView* BarLook(size_t index) {
            const HudOverrides* overrides = CurrentHudOverrides();
            return overrides ? overrides->Bar("boss:" + std::to_string(index)) : nullptr;
        }

        void Text(SceneBuilder& out, const std::string& t, float x, float y, float w, const char* cls,
                  const char* color = "#ffffff") {
            kit::Label(out, x, y, w, std::string("t ") + cls, kit::Formatted(t, color), "3");
        }
    }

    SceneDoc BuildServerLayer(const ServerLayerData& data, int guiW, int guiH) {
        SceneDoc doc;
        doc.scene.theme = Theme::Server;
        SeenServerControls().clear();
        SceneBuilder out(doc.scene.nodes);
        float y = 12.0f;
        size_t index = 0;
        constexpr const char* colors[] = {"pink", "blue", "red", "green", "yellow", "purple", "white"};
        constexpr const char* overlays[] = {"", "notched_6", "notched_10", "notched_12", "notched_20"};
        for (const auto& bar : data.bars) {
            if (y + 5 > guiH)
                break;
            const HudBarView* look = BarLook(index);
            const size_t first = doc.scene.nodes.size();
            const float x = static_cast<float>(guiW / 2 - 91);
            const bool java = data.style == HudStyle::Java;
            const int color = !java && bar.color == 7 ? 0 : std::clamp(bar.color, 0, 6);
            const float shown = look && look->value >= 0 ? look->value : bar.progress;
            const int filled =
                std::clamp(static_cast<int>(std::clamp(shown, 0.f, 1.f) * (java ? 183.f : 182.f)), 0, 182);
            const auto draw = [&](const char* kind, bool progress, const char* layer) -> SceneNode* {
                if (progress && !filled)
                    return nullptr;
                auto& sprite = kit::Image(out, x, y, 182, 5,
                                          std::string("textures/ui/boss_bar_") + kind +
                                              (progress ? "_progress" : "_background"),
                                          layer);
                if (progress && filled < 182)
                    sprite.clipDirection = "left " + std::to_string(filled / 182.f);
                return &sprite;
            };
            // A colour of a plugin goes over the white bar.
            const auto paint = [&](bool progress, uint32_t tint, const char* layer) {
                const bool plain = tint == 0xFFFFFFFF;
                SceneNode* sprite = draw(plain ? colors[color] : "white", progress, layer);
                if (sprite && !plain)
                    sprite->tint = Hex(tint);
            };
            const bool notches = bar.overlay > 0 && bar.overlay <= 4;
            paint(false, look ? look->background : 0xFFFFFFFF, "1");
            if (notches)
                draw(overlays[bar.overlay], false, "2");
            paint(true, look ? look->color : 0xFFFFFFFF, "3");
            if (notches)
                draw(overlays[bar.overlay], true, "4");
            if (!look || !look->hideText) {
                const int textW = VanillaWidth(bar.title);
                kit::Label(out, static_cast<float>(guiW / 2 - textW / 2), y - 10, static_cast<float>(textW + 2),
                           "t s", kit::Formatted(bar.title, "#ffffff"), "5");
            }
            WrapControl(doc.scene.nodes, first, "boss:" + std::to_string(index++), {x, y - 10, x + 182, y + 5},
                        bar.title);
            y += 19.0f;
        }
        const float middle = static_cast<float>(guiW) / 2.0f;
        WrapControl(doc.scene.nodes, 0, "boss_bars", {middle - 91, 2, middle + 91, y - 14}, "");
        if (data.scoreboard) {
            const HudOverrides* overrides = CurrentHudOverrides();
            const HudScoreboardView look =
                overrides && overrides->scoreboard ? *overrides->scoreboard : HudScoreboardView{};
            const size_t first = doc.scene.nodes.size();
            const McFont& font = McFont::Instance();
            const size_t rows =
                look.maxLines > 0 ? std::min(data.rows.size(), size_t(look.maxLines)) : data.rows.size();
            const auto number = [&](size_t i) {
                return look.hideNumbers ? 0.0f : 10.0f + font.Width(std::to_string(data.rows[i].second));
            };
            float width = font.Width(StripFormatCodes(data.scoreboardTitle));
            for (size_t i = 0; i < rows; ++i)
                width = std::max(width, font.Width(StripFormatCodes(data.rows[i].first)) + number(i));
            width += 6.0f;
            const float height = static_cast<float>((rows + 1) * 9 + 2);
            const float x = static_cast<float>(guiW) - width - 2.0f;

            const float top = 4.0f;
            kit::Rect(out, x, top, width, height, look.custom ? Hex(look.background) : "#00000066", "1");
            kit::Rect(out, x, top, width, 10, look.custom ? Hex(look.header) : "#00000040", "1");
            Text(out, data.scoreboardTitle, x, top + 1, width, "c");
            float ry = top + 11.0f;
            for (size_t i = 0; i < rows; ++i) {
                Text(out, data.rows[i].first, x + 3, ry, width - 6, "");
                if (!look.hideNumbers)
                    Text(out, std::to_string(data.rows[i].second), x + 3, ry, width - 6, "r", "#ff5555");
                ry += 9.0f;
            }
            WrapControl(doc.scene.nodes, first, "scoreboard", {x, top, x + width, top + height},
                        data.scoreboardTitle);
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
        if (data.changes)
            s += "changes:" + std::to_string(data.changes) + "|";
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
