#pragma once
#include "world/actor/BlockShape.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace perlin::server::actor {
    // Mobs appear on a full top, but not on leaves, glass, unbreakable blocks and bright lights.
    inline bool carriesSpawns(uint16_t block, int emission) {
        constexpr int kTooBright = 14;
        if (!BlockSolid(block) || BlockLeaves(block) || emission >= kTooBright) {
            return false;
        }
        const auto& blocks = bedrock::Blocks::Get();
        const auto& entry = blocks.Entry(block);
        const std::string_view name = entry.name;
        if (!name.starts_with("minecraft:")) {
            return true;
        }
        static constexpr std::string_view unbreakable[] = {"minecraft:bedrock", "minecraft:barrier"};
        if (name.contains("glass") || name.ends_with("copper_grate") ||
            std::ranges::contains(unbreakable, name)) {
            return false;
        }
        const auto* half = blocks.Text(block, "minecraft:vertical_half");
        return entry.topCentre || (half && *half == "top");
    }
}
