#pragma once
#include "world/actor/system/System.hpp"
#include "world/level/block/Blocks.hpp"
#include <optional>

namespace perlin::server::actor {
    template <class Ground> std::optional<int> SnapToGround(int y, int lo, int hi, Ground ground) {
        bool above = ground(y + 1);
        for (int k = y; k >= lo; --k) {
            const bool solid = ground(k);
            if (solid && !above)
                return k + 1;
            above = solid;
        }
        bool below = ground(y);
        for (int k = y + 1; k <= hi; ++k) {
            const bool solid = ground(k);
            if (!solid && below)
                return k;
            below = solid;
        }
        return {};
    }
    struct WalkQuery {
        int horizontal = 10, vertical = 7;
        bool flying = false, swimming = false, hostile = false;
        const Session* threat = nullptr;
        bool perching = false;
        bool covered = false; // only below a roof or a tree
    };
    inline bool underCover(const Level& level, double x, double y, double z) {
        const auto at = blockAt(x, y, z);
        return level.surfaceY(at.x, at.z) > at.y;
    }
    inline std::optional<Goal> ChooseWalkTarget(const Level& level, Random& random, const Position& pos,
                                                const Body& body, std::string_view name, WalkQuery q) {
        const auto base = blockAt(pos);
        const auto& registry = BlockRegistry::Instance();
        std::optional<Goal> result;
        float best = -99999.0f;
        for (int attempt = 0; attempt < 10; ++attempt) {
            int dx = random.below(2 * q.horizontal + 1) - q.horizontal;
            int dz = random.below(2 * q.horizontal + 1) - q.horizontal;
            int y = base.y + random.below(2 * q.vertical + 1) - q.vertical;
            if (q.threat && dx * (pos.x - q.threat->X()) + dz * (pos.z - q.threat->Z()) < 0) {
                dx = -dx;
                dz = -dz;
            }
            const int x = base.x + dx, z = base.z + dz;
            const auto column = level.blocks().Column(x >> 4, z >> 4);
            if (!column)
                continue;
            const auto get = [&](int h) {
                return column->Get(x & 15, h, z & 15);
            };
            if (!q.flying && !q.swimming) {
                auto support = SnapToGround(y, base.y - q.vertical, base.y + q.vertical, [&](int h) {
                    return BlockSolid(get(h));
                });
                if (!support)
                    continue;
                y = *support;
            }
            if (y <= kMinY || y + body.height >= kMinY + kHeight)
                continue;
            const auto foot = get(y), floorBlock = get(y - 1);
            const bool water = BlockLiquid(foot) && registry.Name(foot).ends_with("water");
            if (BlockHarmful(foot) || (!q.flying && BlockHarmful(floorBlock)) ||
                level.collides(body, x + 0.5, y, z + 0.5))
                continue;
            if (q.swimming && !q.flying && !water)
                continue;
            if (q.covered && level.surfaceY(x, z) <= y)
                continue;
            if (q.perching && BlockLiquid(foot))
                continue;
            if (!q.flying && !q.swimming && !q.perching && BlockLeaves(floorBlock))
                continue;
            const auto& floorName = registry.Name(floorBlock);
            float score = 0;
            if (q.swimming)
                score = water ? 10.0f : 0.0f;
            else if (q.flying)
                score = foot == BlockRegistry::kAir ? 10.0f : 0.0f;
            else if (q.perching)
                score = BlockLeaves(floorBlock) || floorName.ends_with("_log") ? 10.0f : 0.0f;
            else if (q.hostile) {
                if (name == "minecraft:silverfish" &&
                    (floorName == "minecraft:stone" || floorName == "minecraft:cobblestone" ||
                     floorName == "minecraft:stone_bricks"))
                    score = 10;
                else
                    score = level.dark(x, y, z) ? 0.5f : -0.5f;
            } else if (floorName == "minecraft:grass_block" ||
                       (name == "minecraft:mooshroom" && floorName == "minecraft:mycelium"))
                score = 10;
            else
                score = level.dark(x, y, z) ? -0.5f : 0.5f;
            if (score > best) {
                best = score;
                result = Goal{x + 0.5, double(y), z + 0.5};
            }
        }
        return result;
    }
}
