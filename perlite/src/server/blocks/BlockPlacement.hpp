#pragma once
#include "server/blocks/BlockRules.hpp"
#include "server/blocks/LevelBlocks.hpp"
#include "world/level/block/PlacementState.hpp"

#include <optional>

namespace perlin::server {
    class Containers;
    class ItemOnBlock;
    class PlayerList;
    class PluginEvents;
    class Rails;
    class Session;
    class Support;
    struct CatalogItem;

    // Whether a standing player is in the cell. The slack takes in how eyes are rounded on their way here.
    constexpr bool StandsIn(const BlockPos& cell, double x, double eyeY, double z) {
        constexpr double kSlack = 1e-4, kHalfWidth = 0.3 - kSlack;
        const double feet = eyeY - 1.62 + kSlack, head = eyeY - 1.62 + 1.8 - kSlack;
        return x + kHalfWidth > cell.x && x - kHalfWidth < cell.x + 1 && z + kHalfWidth > cell.z &&
               z - kHalfWidth < cell.z + 1 && head > cell.y && feet < cell.y + 1;
    }

    // Places the held block the way the client predicts it: doors, beds and tall plants take two
    // blocks, a slab joins its other half, and a block that can hold water keeps it.
    class BlockPlacement {
    public:
        BlockPlacement(LevelBlocks& blocks, const BlockRuleTable& table, Support& support, const Rails& rails,
                       ItemOnBlock& itemOnBlock, Containers& containers, const PlayerList& players,
                       PluginEvents& events);

        bool Place(Session& by, const BlockPos& clicked, int face, double clickY);

    private:
        // Nothing when the block cannot go there.
        std::optional<uint16_t> DoubledSlab(const BlockPos& at, uint16_t slab, bool top) const;
        std::optional<uint16_t> FormOnFace(uint16_t block, int face) const;
        bool PlaceSlabHalf(Session& by, const BlockPos& at, uint16_t whole, const CatalogItem& item);
        bool PlaceNew(Session& by, const BlockPos& at, uint16_t block, const PlacementAim& aim,
                      const CatalogItem& item);
        bool Occupied(const BlockPos& at, uint16_t block) const;
        std::optional<uint16_t> RetainedWater(const BlockPos& at, uint16_t block) const;

        LevelBlocks& blocks;
        const BlockRuleTable& table;
        Support& support;
        const Rails& rails;
        ItemOnBlock& itemOnBlock;
        Containers& containers;
        const PlayerList& players;
        PluginEvents& events;
    };
}
