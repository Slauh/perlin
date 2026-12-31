#include "world/level/levelgen/feature/Features.hpp"
#include "world/level/levelgen/feature/Trees.hpp"

#include <algorithm>
#include <cstdint>

namespace perlin::server::bedrock {
    namespace {
        enum class Choice : uint8_t {
            Nothing,
            Oak,
            LoneOak,
            FancyOak,
            SwampOak,
            Birch,
            TallBirch,
            Spruce,
            Pine,
            GiantSpruce,
            GiantPine,
            Acacia,
            Bush,
            Jungle,
            GiantJungle,
            Mushroom
        };

        Choice Pick(Grove::Mix mix, MersenneTwister& random) {
            const auto oneIn = [&](int count) {
                return random.NextInt(count) == 0;
            };
            switch (mix) {
            case Grove::Mix::Forest:
                return oneIn(5) ? Choice::Birch : oneIn(10) ? Choice::FancyOak : Choice::Oak;
            case Grove::Mix::FlowerForest:
                return oneIn(5) ? Choice::Birch : oneIn(10) ? Choice::FancyOak : Choice::LoneOak;
            case Grove::Mix::Birch:
                return Choice::Birch;
            case Grove::Mix::OldBirch:
                return !oneIn(5) && random.NextBoolean() ? Choice::TallBirch : Choice::Birch;
            case Grove::Mix::Taiga:
                return oneIn(3) ? Choice::Pine : Choice::Spruce;
            case Grove::Mix::PineTaiga:
                return oneIn(3) ? (oneIn(13) ? Choice::GiantSpruce : Choice::GiantPine)
                                : (oneIn(3) ? Choice::Pine : Choice::Spruce);
            case Grove::Mix::SpruceTaiga:
                return oneIn(3) ? Choice::GiantSpruce : oneIn(3) ? Choice::Pine : Choice::Spruce;
            case Grove::Mix::SnowyPlains:
                return Choice::Spruce;
            case Grove::Mix::WindsweptForest:
                return !oneIn(3) ? Choice::Spruce : oneIn(10) ? Choice::FancyOak : Choice::Oak;
            case Grove::Mix::Plains:
                return oneIn(3) ? Choice::FancyOak : Choice::Oak;
            case Grove::Mix::Meadow:
                return random.NextBoolean() ? Choice::FancyOak : Choice::TallBirch;
            case Grove::Mix::WoodedBadlands:
                return Choice::Oak;
            case Grove::Mix::Savanna:
                return oneIn(5) ? Choice::Oak : Choice::Acacia;
            case Grove::Mix::Swamp:
                return oneIn(20) ? Choice::Mushroom : Choice::SwampOak;
            case Grove::Mix::Jungle:
                return oneIn(10)  ? Choice::FancyOak
                       : oneIn(2) ? Choice::Bush
                       : oneIn(3) ? Choice::GiantJungle
                                  : Choice::Jungle;
            case Grove::Mix::JungleEdge:
                return oneIn(10) ? Choice::FancyOak : oneIn(2) ? Choice::Bush : Choice::Jungle;
            case Grove::Mix::BambooJungle:
                return oneIn(20)                 ? Choice::FancyOak
                       : random.NextInt(20) <= 2 ? Choice::Bush
                       : random.NextInt(10) <= 6 ? Choice::GiantJungle
                                                 : Choice::Nothing;
            }
            return Choice::Nothing;
        }

        bool GrowOneIn(int count, TreeKind kind, RegionView& view, const IVec3& p, MersenneTwister& random) {
            return random.NextInt(count) == 0 && GrowTree(kind, view, p, random);
        }

        bool PlantStandingSpruce(RegionView& view, const IVec3& p, MersenneTwister& random) {
            return GrowOneIn(12, TreeKind::SpruceWithVines, view, p, random) ||
                   GrowTree(TreeKind::Spruce, view, p, random).has_value();
        }

