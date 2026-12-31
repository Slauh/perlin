#include "world/level/levelgen/feature/Features.hpp"

#include <cstdint>
#include <cstdlib>

namespace perlin::server::bedrock {
    namespace {
        // Which sides of a cap block show the cap: 1 to 9 for the nine places of a square seen from above, with
        // the north-west corner first, and 0 for the inside.
        int CapSides(int x, int z, int radius, bool rounded) {
            const auto edge = [radius](int along) {
                return along == -radius ? -1 : along == radius ? 1 : 0;
            };
            int column = edge(x), row = edge(z);
            // The blocks next to a missing corner show both of its sides.
            if (rounded && column == 0 && row != 0 && std::abs(x) == radius - 1) {
                column = x < 0 ? -1 : 1;
            } else if (rounded && row == 0 && column != 0 && std::abs(z) == radius - 1) {
                row = z < 0 ? -1 : 1;
            }
            return 5 + column + row * 3;
        }
    }

    bool HugeMushroom::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static const BlockKinds soil{"dirt",          "coarse_dirt", "mycelium",    "crimson_nylium",
                                     "warped_nylium", "podzol",      "grass_block", "dirt_with_roots"};
        static const BlockKinds mushrooms{"brown_mushroom", "red_mushroom"};
        const Blocks& blocks = view.blocks;
        const bool red = random.NextInt(2) > 0;
        int height = 4 + random.NextInt(3);
        if (random.NextInt(12) == 0) {
            height *= 2;
        }
        if (!RegionView::Contains(p.Down()) || !RegionView::Contains(p.Up(height + 1)) ||
            !soil.Contains(view.Get(p.Down()))) {
            return false;
        }
        for (int y = 0; y <= height + 1; ++y) {
            const int reach = y > 3 ? 3 : 0;
            for (int x = -reach; x <= reach; ++x) {
                for (int z = -reach; z <= reach; ++z) {
                    const BlockId block = view.Get(p + IVec3{x, y, z});
                    if (!blocks.IsAir(block) && !blocks.Is(block, Tag::Leaves) &&
                        !(y == 0 && mushrooms.Contains(block))) {
                        return false;
                    }
                }
            }
        }

        const auto put = [&](const IVec3& at, BlockId block, int sides) {
            if (!view.Solid(at)) {
                view.Set(at, blocks.With(block, "huge_mushroom_bits", static_cast<int32_t>(sides)));
            }
        };
        const BlockId cap = blocks.Id(red ? "red_mushroom_block" : "brown_mushroom_block");
        for (int y = red ? height - 3 : height; y <= height; ++y) {
            const int radius = !red ? 3 : y < height ? 2 : 1;
            const bool rounded = !red || y < height;
            for (int x = -radius; x <= radius; ++x) {
                for (int z = -radius; z <= radius; ++z) {
                    if (rounded && std::abs(x) == radius && std::abs(z) == radius) {
                        continue;
                    }
                    const int sides = CapSides(x, z, radius, rounded);
                    if (y == height || sides != 5) {
                        put(p + IVec3{x, y, z}, cap, sides);
                    }
                }
            }
        }
        const BlockId stem = blocks.Id("mushroom_stem");
        for (int y = 0; y < height; ++y) {
            put(p.Up(y), stem, 10);
        }
        return true;
    }
}
