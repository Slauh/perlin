#pragma once
#include "client/systems/hud/CommandInfo.hpp"
#include "util/Strings.hpp"
#include <algorithm>
#include <string_view>

namespace perlin::ui::completion {
    inline size_t WordEnd(std::string_view input, size_t offset) {
        int depth = 0;
        bool quoted = false;
        while (offset < input.size()) {
            const char c = input[offset];
            if (!quoted && !depth && (c == ' ' || c == '\t'))
                break;
            ++offset;
            if (quoted && c == '\\' && offset < input.size())
                ++offset;
            else if (c == '"')
                quoted = !quoted;
            else if (!quoted && (c == '[' || c == '{'))
                ++depth;
            else if (!quoted && depth && (c == ']' || c == '}'))
                --depth;
        }
        return offset;
    }

    struct Context {
        size_t start = 1;
        std::string_view name;
        std::vector<std::string_view> words;
    };

    inline Context Parse(std::string_view input) {
        Context result;
        while (result.start < input.size()) {
            if (input[result.start] == ' ' || input[result.start] == '\t') {
                ++result.start;
                continue;
            }
            const size_t end = WordEnd(input, result.start);
            if (end == input.size())
                break;
            const auto word = input.substr(result.start, end - result.start);
            if (result.name.empty())
                result.name = word;
            else
                result.words.push_back(word);
            result.start = end;
        }
        return result;
    }

    inline const CommandParam* Current(const std::vector<CommandParam>& params, const Context& context) {
        size_t at = 0;
        for (const auto& param : params) {
            if (param.rest || at == context.words.size())
                return &param;
            auto word = context.words[at];
            if (param.position) {
                if (word.empty() || std::string_view("~^+-.0123456789").find(word.front()) == std::string_view::npos)
                    return nullptr;
                if (context.words.size() - at < 3)
                    return &param;
                at += 3;
                continue;
            }
            if (param.hardEnum && !param.values.empty()) {
                if (word.size() >= 2 && word.front() == '"' && word.back() == '"')
                    word = word.substr(1, word.size() - 2);
                const auto local = [](std::string_view value) {
                    return str::CompareFolded(value.substr(0, 10), "minecraft:") == 0 ? value.substr(10) : value;
                };
                if (std::ranges::none_of(param.values, [&](const auto& value) {
                        return str::CompareFolded(local(value), local(word.substr(0, word.find_first_of("[{")))) == 0;
                    }))
                    return nullptr;
            }
            ++at;
            if (param.block && at < context.words.size() && context.words[at].starts_with('['))
                ++at;
        }
        return nullptr;
    }
}
