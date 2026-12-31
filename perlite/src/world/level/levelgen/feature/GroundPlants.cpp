#include "world/level/levelgen/feature/SurfaceShapes.hpp"
#include "world/level/levelgen/bedrock/Terrain.hpp"

#include "world/level/levelgen/feature/Features.hpp"

#include <string>

namespace perlin::server::bedrock {
    Flower::Flower(std::string_view name) : block(Blocks::Get().Id(name)) {}

    void Flower::Place(RegionView& view, const IVec3& p, MersenneTwister&) const {
        if (view.Air(p) && CanSurvive(view, block, p)) {
            view.Set(p, block);
        }
    }

    namespace {
        IVec3 Attempt(int n, const IVec3& p, MersenneTwister& random) {
            if (n == 0) {
                return p;
            }
            const int dx = Spread(random, 8), dz = Spread(random, 8), dy = Spread(random, 4);
            return p + IVec3{dx, dy, dz};
        }
        bool Fertile(const RegionView& view, const IVec3& ground) {
            static const BlockKinds grass{"grass_block"};
            const BlockId block = view.Get(ground);
            return view.blocks.Is(block, Tag::Dirt) || view.blocks.Is(block, Tag::Mud) ||
                   grass.Contains(block);
        }
        bool Dry(const RegionView& view, const IVec3& ground) {
            const BlockId block = view.Get(ground);
            return view.blocks.Is(block, Tag::Sand) || view.blocks.Is(block, Tag::Dirt) ||
                   view.blocks.NameOf(block).contains("terracotta");
        }
    }

    PlantPatch::PlantPatch(BlockId plant, int tries, Soil ground)
        : block(plant), attempts(tries), soil(ground) {}

    void PlantPatch::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        for (int n = 0; n < attempts; ++n) {
            const IVec3 q = Attempt(n, p, random);
            if (!RegionView::Contains(q) || !view.Air(q) || (soil == Soil::Dry && !Dry(view, q.Down())) ||
                (soil == Soil::Fertile && !Fertile(view, q.Down())) || !CanSurvive(view, block, q)) {
                continue;
            }
            view.Set(q, block);
        }
    }

    void PumpkinPatch::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static const BlockKinds grass{"grass_block"};
        const BlockId pumpkin = view.blocks.Id("pumpkin");
        for (int n = 0; n < 96; ++n) {
            const IVec3 q = Attempt(n, p, random);
            if (RegionView::Contains(q) && view.Air(q) && grass.Contains(view.Get(q.Down()))) {
                const Direction front = FromLegacyDirection(random.NextInt(4));
                view.Set(q, view.blocks.With(pumpkin, "minecraft:cardinal_direction",
                                             std::string(DirectionName(front))));
            }
        }
    }

    StackedPlant::StackedPlant(std::string_view name, int tries, int shortest, int range, bool fertile)
        : block(Blocks::Get().Id(name)), attempts(tries), minHeight(shortest), heightRange(range),
          needsSoil(fertile) {}

    void StackedPlant::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        for (int n = 0; n < attempts; ++n) {
            const IVec3 q = Attempt(n, p, random);
            if (!RegionView::Contains(q) || !view.Air(q) || (needsSoil && !Fertile(view, q.Down()))) {
                continue;
            }
            const int height = minHeight + random.NextInt(heightRange);
            for (int y = 0; y < height; ++y) {
                const IVec3 at = q.Up(y);
                if (!RegionView::Contains(at) || !view.Air(at) || !CanSurvive(view, block, at)) {
                    break;
                }
                view.Set(at, block);
            }
        }
    }

    HugeMushroom::HugeMushroom()
        : brownCap(Blocks::Get().Id("brown_mushroom_block")), redCap(Blocks::Get().Id("red_mushroom_block")),
          stem(Blocks::Get().Id("mushroom_stem")) {}

    void HugeMushroom::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const int height = 4 + random.NextInt(3);
        const bool red = random.NextBoolean();
        if (!view.Solid(p.Down())) {
            return;
        }
        for (int y = 0; y < height; ++y) {
            if (!view.Air(p.Up(y))) {
                return;
            }
        }
        for (int y = 0; y < height; ++y) {
            view.Set(p.Up(y), stem);
        }
        const int radius = red ? 2 : 3;
        for (int dx = -radius; dx <= radius; ++dx) {
            for (int dz = -radius; dz <= radius; ++dz) {
                const IVec3 q = p + IVec3{dx, height, dz};
                if ((std::abs(dx) != radius || std::abs(dz) != radius) && view.Air(q)) {
                    view.Set(q, red ? redCap : brownCap);
                }
            }
        }
    }

    LeafLitter::LeafLitter() {
        const Blocks& all = Blocks::Get();
        const BlockId litter = all.Id("leaf_litter");
        static constexpr const char* directions[] = {"south", "west", "north", "east"};
        for (int growth = 0; growth < 4; ++growth) {
            for (size_t d = 0; d < 4; ++d) {
                blocks[static_cast<size_t>(growth)][d] =
                    all.With(all.With(litter, "growth", int32_t{growth}), "minecraft:cardinal_direction",
                             std::string(directions[d]));
            }
        }
    }

    void LeafLitter::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static const BlockKinds soil{"grass_block", "podzol"};
        const auto growth = static_cast<size_t>(random.NextInt(4));
        const BlockId litter = blocks[growth][static_cast<size_t>(random.NextInt(4))];
        const BlockId below = view.Get(p.Down());
        if ((view.Air(p) || view.blocks.SameKind(view.Get(p), litter)) &&
            (view.blocks.Is(below, Tag::Dirt) || soil.Contains(below))) {
            view.Set(p, litter);
        }
    }
    void WinterIce::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const auto& blocks = view.blocks;
        const auto snow = blocks.Id("snow"), ice = blocks.Id("ice"), packed = blocks.Id("packed_ice");
        int y = p.y;
        while (y > kMinY + 2 && view.Air({p.x, y, p.z}))
            --y;
        if (view.Get({p.x, y, p.z}) != snow)
            return;
        if (patch) {
            const int radius = 2 + random.NextInt(2);
            const auto dirt = blocks.Id("dirt");
            for (int x = -radius; x <= radius; ++x)
                for (int z = -radius; z <= radius; ++z) {
                    if (x * x + z * z > radius * radius)
                        continue;
                    for (int h = y - 1; h <= y + 1; ++h) {
                        const IVec3 cell{p.x + x, h, p.z + z};
                        const auto id = view.Get(cell);
                        if (id == ice || id == snow || blocks.SameKind(id, dirt))
                            view.Set(cell, packed);
                    }
                }
            return;
        }
        const auto grass = blocks.Id("grass_block");
        BuildIceSpike(random, y, kSeaLevel, [&](int x, int h, int z, bool root) {
            const IVec3 cell{p.x + x, h, p.z + z};
            const auto id = view.Get(cell);
            if (id == packed)
                return root;
            if (id != snow && id != ice && id != grass && id != kAirId && !blocks.Is(id, Tag::Dirt))
                return false;
            view.Set(cell, packed);
            return true;
        });
    }

    void ForestRock::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const BlockKinds ground{"grass_block", "dirt", "coarse_dirt", "stone"};
        IVec3 base = p;
        while (base.y > kMinY + 3 && !ground.Contains(view.Get(base.Down())))
            --base.y;
        if (base.y <= kMinY + 3)
            return;
        const auto rock = view.blocks.Id("mossy_cobblestone");
        BuildForestRock(random, [&](int x, int y, int z) {
            view.Set(base + IVec3{x, y, z}, rock);
        });
    }
}
