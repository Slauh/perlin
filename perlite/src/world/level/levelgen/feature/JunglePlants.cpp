#include "world/level/levelgen/bedrock/Terrain.hpp"
#include "world/level/levelgen/feature/Features.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace perlin::server::bedrock {
    void Bamboo::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const Blocks& blocks = view.blocks;
        static const BlockId stalk =
            blocks.With(blocks.Id("bamboo"), "bamboo_stalk_thickness", std::string("thick"));
        static const BlockId smallLeaves =
            blocks.With(stalk, "bamboo_leaf_size", std::string("small_leaves"));
        static const BlockId largeLeaves =
            blocks.With(stalk, "bamboo_leaf_size", std::string("large_leaves"));
        if (!view.Air(p) || !CanSurvive(view, stalk, p)) {
            return;
        }
        const uint32_t column =
            3129871u * static_cast<uint32_t>(p.x) ^ 116129781u * static_cast<uint32_t>(p.z);
        const uint32_t hash = (column * (42317861u * column + 11u)) >> 24;
        const int height = 5 + random.NextInt(static_cast<int>(hash % 5u | 8u));
        IVec3 top = p;
        for (int y = 0; y < height && view.Air(top); ++y) {
            view.Set(top, stalk);
            top = top.Up();
        }
        if (top.y - p.y >= 3) {
            if (!view.Air(top)) {
                top = top.Down();
            }
            view.Set(top, largeLeaves);
            view.Set(top.Down(), largeLeaves);
            view.Set(top.Down(2), smallLeaves);
        }
        if (!podzol || random.NextFloat() * 100.0f >= 20.0f) {
            return;
        }
        static const BlockKinds soil{"grass_block", "dirt", "coarse_dirt", "dirt_with_roots"};
        const int radius = 1 + random.NextInt(4);
        for (int x = -radius; x <= radius; ++x) {
            for (int z = -radius; z <= radius; ++z) {
                const IVec3 ground{p.x + x, view.Terrain(p.x + x, p.z + z) - 1, p.z + z};
                if (x * x + z * z <= radius * radius && soil.Contains(view.Get(ground))) {
                    view.Set(ground, blocks.Id("podzol"));
                }
            }
        }
    }

    void JungleVines::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static constexpr std::array sides{Direction::South, Direction::North, Direction::East,
                                          Direction::West};
        static const std::array<BlockId, 4> vines = [] {
            const Blocks& blocks = Blocks::Get();
            std::array<BlockId, 4> facing{};
            for (size_t i = 0; i < sides.size(); ++i) {
                facing[i] = blocks.With(blocks.Id("vine"), "vine_direction_bits",
                                        static_cast<int32_t>(VineBit(sides[i])));
            }
            return facing;
        }();
        const IVec3 start = p + IVec3{8, 0, 8};
        int top = view.HighestChange();
        for (int x = -4; x <= 4; ++x) {
            for (int z = -4; z <= 4; ++z) {
                top = std::max(top, view.Terrain(start.x + x, start.z + z));
            }
        }
        IVec3 at{start.x, kSeaLevel + 1, start.z};
        for (; at.y <= top; ++at.y) {
            if (!view.Air(at)) {
                at.x = start.x + Spread(random, 4);
                at.z = start.z + Spread(random, 4);
                continue;
            }
            for (size_t i = 0; i < sides.size(); ++i) {
                if (view.blocks.Entry(view.Get(at + Offset(sides[i]))).vineSupport) {
                    view.Set(at, vines[i]);
                    break;
                }
            }
        }
    }
}
