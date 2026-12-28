#pragma once
#include "BetaTerrain.hpp"

namespace perlin::server::beta {
    struct DungeonItem {
        int id = 0;
        int count = 0;

        const char* Name() const {
            switch (id) {
            case 329: return "minecraft:saddle";
            case 265: return "minecraft:iron_ingot";
            case 297: return "minecraft:bread";
            case 296: return "minecraft:wheat";
            case 289: return "minecraft:gunpowder";
            case 287: return "minecraft:string";
            case 325: return "minecraft:bucket";
            case 322: return "minecraft:golden_apple";
            case 331: return "minecraft:redstone";
            case 2256: return "minecraft:music_disc_13";
            case 2257: return "minecraft:music_disc_cat";
            case 351: return "minecraft:cocoa_beans";
            default: return nullptr;
            }
        }
    };
    using Chest = std::array<DungeonItem, 27>;

    inline DungeonItem DungeonRoll(Random& rng) {
        switch (rng.NextInt(11)) {
        case 0: return {329, 1};
        case 1: return {265, 1 + rng.NextInt(4)};
        case 2: return {297, 1};
        case 3: return {296, 1 + rng.NextInt(4)};
        case 4: return {289, 1 + rng.NextInt(4)};
        case 5: return {287, 1 + rng.NextInt(4)};
        case 6: return {325, 1};
        case 7: return rng.NextInt(100) == 0 ? DungeonItem{322, 1} : DungeonItem{};
        case 8: return rng.NextInt(2) == 0 ? DungeonItem{331, 1 + rng.NextInt(4)} : DungeonItem{};
        case 9: return rng.NextInt(10) == 0 ? DungeonItem{2256 + rng.NextInt(2), 1} : DungeonItem{};
        default: return {351, 1};
        }
    }

    // Empty rolls consume no slot draw. A later roll can replace an earlier stack.
    inline Chest DungeonChest(Random& rng) {
        Chest chest{};
        for (int n = 0; n < 8; ++n) {
            const auto item = DungeonRoll(rng);
            if (item.count)
                chest[rng.NextInt(27)] = item;
        }
        return chest;
    }
}
