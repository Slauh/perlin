#pragma once
#include "ItemRules.hpp"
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
        bool endDimension = true;
        int buildFloor = -64;
        int buildCeiling = 320;

        constexpr bool CanBuild(int y) const {
            return y >= buildFloor && y < buildCeiling;
        }

        constexpr int Healing(std::string_view item, int fallback) const {
            return instantFood ? BetaHealing(item, fallback) : fallback;
        }

        constexpr float AttackScale(std::string_view item, uint64_t ticks) const {
            if (!javaCombat)
                return 1.0f;
            const float speed = JavaAttackSpeed(item);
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
                          .endDimension = false,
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