        // Pods on the trunk under the crown. `top` is the block above the trunk.
        void HangCocoa(RegionView& view, const IVec3& top, MersenneTwister& random) {
            const Blocks& blocks = view.blocks;
            const BlockId cocoa = blocks.Id("cocoa"), log = blocks.Id("jungle_log");
            struct Side {
                IVec3 offset;
                int32_t direction; // of the log, as the block counts it
            };
            static constexpr Side sides[]{{{0, 0, 1}, 2}, {{1, 0, 0}, 1}, {{0, 0, -1}, 0}};
            for (const int y : {-5, -4}) {
                for (int n = 0; n < 4; ++n) {
                    if (random.NextInt(y == -5 ? 4 : 3) != 0) {
                        continue;
                    }
                    const int32_t age = random.NextInt(3);
                    random.Skip(1);
                    // The third try of the game lies one block too far from the trunk.
                    if (n == 2) {
                        continue;
                    }
                    const Side& side = sides[n == 3 ? 2 : n];
                    const IVec3 p = top + side.offset + IVec3{0, y, 0};
                    if (blocks.SameKind(view.Get(p - side.offset), log) && !view.Solid(p)) {
                        view.Set(p, blocks.With(blocks.With(cocoa, "age", age), "direction", side.direction));
                    }
                }
            }
        }

        bool PlantJungle(RegionView& view, const IVec3& p, MersenneTwister& random) {
            if (GrowOneIn(80, TreeKind::FallenJungle, view, p, random)) {
                return true;
            }
            const auto top = GrowTree(TreeKind::Jungle, view, p, random);
            if (top && random.NextInt(5) == 0) {
                HangCocoa(view, *top, random);
            }
            return top.has_value();
        }

        bool Plant(Choice choice, RegionView& view, const IVec3& p, MersenneTwister& random, bool bees) {
            const auto grow = [&](TreeKind kind) {
                const bool grown = GrowTree(kind, view, p, random).has_value();
                // The game draws here whether a bee nest hangs in the tree.
                if (grown && bees) {
                    random.Skip(1);
                }
                return grown;
            };
            switch (choice) {
            case Choice::Nothing:
                return false;
            case Choice::Oak:
                return GrowOneIn(80, TreeKind::FallenOak, view, p, random) ||
                       GrowOneIn(12, TreeKind::OakWithVines, view, p, random) || grow(TreeKind::Oak);
            case Choice::LoneOak:
                return grow(TreeKind::Oak);
            case Choice::FancyOak:
                return grow(TreeKind::FancyOak);
            case Choice::SwampOak:
                return GrowTree(TreeKind::SwampOak, view, p, random).has_value();
            case Choice::Birch:
                return GrowOneIn(80, TreeKind::FallenBirch, view, p, random) || grow(TreeKind::Birch);
            case Choice::TallBirch:
                return GrowOneIn(80, TreeKind::FallenTallBirch, view, p, random) || grow(TreeKind::TallBirch);
            case Choice::Spruce:
                return GrowOneIn(80, TreeKind::FallenSpruce, view, p, random) ||
                       PlantStandingSpruce(view, p, random);
            case Choice::Pine:
                return GrowTree(TreeKind::Pine, view, p, random).has_value();
            case Choice::GiantSpruce:
                return GrowTree(TreeKind::GiantSpruce, view, p, random).has_value();
            case Choice::GiantPine:
                return GrowTree(TreeKind::GiantPine, view, p, random).has_value();
            case Choice::Acacia:
                return GrowTree(TreeKind::Acacia, view, p, random).has_value();
            case Choice::Bush:
                return GrowTree(TreeKind::JungleBush, view, p, random).has_value();
            case Choice::Jungle:
                return PlantJungle(view, p, random);
            case Choice::GiantJungle:
                return GrowTree(TreeKind::GiantJungle, view, p, random).has_value();
            case Choice::Mushroom:
                return HugeMushroom().Place(view, p, random);
            }
            return false;
        }

        void ScatterLeafLitter(RegionView& view, const IVec3& p, MersenneTwister& random) {
            static const LeafLitter litter;
            for (int n = 0; n < 96; ++n) {
                const int z = Spread(random, 4), x = Spread(random, 4), y = Spread(random, 2);
                litter.Place(view, p + IVec3{x, y, z}, random);
            }
        }

