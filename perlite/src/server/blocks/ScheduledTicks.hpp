#pragma once
#include "server/blocks/BlockWorld.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <unordered_set>
#include <vector>

namespace perlin::server {
    // Process earlier deadlines first, preserving insertion order within a tick.
    class ScheduledTicks {
    public:
        void Add(BlockTick kind, const BlockPos& at, uint64_t due);
        // Takes out what is due. More than `budget` waits for the next call.
        std::vector<BlockPos> Take(BlockTick kind, uint64_t now, size_t budget = SIZE_MAX);

    private:
        struct Lane {
            size_t limit;
            bool unique; // a block waits only once
            std::map<uint64_t, std::deque<BlockPos>> byTick;
            size_t count = 0;
            std::unordered_set<BlockPos, BlockPosHash> waiting;
        };
        std::array<Lane, 3> lanes{
            {{1 << 16, false, {}, 0, {}}, {1 << 16, false, {}, 0, {}}, {1 << 20, true, {}, 0, {}}}};
    };
}
