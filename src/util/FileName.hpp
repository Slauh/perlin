#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace perlin::file {
    // A name given by the user, without its extension, that every system accepts for a file. It can be empty.
    inline std::string SafeStem(std::string_view name) {
        constexpr size_t longest = 80;
        std::string safe;
        for (const char c : name) {
            const auto byte = static_cast<unsigned char>(c);
            const bool plain =
                byte >= 0x80 || std::isalnum(byte) || std::string_view(" ._-+&()[]!'").contains(c);
            safe += plain ? c : '_';
        }
        if (safe.size() > longest) {
            size_t end = longest;
            while (end > 0 && (static_cast<unsigned char>(safe[end]) & 0xC0) == 0x80)
                --end;
            safe.resize(end);
        }
        safe.erase(0, std::min(safe.find_first_not_of(". "), safe.size()));
        safe.erase(safe.find_last_not_of(". ") + 1);
        return safe;
    }
}
