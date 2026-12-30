#pragma once

#include "server/blocks/BlockRules.hpp"
#include "server/level/LightSearch.hpp"
#include "world/level/BlockPos.hpp"
#include "world/level/chunk/ChunkManager.hpp"

namespace perlin::server::lighting {
    inline bool transmits(const BlockRules& rule) {
        using Growth = BlockRules::Growth;
        return rule.Is(BlockRules::LightPasses) || rule.growth == Growth::Crop ||
               rule.growth == Growth::Pitcher || rule.growth == Growth::Stem ||
               rule.fluid == BlockRules::Fluid::Water;
    }

    template<int Minimum>
    int measure(const ChunkManager& world, const BlockRuleTable& table, BlockPos origin,
                int skyLevel, bool skyOnly = false) {
        const auto range = RangeOf(origin.dimension);
        const ChunkColumn* column = nullptr;
        auto sample = [&](int x, int y, int z) {
            const auto pos = origin.Offset(x, y, z);
            column = world.Column(pos.x >> 4, pos.z >> 4);
            if (!column || pos.y < range.minY || pos.y > range.MaxY())
                return Cell{0, false};
            const auto& rule = table[column->Get(pos.x & 15, pos.y, pos.z & 15)];
            return Cell{skyOnly ? 0 : rule.emission, transmits(rule)};
        };
        auto sky = [&](int x, int y, int z, int needed) {
            if (!column || skyLevel < needed)
                return 0;
            const auto pos = origin.Offset(x, y, z);
            int level = skyLevel;
            for (int h = pos.y + 1; h <= range.MaxY(); ++h) {
                const auto id = column->Get(pos.x & 15, h, pos.z & 15);
                if (id == 0)
                    continue;
                const auto& rule = table[id];
                if (!transmits(rule))
                    return 0;
                if (rule.growth == BlockRules::Growth::Leaves || rule.fluid == BlockRules::Fluid::Water)
                    if (--level < needed)
                        return 0;
            }
            return level;
        };
        return brightest<Minimum>(sample, sky);
    }
}
