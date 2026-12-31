#pragma once

// Plain functions of the HUD part of the plugin API. Tests call them without a client.

#include "client/systems/hud/CommandInfo.hpp"
#include "client/systems/hud/HudState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/text/FormatCodes.hpp"
#include "client/ui/HudOverrides.hpp"
#include "network/java/JavaChat.hpp"
#include "util/Strings.hpp"
#include <perlin/abi.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace perlin::mods::hud_logic {
    using TimePoint = std::chrono::steady_clock::time_point;

    inline TimePoint LeaseEnd(int32_t ticks, TimePoint now = OverrideNow()) {
        return ticks == 0 ? TimePoint::max() : now + kHostTick * std::min(ticks, kMaxOverlayTicks);
    }

    template <class... T> bool Finite(T... values) {
        return (std::isfinite(values) && ...);
    }

    inline constexpr size_t kMaxChatParts = 64, kMaxChatBytes = 4096;

    inline bool IsWebAddress(std::string_view url) {
        return url.starts_with("https://") || url.starts_with("http://");
    }

    // Commands of servers that ask for a password. Mods do not see them while they are typed or sent.
    inline bool AsksPassword(std::string_view text) {
        constexpr std::string_view commands[] = {"l",   "login",      "log",   "reg",        "register",
                                                 "cp",  "changepw",   "pin",   "changepass", "changepassword",
                                                 "2fa", "unregister", "email", "password"};
        const size_t begin = text.find_first_not_of(' ');
        if (begin == std::string_view::npos || text[begin] != '/')
            return false;
        std::string word = str::Lower(std::string(text.substr(begin + 1, text.find(' ', begin) - begin - 1)));
        // "/authme:login" runs the same command.
        word.erase(0, word.rfind(':') + 1);
        return std::ranges::contains(commands, word);
    }

    inline bool HasControl(std::string_view text) {
        for (const char c : text)
            if (static_cast<unsigned char>(c) < 0x20 && c != '\n')
                return true;
        return false;
    }

    inline std::shared_ptr<java::ChatHover> HoverText(const std::string& text) {
        auto hover = std::make_shared<java::ChatHover>();
        hover->text = text;
        return hover;
    }

    // Links that start with "mod:" come back to ModHost::ClickModChat.
    inline std::optional<java::RichChat> ChatText(const std::vector<abi::ChatPart>& parts, uint64_t id) {
        if (parts.empty() || parts.size() > kMaxChatParts)
            return std::nullopt;
        java::RichChat out;
        for (const abi::ChatPart& part : parts) {
            if (part.text.size() > kMaxChatBytes || part.value.size() > kMaxChatBytes ||
                part.hover.size() > kMaxChatBytes || out.text.size() + part.text.size() > kMaxChatBytes ||
                HasControl(part.text) || HasControl(part.value) || part.click > abi::ChatClick::Plugin)
                return std::nullopt;
            if (part.text.empty())
                continue;
            if (!out.text.empty())
                out.text += "\xC2\xA7r";
            java::ChatAction action;
            action.begin = out.text.size();
            out.text += part.text;
            action.end = out.text.size();
            switch (part.click) {
            case abi::ChatClick::None:
                break;
            case abi::ChatClick::Run:
                if (part.value.empty() || part.value.contains('\n'))
                    return std::nullopt;
                action.command = "mod:run:" + part.value;
                break;
            case abi::ChatClick::Suggest:
                action.command = "java:suggest:" + part.value;
                break;
            case abi::ChatClick::Copy:
                action.command = "java:copy:" + part.value;
                break;
            case abi::ChatClick::Url:
                if (!IsWebAddress(part.value))
                    return std::nullopt;
                action.command = "url:" + part.value;
                break;
            case abi::ChatClick::Plugin:
                action.command = "mod:call:" + std::to_string(id) + ":" + part.value;
                break;
            }
            if (!part.hover.empty())
                action.hover = HoverText(part.hover);
            if (part.color != 0xFFFFFFFF)
                action.color = part.color ? part.color : 0x00FFFFFF;
            if (!action.command.empty() || action.hover || action.color)
                out.actions.push_back(std::move(action));
        }
        if (out.text.empty())
            return std::nullopt;
        return out;
    }

    // The player in "<Name> text".
    inline std::string ChatSender(const std::string& line) {
        const std::string text = ui::StripFormatCodes(line);
        const size_t end = text.find('>');
        if (!text.starts_with('<') || end == std::string::npos || end < 2 || end > 65)
            return {};
        return text.substr(1, end - 1);
    }

    inline ui::ChatLineView Combine(ui::ChatLineView view, const abi::ChatLineStyle& style) {
        view.dx += style.dx;
        view.dy += style.dy;
        view.scale *= style.scale;
        view.alpha *= std::clamp(style.alpha, 0.0f, 1.0f);
        if (style.customBackground) {
            view.background = style.background;
            view.customBackground = true;
        }
        return view;
    }

    // Changes of several plugins to one control add up.
    inline void Combine(ui::HudControlView& view, const abi::HudControl& c) {
        view.dx += c.dx;
        view.dy += c.dy;
        view.scaleX *= c.scale;
        view.scaleY *= c.scaleY > 0 ? c.scaleY : c.scale;
        view.alpha *= std::clamp(c.alpha, 0.0f, 1.0f);
        view.rotation += c.rotation;
        view.layer += c.layer;
        view.hidden |= c.hidden;
        if (c.tint != 0xFFFFFFFF)
            view.tint = c.tint;
    }

    struct ChatPlace {
        float guiHeight = 0, scale = 1, lineHeight = 9, gutter = 0;
        int page = 1, topRows = 0;
        float scroll = 0;
        bool open = false, atTop = false, belowDoll = false;

        // The top edge of the 180 pixels in which the lines are placed.
        float AreaTop() const {
            return atTop ? (belowDoll ? 58.0f : 2.0f) : guiHeight - 240.0f;
        }
        float RowHeight() const {
            return lineHeight * scale;
        }
        // The top of a line that stands `row` lines above the newest one.
        float RowTop(int row) const {
            const float down = scroll - static_cast<float>(row) - 1.0f;
            return AreaTop() + (atTop ? static_cast<float>(topRows) : 180.0f / RowHeight()) * RowHeight() +
                   down * RowHeight();
        }
    };

    // A file inside the folder of a plugin or a pack.
    inline bool StoragePath(std::string_view path) {
        if (path.empty() || path.size() > 512 || path.front() == '/' ||
            path.find_first_of(std::string_view("\\:\0", 3)) != std::string_view::npos)
            return false;
        for (size_t at = 0; at <= path.size();) {
            const size_t end = std::min(path.find('/', at), path.size());
            const std::string_view part = path.substr(at, end - at);
            if (part.empty() || part == "." || part == "..")
                return false;
            at = end + 1;
        }
        return true;
    }

    inline uint64_t Digest(const std::vector<uint8_t>& bytes) {
        uint64_t hash = 14695981039346656037u;
        for (const uint8_t byte : bytes)
            hash = (hash ^ byte) * 1099511628211u;
        return hash ^ bytes.size();
    }

    // Bedrock packs keep the frames of a block or item in one column of squares.
    inline int SheetFrames(std::string_view path, int width, int height) {
        const bool tile = path.starts_with("textures/blocks/") || path.starts_with("textures/items/");
        return tile && width > 0 && height > width && height % width == 0 ? height / width : 1;
    }

    struct DurabilityBar {
        float width = 0; // of 13
        uint32_t rgba = 0;
    };
    inline DurabilityBar DurabilityOf(int damage, int maxDamage) {
        const float left =
            std::clamp(1.0f - static_cast<float>(damage) / static_cast<float>(maxDamage), 0.0f, 1.0f);
        const auto part = [](float v) {
            return static_cast<uint32_t>(std::lround(std::min(1.0f, v) * 255.0f));
        };
        return {std::floor(13 * left), part(2 * (1 - left)) << 24 | part(2 * left) << 16 | 0xFFu};
    }

    // The width of the widest line and the number of lines. `wrap` breaks at spaces, zero never does.
    template <class Width>
    std::pair<float, int> MeasurePlain(std::string_view text, float wrap, const Width& width) {
        float widest = 0;
        int lines = 0;
        for (size_t at = 0; at <= text.size();) {
            const size_t end = std::min(text.find('\n', at), text.size());
            std::string_view line = text.substr(at, end - at);
            at = end + 1;
            while (wrap > 0 && width(line) > wrap) {
                size_t fit = 0, space = 0;
                for (size_t next = 0; next < line.size();) {
                    const size_t begin = next;
                    do
                        ++next;
                    while (next < line.size() && (static_cast<unsigned char>(line[next]) & 0xC0) == 0x80);
                    if (fit && width(line.substr(0, next)) > wrap)
                        break;
                    fit = next;
                    if (line[begin] == ' ')
                        space = next;
                }
                const size_t cut = space && fit < line.size() ? space : fit;
                if (cut >= line.size())
                    break;
                widest = std::max(widest, width(line.substr(0, cut)));
                ++lines;
                line.remove_prefix(cut);
            }
            widest = std::max(widest, width(line));
            ++lines;
        }
        return {widest, lines};
    }

    struct TextPiece {
        std::string text;
        float x = 0;
        int line = 0;
        std::optional<uint32_t> color;
    };
    // Places the parts of a text beside each other. Every line is aligned by itself.
    template <class Width>
    std::vector<TextPiece> LayPlain(const std::vector<ui::FormatRun>& runs, float align, const Width& width) {
        std::vector<TextPiece> out;
        size_t first = 0;
        float x = 0;
        int line = 0;
        const auto finish = [&] {
            for (; first < out.size(); ++first)
                out[first].x -= x * align;
            x = 0;
            ++line;
        };
        for (const ui::FormatRun& run : runs) {
            if (run.lineBreak) {
                finish();
                continue;
            }
            out.push_back({run.text, x, line, run.hasColor ? std::optional(run.rgb) : std::nullopt});
            x += width(run.text);
        }
        finish();
        return out;
    }

    // BGRA rows to tight RGBA of another size. Each pixel is the mean of those it covers.
    inline std::vector<uint8_t> ScaleCapture(const uint8_t* bgra, uint32_t pitch, int width, int height,
                                             bool flipY, int outWidth, int outHeight) {
        if (!bgra || width <= 0 || height <= 0 || outWidth <= 0 || outHeight <= 0)
            return {};
        std::vector<uint8_t> out(static_cast<size_t>(outWidth) * static_cast<size_t>(outHeight) * 4);
        const auto span = [](int at, int from, int to) {
            const auto begin = static_cast<int>(static_cast<int64_t>(at) * from / to);
            const auto end = static_cast<int>(static_cast<int64_t>(at + 1) * from / to);
            return std::pair(begin, std::max(begin + 1, end));
        };
        size_t to = 0;
        for (int y = 0; y < outHeight; ++y) {
            const auto [top, bottom] = span(y, height, outHeight);
            for (int x = 0; x < outWidth; ++x, to += 4) {
                const auto [left, right] = span(x, width, outWidth);
                uint64_t sum[3] = {};
                for (int sy = top; sy < bottom; ++sy) {
                    const uint8_t* row = bgra + static_cast<size_t>(flipY ? height - 1 - sy : sy) * pitch;
                    for (int sx = left; sx < right; ++sx)
                        for (size_t c = 0; c < 3; ++c)
                            sum[c] += row[static_cast<size_t>(sx) * 4 + c];
                }
                const auto count = static_cast<uint64_t>(bottom - top) * static_cast<uint64_t>(right - left);
                for (size_t c = 0; c < 3; ++c)
                    out[to + c] = static_cast<uint8_t>((sum[2 - c] + count / 2) / count);
                out[to + 3] = 255;
            }
        }
        return out;
    }

    // The parameters that chat completes for one form of a plugin command.
    struct CommandNames {
        const std::vector<std::string>* items = nullptr;
        const std::vector<std::string>* blocks = nullptr;
    };

    inline std::vector<ui::CommandParam> CommandParams(const abi::CommandForm& form,
                                                       const CommandNames& names) {
        std::vector<ui::CommandParam> out;
        for (const abi::CommandArg& arg : form.args) {
            ui::CommandParam param;
            param.name = arg.name;
            param.optional = arg.optional;
            param.values = arg.choices;
            switch (arg.kind) {
            case abi::CommandArgKind::Player:
                param.players = true;
                break;
            case abi::CommandArgKind::Position:
                for (const char* axis : {" x", " y", " z"}) {
                    param.name = arg.name + axis;
                    param.values = {"~"};
                    out.push_back(param);
                }
                continue;
            case abi::CommandArgKind::Item:
                if (names.items)
                    param.values = *names.items;
                break;
            case abi::CommandArgKind::Block:
                if (names.blocks)
                    param.values = *names.blocks;
                break;
            case abi::CommandArgKind::Asked:
                param.asked = true;
                break;
            case abi::CommandArgKind::Rest:
                param.rest = true;
                break;
            default:
                break;
            }
            out.push_back(std::move(param));
        }
        return out;
    }

    inline bool ValidForms(const std::vector<abi::CommandForm>& forms) {
        if (forms.size() > 32)
            return false;
        for (const abi::CommandForm& form : forms) {
            if (form.args.size() > 32)
                return false;
            bool optional = false;
            for (size_t i = 0; i < form.args.size(); ++i) {
                const abi::CommandArg& arg = form.args[i];
                if (arg.name.empty() || arg.name.size() > 64 || arg.kind > abi::CommandArgKind::Rest ||
                    arg.choices.size() > 512 || (optional && !arg.optional) ||
                    (arg.kind == abi::CommandArgKind::Rest && i + 1 != form.args.size()) ||
                    (arg.kind == abi::CommandArgKind::Choice && arg.choices.empty()))
                    return false;
                optional = arg.optional;
                for (const std::string& choice : arg.choices)
                    if (choice.empty() || choice.size() > 256 || choice.contains(' ') || HasControl(choice))
                        return false;
            }
        }
        return true;
    }
}
