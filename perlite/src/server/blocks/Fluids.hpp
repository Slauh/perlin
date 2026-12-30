#pragma once
#include "server/blocks/BlockRules.hpp"
#include "server/blocks/LevelBlocks.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"

namespace perlin::server {
    struct ServerConfig;
    class BlockDrops;
    class PlayerList;

    // Water and lava settle their level from their neighbours, fall, and spread sideways towards the
    // nearest drop. Waterlogged blocks retain the depth of their separate liquid layer.
    class Fluids {
    public:
        using Kind = BlockRules::Fluid;

        Fluids(LevelBlocks& blocks, const BlockRuleTable& table, BlockDrops& drops,
               const PlayerList& players, const ServerConfig* config = nullptr);

        void OnBlockChanged(const BlockChange& change) {
            Wake(change.at);
        }
        // The fluids at and around a place look again.
        void Wake(const BlockPos& at);
        void Tick();

        // The block of a fluid at a depth: a source is still, the rest flows.
        static uint16_t Block(Kind kind, int depth);

    private:
        struct Level {
            Kind kind = Kind::None;
            int depth = 0;
        };
        struct Flow;

        Level LevelAt(const BlockPos& at) const;
        void FlowAt(const BlockPos& at);
        bool Harden(const BlockPos& at, int depth);
        bool Fall(const BlockPos& at, Kind kind, int depth);
        bool Beta() const;
        void Spread(const BlockPos& at, Flow flow, int depth);
        // A fluid takes the place of what is there.
        void Flood(const BlockPos& at, Kind kind, int depth);
        void Fizz(const BlockPos& at, const char* into);

        LevelBlocks& blocks;
        const BlockRuleTable& table;
        BlockDrops& drops;
        const PlayerList& players;
        const ServerConfig* config;
        bedrock::LegacyRandom lavaRandom;
    };
}
