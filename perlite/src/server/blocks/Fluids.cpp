#include "server/blocks/Fluids.hpp"
#include "server/Config.hpp"
#include "server/blocks/FlowDepth.hpp"

#include "network/session/Session.hpp"
#include "server/blocks/BlockDrops.hpp"
#include "server/player/PlayerList.hpp"
#include "world/actor/BlockShape.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/Blocks.hpp"
#include "world/level/block/Waterlog.hpp"

#include <algorithm>
#include <array>

namespace perlin::server {
    namespace {
        // At most this many a tick, so that a flood never stalls the server.
        constexpr size_t kBudget = 8192;
        constexpr int kFalling = 8;
        constexpr int kNoDrop = 1000, kClosed = 2000;
        constexpr std::array<std::array<int, 3>, 4> kSides{{{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}}};
    }

    // How one fluid block spreads sideways.
    struct Fluids::Flow {
        const Fluids& fluids;
        Kind kind;
        int loss;  // depth lost with every block
        int reach; // how far it looks for a drop

        const BlockRules& RulesAt(const BlockPos& at) const {
            static const BlockRules kWalled{};
            const auto block = fluids.blocks.Read(at);
            return block ? fluids.table[*block] : kWalled;
        }
        bool Enters(const BlockPos& from, const BlockPos& to, int face) const {
            const auto& there = RulesAt(to);
            if (!fluids.Beta()) {
                if ((RulesAt(from).closedFaces & (1u << face)) || (there.closedFaces & (1u << (face ^ 1))))
                    return false;
                if (kind == Kind::Water && there.holdsWater)
                    return fluids.blocks.ReadLiquid(to) == BlockRegistry::kAir;
            }
            return there.fluid == Kind::None ? there.Is(BlockRules::Washable)
                                             : there.fluid == kind && there.fluidDepth != 0;
        }
        // Steps to the nearest drop when going out from `at`, not back over side `from`.
        int Slope(const BlockPos& at, int distance, int from) const {
            int best = kNoDrop;
            for (int side = 0; side < 4; side++) {
                if (side == from)
                    continue;
                const BlockPos next = at.Offset(kSides[side]);
                if (!Enters(at, next, side + 2))
                    continue;
                if (Enters(next, next.Down(), 0))
                    return distance;
                if (distance < reach)
                    best = std::min(best, Slope(next, distance + 1, side ^ 1));
            }
            return best;
        }
    };

    Fluids::Fluids(LevelBlocks& blocks, const BlockRuleTable& table, BlockDrops& drops,
                   const PlayerList& players, const ServerConfig* config)
        : blocks(blocks), table(table), drops(drops), players(players), config(config),
          lavaRandom(config ? static_cast<int64_t>(config->seed) : 0) {}

    bool Fluids::Beta() const {
        return config && config->Beta();
    }

    namespace {
        uint16_t LiquidBlock(Fluids::Kind kind, int depth, bool flowing) {
            // Intern once. Function-local initialization serializes concurrent
            // first access from integrated and standalone server threads.
            static const auto ids = [] {
                constexpr const char* names[]{"minecraft:water", "minecraft:flowing_water",
                                              "minecraft:lava", "minecraft:flowing_lava"};
                std::array<std::array<uint16_t, 16>, 4> result{};
                for (int i = 0; i < 4; ++i)
                    for (int d = 0; d < 16; ++d)
                        result[i][d] = BlockRegistry::Instance().Intern(names[i], {{"liquid_depth", int32_t(d)}});
                return result;
            }();
            return ids[2 * (kind == Fluids::Kind::Lava) + flowing][depth];
        }
    }

    uint16_t Fluids::Block(Kind kind, int depth) {
        return LiquidBlock(kind, depth, depth != 0);
    }

    Fluids::Level Fluids::LevelAt(const BlockPos& at) const {
        const auto block = blocks.Read(at);
        if (!block)
            return {};
        if (const BlockRules& r = table[*block]; r.fluid != Kind::None)
            return {r.fluid, r.fluidDepth};
        if (!Beta() && table[*block].holdsWater) {
            const auto& layer = table[blocks.ReadLiquid(at)];
            if (layer.fluid == Kind::Water)
                return {Kind::Water, layer.fluidDepth};
        }
        return {};
    }

