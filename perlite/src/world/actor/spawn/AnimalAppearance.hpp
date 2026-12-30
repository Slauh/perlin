#pragma once

#include <array>
#include <string_view>

namespace perlin::server::actor::appearance {
    enum class Climate { Temperate, Cold, Warm };

    // Network biome IDs. Farm animal climate and snow cover use different biome sets.
    constexpr Climate farmClimate(int biome) {
        switch (biome) {
        case 3: case 5: case 9: case 11: case 12: case 26: case 30: case 32: case 34:
        case 44: case 45: case 46: case 47: case 131: case 140: case 160: case 182:
        case 183: case 184: case 185: case 189: case 190:
            return Climate::Cold;
        case 2: case 8: case 21: case 23: case 35: case 36: case 37: case 38: case 40:
        case 42: case 43: case 48: case 163: case 165: case 178: case 179: case 180:
        case 181: case 191:
            return Climate::Warm;
        default:
            return Climate::Temperate;
        }
    }

    constexpr int wool(Climate climate, int roll) {
        constexpr std::array<int, 6> temperate{0, 15, 8, 7, 12, 6};
        constexpr std::array<int, 6> cold{15, 8, 7, 0, 12, 6};
        constexpr std::array<int, 6> warm{12, 7, 8, 0, 15, 6};
        const auto& palette = climate == Climate::Cold ? cold : climate == Climate::Warm ? warm : temperate;
        return palette[roll < 81836 ? 0 : roll < 86836 ? 1 : roll < 91836 ? 2 :
                       roll < 96836 ? 3 : roll < 99836 ? 4 : 5];
    }

    constexpr int rabbitCoat(int biome, int roll) {
        switch (biome) {
        case 2:
            return 4;
        case 11: case 12: case 26: case 30: case 46: case 140: case 182: case 183: case 184: case 185:
            return roll < 80 ? 1 : 3;
        default:
            return roll < 50 ? 0 : roll < 90 ? 2 : 5;
        }
    }

    constexpr int babyInterval(std::string_view id) {
        return id == "minecraft:rabbit" ? 4 : 20;
    }
}
