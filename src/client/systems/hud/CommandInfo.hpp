#pragma once
#include <string>
#include <vector>

namespace perlin::ui {
    struct CommandParam {
        std::string name;
        std::vector<std::string> values;
        bool target = false;
        bool optional = false;
        std::string softEnum{};
        bool players = false; // names of players without selectors
        bool rest = false;    // takes all words that follow
        bool asked = false;   // a plugin completes it while the player types
        bool position = false;
        bool hardEnum = false;
        bool block = false;
    };
    struct CommandInfo {
        std::string name, description;
        std::vector<std::vector<CommandParam>> overloads;
        std::vector<std::string> aliases{};
        bool local = false; // of a plugin, so the server knows nothing about it
    };
}