    void Fluids::Wake(const BlockPos& at) {
        const auto look = [this](const BlockPos& p) {
            const Kind kind = LevelAt(p).kind;
            if (kind != Kind::None)
                blocks.Schedule(BlockTick::Flow, p,
                                kind == Kind::Water      ? 5
                                : !Beta() && p.dimension == kNether ? 10
                                                         : 30);
        };
        look(at);
        for (const int face : {5, 4, 1, 0, 3, 2})
            look(at.Beside(face));
    }

    void Fluids::Tick() {
        for (const BlockPos& at : blocks.TakeDue(BlockTick::Flow, Beta() ? 1000 : kBudget))
            FlowAt(at);
    }

    void Fluids::Fizz(const BlockPos& at, const char* into) {
        blocks.Write(at, BlockCatalog::Instance().DefaultBlock(into));
        for (Session* s : players.In(at.dimension))
            s->PlaySound("Fizz", at.x + 0.5, at.y + 0.5, at.z + 0.5);
    }

    // Lava that touches water hardens: a source to obsidian, flowing lava to cobblestone.
    bool Fluids::Harden(const BlockPos& at, int depth) {
        if (Beta() && depth > 4)
            return false;
        for (int face = 1; face < 6; face++)
            if (LevelAt(at.Beside(face)).kind == Kind::Water) {
                Fizz(at, depth == 0 ? "minecraft:obsidian" : "minecraft:cobblestone");
                return true;
            }
        return false;
    }

    void Fluids::Flood(const BlockPos& at, Kind kind, int depth) {
        const uint16_t there = blocks.Read(at).value_or(BlockRegistry::kAir);
        if (!Beta() && kind == Kind::Water && table[there].holdsWater) {
            blocks.WriteLiquid(at, Block(kind, depth));
            Wake(at);
            return;
        }
        if (there != BlockRegistry::kAir && table[there].fluid == Kind::None && !(Beta() && kind == Kind::Lava))
            drops.Drop(at, there, {.explosionRadius = 1.0f});
        blocks.Write(at, Block(kind, depth));
    }

    void Fluids::FlowAt(const BlockPos& at) {
        const bool beta = Beta();
        if (beta && (at.y < 0 || at.y >= 128))
            return;
        const auto here = blocks.Read(at);
        if (!here)
            return;
        const auto& rule = table[*here];
        const Level self = rule.fluid == Kind::None ? LevelAt(at) : Level{rule.fluid, rule.fluidDepth};
        if (self.kind == Kind::None)
            return;
        const Kind kind = self.kind;
        if (kind == Kind::Lava && Harden(at, self.depth))
            return;
        const bool slow = kind == Kind::Lava && at.dimension != kNether;
        const Flow flow{*this, kind, slow ? 2 : 1, kind == Kind::Lava && !beta ? 2 : 4};
        int depth = self.depth;
        bool settle = beta && rule.flowing;

        // A flowing block takes its level from its neighbours.
        if (depth != 0) {
            const auto writeDepth = [&](uint16_t value) {
                if (rule.fluid != Kind::None) {
                    blocks.Write(at, value);
                } else {
                    blocks.WriteLiquid(at, value);
                    Wake(at);
                }
            };
            int nearest = 99, sources = 0;
            for (int face = 2; face <= 5; ++face) {
                const auto neighbour = at.Beside(face);
                if (!beta && ((rule.closedFaces & (1u << face)) ||
                              (flow.RulesAt(neighbour).closedFaces & (1u << (face ^ 1)))))
                    continue;
                const Level beside = LevelAt(neighbour);
                if (beside.kind != kind)
                    continue;
                sources += beside.depth == 0;
                nearest = std::min(nearest, beside.depth >= kFalling ? 0 : beside.depth);
            }
            const auto floor = blocks.Read(at.Down());
            const Level below = beta && floor ? Level{table[*floor].fluid, table[*floor].fluidDepth}
                                              : LevelAt(at.Down());
            const bool rests =
                !floor || BlockSolid(*floor) || (below.kind == Kind::Water && below.depth == 0);
            int next = nearest + flow.loss;
            const bool blocked = !beta && ((rule.closedFaces & 2) || (flow.RulesAt(at.Up()).closedFaces & 1));
            const Level above = blocked ? Level{} : LevelAt(at.Up());
            if (!beta) {
                next = flowDepth::settled(nearest, flow.loss, above.kind == kind ? above.depth : -1,
                                          sources, kind == Kind::Water && floor && rests);
            } else if (kind == Kind::Water && sources >= 2 && rests) {
                next = 0;
            } else if (above.kind == kind) {
                next = flowDepth::falling(above.depth);
            } else if (next >= kFalling) {
                next = -1;
            }
            if (next < 0 || next > 15) {
                writeDepth(BlockRegistry::kAir);
                return;
            }
            // Beta defers three in four lava thinning updates. A deferred
            // block must still be revisited even if no neighbour changes.
            if (beta && kind == Kind::Lava && depth < 8 && next > depth && next < 8 &&
                lavaRandom.NextInt(4) != 0) {
                next = depth;
                settle = false;
                blocks.Schedule(BlockTick::Flow, at, 30);
            }
            if (next != depth) {
                settle = false;
                // Reserve the longer deadline before the write wakes the neighbours.
                if (!beta && kind == Kind::Lava && next > depth && next < 8 && lavaRandom.NextInt(4) != 0)
                    blocks.Schedule(BlockTick::Flow, at, slow ? 120 : 40);
                writeDepth(Block(kind, next));
            }
            depth = next;
        }
        if (settle)
            blocks.Write(at, LiquidBlock(kind, depth, false), BlockWrite::Clients);
        if ((beta || !(rule.closedFaces & 1)) && Fall(at, kind, depth))
            return;
        if (beta && depth && !BlockSolid(blocks.Read(at.Down()).value_or(BlockRegistry::kAir)))
            return;
        const int sideways = flowDepth::horizontal(depth, flow.loss);
        if (sideways <= 7)
            Spread(at, flow, sideways);
    }