        bool PlantDarkForest(RegionView& view, const IVec3& p, MersenneTwister& random) {
            const int pick = random.NextInt(1000);
            if (pick < 75) {
                return HugeMushroom().Place(view, p, random);
            }
            if (pick < 705) {
                return GrowOneIn(6, TreeKind::DarkOakWithVines, view, p, random) ||
                       GrowTree(TreeKind::DarkOak, view, p, random);
            }
            return Plant(pick < 775   ? Choice::Birch
                         : pick < 805 ? Choice::FancyOak
                                      : Choice::Oak,
                         view, p, random, false);
        }

        // Returns whether leaves lie around the tree.
        bool PlantDappledForest(RegionView& view, const IVec3& p, MersenneTwister& random) {
            const int pick = random.NextInt(677);
            if (pick >= 530) {
                if (pick < 557) {
                    PlantStandingSpruce(view, p, random);
                } else {
                    GrowTree(TreeKind::FallenPoplar, view, p, random);
                }
                return false;
            }
            const TreeKind kind = pick < 200   ? TreeKind::RedPoplar
                                  : pick < 440 ? TreeKind::OrangePoplar
                                               : TreeKind::YellowPoplar;
            return GrowTree(kind, view, p, random).has_value();
        }
    }

    void Grove::Place(RegionView& view, const IVec3& corner, MersenneTwister& random) const {
        int count = 0;
        if (random.NextInt(10) == 0) {
            count = static_cast<int>(density * random.NextFloat());
        } else if (density >= 1.0f) {
            const int extra = random.NextInt(10);
            count = static_cast<int>(density) + (extra >= 8 ? extra - 7 : 0);
        } else {
            count = density > random.NextFloat() ? 1 : 0;
        }
        const bool bees = mix == Mix::Forest || mix == Mix::FlowerForest || mix == Mix::Birch ||
                          mix == Mix::OldBirch || mix == Mix::Plains;
        for (int n = 0; n < count; ++n) {
            const Choice choice = Pick(mix, random);
            const int z = corner.z + 1 + random.NextInt(14);
            const int x = corner.x + 1 + random.NextInt(14);
            const IVec3 p{x, view.Terrain(x, z), z};
            if (Plant(choice, view, p, random, bees) && (mix == Mix::Forest || mix == Mix::WoodedBadlands)) {
                ScatterLeafLitter(view, p, random);
            }
        }
    }

    void ForestTree::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        switch (kind) {
        case Kind::DarkForest: {
            static const MixedPatch grass({"short_grass"}, 20, 3, 4);
            if (PlantDarkForest(view, p, random)) {
                ScatterLeafLitter(view, p, random);
            }
            grass.Place(view, p, random);
            return;
        }
        case Kind::PaleGarden: {
            const bool heart = random.NextInt(10) == 9;
            if (!GrowTree(TreeKind::PaleOak, view, p, random)) {
                return;
            }
            HangPaleMoss(view, p, random);
            PaleMoss().Place(view, p, random);
            if (heart) {
                PutCreakingHeart(view, p);
            }
            return;
        }
        case Kind::Cherry:
            random.Skip(1);
            GrowTree(TreeKind::Cherry, view, p, random);
            return;
        case Kind::MountainPine:
            GrowTree(TreeKind::MountainPine, view, p, random);
            return;
        case Kind::MountainSpruce:
            if (random.NextInt(100) < 33) {
                GrowTree(TreeKind::MountainSpruce, view, p, random);
            }
            return;
        case Kind::Mangrove: {
            const bool tall = random.NextInt(100) < 85;
            const IVec3 shallow{p.x, std::max(view.TerrainFloor(p.x, p.z), p.y - 4), p.z};
            GrowTree(tall ? TreeKind::TallMangrove : TreeKind::Mangrove, view, shallow, random);
            return;
        }
        case Kind::DappledForest:
            if (PlantDappledForest(view, p, random)) {
                ScatterLeafLitter(view, p, random);
            }
            return;
        }
    }
}
