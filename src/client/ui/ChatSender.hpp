#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Finds the player who wrote a chat message, whatever ranks, icons and names the server shows.
namespace perlin::ui::chat_sender {
    using Words = std::vector<std::string>;

    struct Name {
        std::string uuid;
        Words words;
    };

    // The words of a name in lower case, without the icons of the server's font. Ranks and clans in
    // brackets are left out too, unless the brackets are kept.
    inline Words words(std::string_view text, bool keepBrackets = false) {
        constexpr std::string_view opening = "[({", closing = "])}", signs = "<>[](){}|~*:, \t";
        text = text.substr(0, text.find_first_of("\r\n"));
        Words out(1);
        const auto next = [&out] {
            if (!out.back().empty())
                out.emplace_back();
        };
        for (size_t i = 0; i < text.size();) {
            if (const auto kind = opening.find(text[i]); !keepBrackets && kind != opening.npos) {
                if (const auto end = text.find(closing[kind], i + 1); end != text.npos) {
                    next();
                    i = end + 1;
                    continue;
                }
            }
            const auto byte = [&](size_t at) {
                return static_cast<uint8_t>(text[at]);
            };
            if (i + 2 < text.size() && (byte(i) == 0xEE || byte(i) == 0xEF)) {
                const int code = (byte(i) & 0x0F) << 12 | (byte(i + 1) & 0x3F) << 6 | (byte(i + 2) & 0x3F);
                if (code >= 0xE000 && code <= 0xF8FF) {
                    next();
                    i += 3;
                    continue;
                }
            }
            const char c = text[i++];
            if (signs.contains(c))
                next();
            else
                out.back() += c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        }
        std::erase_if(out, [](const std::string& word) {
            return std::ranges::none_of(word, [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || static_cast<uint8_t>(c) >= 0x80;
            });
        });
        return out;
    }

    // The player whose name stands in the header of a message. Next to it there may be a level and up to
    // two words, such as a rank without brackets. Two players that fit as well are no answer.
    inline std::string match(const Words& header, const std::vector<Name>& names) {
        constexpr auto level = [](const std::string& word) {
            return word.find_first_not_of("0123456789") == word.npos;
        };
        constexpr std::ptrdiff_t mostWords = 2;
        std::pair best{mostWords + 1, std::ptrdiff_t{0}};
        std::string found;
        for (const auto& name : names) {
            if (name.words.empty())
                continue;
            for (auto from = header.begin();; ++from) {
                const auto [first, last] =
                    std::ranges::search(from, header.end(), name.words.begin(), name.words.end());
                if (first == header.end())
                    break;
                const auto others = std::ranges::distance(header) - std::ranges::distance(name.words) -
                                    std::ranges::count_if(header.begin(), first, level) -
                                    std::ranges::count_if(last, header.end(), level);
                // The name is the word nearest to the message.
                const std::pair fit{others, header.end() - last};
                if (fit < best) {
                    best = fit;
                    found = name.uuid;
                } else if (fit == best && best.first <= mostWords && found != name.uuid) {
                    found.clear();
                }
                from = first;
            }
        }
        return found;
    }

    // Only the header counts. A name in the message itself is never the sender.
    inline std::string senderIn(std::string_view text, const std::vector<Name>& names) {
        constexpr std::array<std::string_view, 11> channels{
            "all", "clan", "friend", "from", "global", "guild", "local", "party", "shout", "staff", "team"};
        constexpr size_t longest = 160;
        text = text.substr(0, text.find_first_of("\r\n"));
        for (int part = 0; part < 2; ++part) {
            size_t end = text.npos, after = text.npos;
            for (const std::string_view separator :
                 {"»", "›", "→", "➜", "➤", "▶", "►", "⇒", ">>", ": ", " > ", "> "}) {
                if (const auto at = text.find(separator); at < end) {
                    end = at;
                    after = at + separator.size();
                }
            }
            if (end > longest)
                return {};
            auto header = words(text.substr(0, end));
            if (header.empty())
                header = words(text.substr(0, end), true);
            if (auto sender = match(header, names); !sender.empty())
                return sender;
            // Party > [VIP] Name: hello
            if (header.size() != 1 || !std::ranges::contains(channels, header.front()))
                return {};
            text.remove_prefix(after);
        }
        return {};
    }

    // shown: names over the heads of players, by UUID. Servers can give a player another name there and in
    // the chat than in the player list.
    template <class Players, class Message, class Strip>
    std::string resolve(const Players& players, const Message& message, Strip strip,
                        const std::vector<std::pair<std::string, std::string>>& shown = {}) {
        if (!message.senderUuid.empty() && message.senderUuid.find_first_not_of("0-") != std::string::npos)
            return message.senderUuid;
        const bool identified = !message.senderXuid.empty() && message.senderXuid != "0";
        std::string id;
        if (identified) {
            for (const auto& player : players)
                if (player.xuid == message.senderXuid) {
                    if (!id.empty() && id != player.uuid)
                        return {};
                    id = player.uuid;
                }
            if (!id.empty())
                return id;
        }
        // The message names its sender by another ID than that of these players.
        const auto other = [&](const auto& player) {
            return identified && !player.xuid.empty();
        };
        std::vector<Name> names;
        for (const auto& player : players) {
            if (other(player))
                continue;
            names.push_back({player.uuid, words(strip(player.name))});
            if (player.javaDisplayName)
                names.push_back({player.uuid, words(strip(*player.javaDisplayName))});
        }
        for (const auto& [uuid, name] : shown)
            if (std::ranges::none_of(players, [&](const auto& player) {
                    return player.uuid == uuid && other(player);
                }))
                names.push_back({uuid, words(strip(name))});
        if (message.senderName.empty())
            return senderIn(strip(message.text), names);
        auto header = words(strip(message.senderName));
        if (header.empty())
            header = words(strip(message.senderName), true);
        return match(header, names);
    }
}