    // True when it goes on below.
    bool Fluids::Fall(const BlockPos& at, Kind kind, int depth) {
        const bool beta = Beta();
        if (beta && at.y == 0)
            return true;
        const BlockPos down = at.Down();
        const auto block = blocks.Read(down);
        if (!block)
            return false;
        const BlockRules& below = table[*block];
        if (!beta && (below.closedFaces & 2))
            return false;
        if (!beta && kind == Kind::Water && below.holdsWater) {
            if (blocks.ReadLiquid(down) != BlockRegistry::kAir)
                return depth != 0;
            Flood(down, kind, flowDepth::falling(depth));
            return true;
        }
        if (kind == Kind::Lava && below.fluid == Kind::Water) {
            if (beta) {
                Flood(down, kind, depth | kFalling);
                return true;
            }
            Fizz(down, "minecraft:stone");
            return true;
        }
        if (below.fluid == kind) {
            if (beta)
                return false;
            // The lower cell settles on its own tick. Only a source can fan out above it.
            return depth != 0;
        }
        if (below.fluid != Kind::None || !below.Is(BlockRules::Washable))
            return false;
        Flood(down, kind, flowDepth::falling(depth));
        return true;
    }

    void Fluids::Spread(const BlockPos& at, Flow flow, int depth) {
        const int start = Beta() ? 1 : flowDepth::slopeStart(LevelAt(at).depth);
        std::array<int, 4> cost{};
        int cheapest = kNoDrop;
        for (int side = 0; side < 4; side++) {
            const BlockPos next = at.Offset(kSides[side]);
            if (!flow.Enters(at, next, side + 2)) {
                cost[side] = kClosed;
                continue;
            }
            cost[side] = flow.Enters(next, next.Down(), 0) ? 0 : flow.Slope(next, start, side ^ 1);
            cheapest = std::min(cheapest, cost[side]);
        }
        for (int side = 0; side < 4; side++) {
            if (cost[side] != cheapest)
                continue;
            const BlockPos next = at.Offset(kSides[side]);
            const BlockRules& there = flow.RulesAt(next);
            if (there.fluid == flow.kind)
                continue;
            Flood(next, flow.kind, depth);
        }
    }
}
