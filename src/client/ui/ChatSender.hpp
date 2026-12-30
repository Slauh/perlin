#pragma once

#include <string>
#include <string_view>

namespace perlin::ui::chat_sender {
    inline std::string_view trim(std::string_view s) {
        const auto first = s.find_first_not_of(" \t");
        return first == s.npos ? std::string_view{} : s.substr(first, s.find_last_not_of(" \t") - first + 1);
    }

    inline std::string normalize(std::string_view s) {
        s = trim(s);
        while (!s.empty()) {
            if (s.starts_with('<') && s.ends_with('>')) {
                s = trim(s.substr(1, s.size() - 2));
            } else if (s.starts_with('[') && s.contains(']')) {
                s = trim(s.substr(s.find(']') + 1));
            } else {
                break;
            }
        }
        std::string result(s);
        for (char& c : result)
            if (c >= 'A' && c <= 'Z')
                c += 'a' - 'A';
        return result;
    }

    // Only inspect the header. A name in the message body is never a sender.
    inline std::string_view header(std::string_view text) {
        text = trim(text.substr(0, text.find_first_of("\r\n")));
        size_t end = text.npos;
        for (std::string_view separator : {"»", "›", "→", "➜", ">>", ": ", " > ", "> "}) {
            const auto at = text.find(separator);
            if (at < end)
                end = at;
        }
        if (end == text.npos || end > 160)
            return {};
        if (text[end] == '>' && text.substr(0, end).contains('<'))
            ++end;
        return trim(text.substr(0, end));
    }

    template<class Players, class Message, class Strip>
    std::string resolve(const Players& players, const Message& message, Strip strip) {
        if (!message.senderUuid.empty() && message.senderUuid.find_first_not_of("0-") != std::string::npos)
            return message.senderUuid;
        std::string id;
        if (!message.senderXuid.empty() && message.senderXuid != "0") {
            for (const auto& player : players)
                if (player.xuid == message.senderXuid) {
                    if (!id.empty() && id != player.uuid)
                        return {};
                    id = player.uuid;
                }
            return id;
        }
        const auto candidate = message.senderName.empty() ? normalize(header(strip(message.text)))
                                                          : normalize(strip(message.senderName));
        if (candidate.empty() || candidate.size() > 160)
            return {};
        for (const auto& player : players) {
            if (normalize(strip(player.name)) != candidate &&
                (!player.javaDisplayName || normalize(strip(*player.javaDisplayName)) != candidate))
                continue;
            if (!id.empty() && id != player.uuid)
                return {};
            id = player.uuid;
        }
        return id;
    }
}
