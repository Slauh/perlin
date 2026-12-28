#pragma once
#include <array>
#include <string_view>

namespace perlin::worldgen {
    struct FoodHealing {
        std::string_view item;
        int points;
    };

    inline constexpr std::array betaFood{
        FoodHealing{"golden_apple", 42}, FoodHealing{"mushroom_stew", 10}, FoodHealing{"cooked_porkchop", 8},
        FoodHealing{"bread", 5},         FoodHealing{"cooked_fish", 5},    FoodHealing{"cooked_cod", 5},
        FoodHealing{"apple", 4},         FoodHealing{"porkchop", 3},       FoodHealing{"fish", 2},
        FoodHealing{"cod", 2},           FoodHealing{"cookie", 1}};

    constexpr int BetaHealing(std::string_view item, int fallback) {
        constexpr std::string_view prefix = "minecraft:";
        if (item.starts_with(prefix))
            item.remove_prefix(prefix.size());
        for (const auto& food : betaFood)
            if (item == food.item)
                return food.points;
        return fallback;
    }

    struct ToolSpeed {
        std::string_view suffix;
        float speed;
    };

    constexpr float JavaAttackSpeed(std::string_view item) {
        constexpr ToolSpeed tools[] = {
            {"_sword", 1.6f}, {"_axe", 1.0f}, {"_pickaxe", 1.2f}, {"_shovel", 1.0f}};
        for (const auto& tool : tools)
            if (item.ends_with(tool.suffix))
                return tool.speed;
        return 4.0f;
    }
}
