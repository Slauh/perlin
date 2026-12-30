#include "world/level/levelgen/feature/Features.hpp"

#include "world/level/levelgen/feature/TreeShape.hpp"

#include <algorithm>
#include <string>

namespace perlin::server::bedrock {
    namespace {
        BlockId WoodBlock(std::string_view wood, std::string_view part) {
            return Blocks::Get().Id("minecraft:" + std::string(wood) + std::string(part));
        }
    }

    Tree::Tree(std::string_view wood, int shortest, int tallest, bool isConifer)
        : minHeight(shortest), maxHeight(tallest), conifer(isConifer), species(wood), log(WoodBlock(wood, "_log")),
          leaves(WoodBlock(wood, "_leaves")), grass(Blocks::Get().Id("grass_block")),
          dirt(Blocks::Get().Id("dirt")),
          soil({"grass_block", "dirt", "podzol", "coarse_dirt", "moss_block"}),
          replaceable({"air", "short_grass", "fern", "snow_layer", std::string(wood) + "_leaves"}) {}

    void Tree::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const int height = minHeight + random.NextInt(maxHeight - minHeight);
        if (bedrockShape) {
            if (log == kAirId || leaves == kAirId || !soil.Contains(view.Get(p.Down())))
                return;
            const bool large = TreeShape::needsSquare(species) ||
                               (species == "jungle" && random.NextInt(10) == 0);
            const auto shape = TreeShape::make(species, height + (large && species == "jungle" ? 8 : 0),
                                               large, [&](int n) { return random.NextInt(n); });
            const auto clear = [&](int x, int y, int z) {
                const auto pos = p + IVec3{x, y, z};
                const auto block = view.Get(pos);
                return view.Contains(pos) && (replaceable.Contains(block) || view.blocks.Is(block, Tag::Leaves));
            };
            if (!shape.fits([&](int x, int z) { return soil.Contains(view.Get(p + IVec3{x, -1, z})); }, clear))
                return;
            for (int x = 0; x < shape.width; ++x)
                for (int z = 0; z < shape.width; ++z) {
                    const auto below = p + IVec3{x, -1, z};
                    if (view.blocks.SameKind(view.Get(below), grass))
                        view.Set(below, dirt);
                }
            for (auto [x, y, z] : shape.logs)
                view.Set(p + IVec3{x, y, z}, log);
            for (auto [x, y, z] : shape.leaves) {
                const auto pos = p + IVec3{x, y, z};
                const auto block = view.Get(pos);
                if (block != leaves && !view.blocks.NameIs(block, "minecraft:snow_layer") && clear(x, y, z))
                    view.Set(pos, leaves);
            }
            return;
        }
        const IVec3 ground = p.Down();
        if (!soil.Contains(view.Get(ground)) || p.y + height + 1 >= kMinY + kHeight) {
            return;
        }
        for (int y = 0; y < height; ++y) {
            if (!replaceable.Contains(view.Get(p.Up(y)))) {
                return;
            }
        }
        if (view.blocks.SameKind(view.Get(ground), grass)) {
            view.Set(ground, dirt);
        }
        for (int y = 0; y < height; ++y) {
            view.Set(p.Up(y), log);
        }
        for (int y = conifer ? std::max(2, height / 3) : height - 3; y <= height; ++y) {
            const int radius = conifer ? std::min(3, (height - y + 1) / 2) : y >= height - 1 ? 1 : 2;
            for (int dx = -radius; dx <= radius; ++dx) {
                for (int dz = -radius; dz <= radius; ++dz) {
                    const bool corner = std::abs(dx) == radius && std::abs(dz) == radius;
                    if (corner && (y == height || random.NextBoolean())) {
                        continue;
                    }
                    const IVec3 q = p + IVec3{dx, y, dz};
                    if (replaceable.Contains(view.Get(q))) {
                        view.Set(q, leaves);
                    }
                }
            }
        }
    }
}
