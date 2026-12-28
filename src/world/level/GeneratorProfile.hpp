#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace perlin::worldgen {
    enum class TerrainKind { Bedrock, Java, Beta173 };

    struct Mechanics {
        bool hunger = true;
        bool sprint = true;
        bool modernPostures = true;
        bool criticalHits = true;
        bool javaCombat = false;
        bool instantFood = false;
        bool instantBow = false;
        bool betaTools = false;
        int buildFloor = -64;
        int buildCeiling = 320;

        constexpr bool CanBuild(int y) const {
            return y >= buildFloor && y < buildCeiling;
        }

        constexpr int Healing(std::string_view item, int fallback) const {
            if (!instantFood)
                return fallback;
            item.remove_prefix(item.starts_with("minecraft:") ? 10 : 0);
            if (item == "golden_apple")
                return 42;
            if (item == "mushroom_stew")
                return 10;
            if (item == "cooked_porkchop")
                return 8;
            if (item == "bread" || item == "cooked_fish" || item == "cooked_cod")
                return 5;
            if (item == "apple")
                return 4;
            if (item == "porkchop")
                return 3;
            if (item == "fish" || item == "cod")
                return 2;
            return item == "cookie" ? 1 : fallback;
        }

        constexpr float AttackScale(std::string_view item, uint64_t ticks) const {
            if (!javaCombat)
                return 1.0f;
            const float speed = item.ends_with("_sword")     ? 1.6f
                                : item.ends_with("_axe")     ? 1.0f
                                : item.ends_with("_pickaxe") ? 1.2f
                                : item.ends_with("_shovel")  ? 1.0f
                                                             : 4.0f;
            const float strength = (static_cast<float>(ticks) + 0.5f) * speed / 20.0f;
            return strength >= 1.0f ? 1.0f : 0.2f + 0.8f * strength * strength;
        }
    };

    struct GeneratorProfile {
        const char* id;
        const char* label;
        TerrainKind terrain;
        Mechanics rules;
    };

    inline constexpr auto kBetaServer = "perlite:beta-1.7.3";
    inline constexpr std::array kGenerators{
        GeneratorProfile{"bedrock", "Bedrock", TerrainKind::Bedrock, {}},
        GeneratorProfile{"java", "Java", TerrainKind::Java, {.javaCombat = true}},
        GeneratorProfile{"beta-1.7.3",
                         "Beta 1.7.3",
                         TerrainKind::Beta173,
                         {.hunger = false,
                          .sprint = false,
                          .modernPostures = false,
                          .criticalHits = false,
                          .instantFood = true,
                          .instantBow = true,
                          .betaTools = true,
                          .buildFloor = 0,
                          .buildCeiling = 128}},
    };

    constexpr const GeneratorProfile* FindGenerator(std::string_view id) {
        if (id == "vanilla" || id == "flat")
            id = "bedrock";
        for (const auto& profile : kGenerators)
            if (profile.id == id)
                return &profile;
        return nullptr;
    }
}
